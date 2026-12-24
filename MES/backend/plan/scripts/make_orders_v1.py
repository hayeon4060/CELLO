"""최종 주문서 데이터셋 orders-v1 생성기. 규칙과 합격선은 results/orders-v1/protocol.md. 모든 주문은 합성이다.

  python -I scripts/make_orders_v1.py design                      # 개발용·검증용 조건표를 만든다
  python -I scripts/make_orders_v1.py make                        # 개발용, 검증용, 극단 주문서를 만든다
  python -I scripts/make_orders_v1.py check                       # 저장된 파일이 생성 결과와 같은지 본다
  python -I scripts/make_orders_v1.py counts <Renault tgz> <json>  # 원본에서 생산일마다 제품별 대수만 뽑는다
  python -I scripts/make_orders_v1.py holdout <커밋 SHA> <Renault B 대수 json> <폴더>
                                                                  # 최종 알고리즘을 고정한 뒤 한 번만 쓴다

general-3 생성기(make_dataset_general.py)의 계산식을 그대로 가져다 쓰고, 바뀐 규칙만 여기에 둔다. general-3은 고치지 않는다."""
import collections
import copy
import csv
import hashlib
import io
import itertools
import json
import math
import os
import random
import re
import shutil
import statistics
import sys
import tarfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import make_dataset_general as base   # noqa: E402

VERSION = 'orders-v1'
PLAN = base.PLAN
OUT = os.path.join(PLAN, 'testdata_orders_v1')
RESULT = os.path.join(PLAN, 'results', 'orders-v1')
MODELS, OPTIONS = base.MODELS, base.OPTIONS

FACTORS = {
    'size': [10, 30, 60, 120],
    'mix': ['uniform', 'factory', 'concentrated', 'powertrain', 'final'],
    'option': ['low', 'base', 'high'],
    'relation': ['independent', 'associated'],
    'batch': ['single', 'small', 'large', 'mixed'],
    'due': ['loose', 'tight', 'urgent', 'daily'],
    'order': ['random', 'clustered', 'urgent_last'],
}
# 주문 1건은 전체 대수의 10% 이하. 큰 묶음은 상한의 60% 이상
BATCH = {30: {'single': (1, 1), 'small': (2, 3), 'mixed': (1, 3)},
         60: {'single': (1, 1), 'small': (2, 3), 'large': (4, 6), 'mixed': (1, 6)},
         120: {'single': (1, 1), 'small': (2, 4), 'large': (8, 12), 'mixed': (1, 12)},
         10: {'single': (1, 1)}}
EXCLUDED = {('size', 10, 'batch', 'small'), ('size', 10, 'batch', 'large'), ('size', 10, 'batch', 'mixed'), ('size', 30, 'batch', 'large'),
            ('size', 10, 'due', 'daily'), ('size', 30, 'due', 'daily'),
            ('size', 10, 'relation', 'associated'), ('relation', 'associated', 'batch', 'large')}
MIN_ASSOC_ORDERS = 15
ASSOC_RANGE, ASSOC_CHANCE = (.15, .40), .03   # 완성된 주문서에서 잰 의존 정도(섞었을 때의 값을 뺀 것)와 우연 확률의 상한
OPTION_RANGE = {**base.RATE_RANGE}
LOOSE = (.60, 10800)             # 여유 조건의 병목 부하 비율과, 첫 차가 나오기까지 비워 두는 시간(초)
PRESSURE_RANGE = {'loose': (.30, .60), 'tight': (.85, .95), 'urgent': (.70, .95), 'daily': (.60, .92)}

# (대수, 납기, 입력 순서)
EXTERNAL = {
    'development': [('024_38_3', 60, 'loose', 'random'), ('024_38_5', 120, 'tight', 'clustered'), ('048_39_1', 60, 'urgent', 'urgent_last'),
                    ('064_38_2_CH1', 60, 'daily', 'random'), ('064_38_2_CH2', 30, 'tight', 'clustered')],
    'validation': [('022_3_4', 60, 'tight', 'random'), ('025_38_1', 120, 'loose', 'urgent_last'), ('039_38_4_CH1', 30, 'urgent', 'clustered')],
}
HOLDOUT_EXTERNAL = [(s, d, o) for (s, d), o in zip(
    [(30, 'loose'), (30, 'tight'), (30, 'urgent'), (60, 'loose'), (60, 'loose'), (60, 'tight'), (60, 'tight'), (60, 'urgent'), (60, 'urgent'),
     (60, 'daily'), (60, 'daily'), (120, 'loose'), (120, 'tight'), (120, 'urgent'), (120, 'daily')], itertools.cycle(FACTORS['order']))]
SHA_B = '925cf4046de89892429b60c7358fd94276c003d8fd67b9d34d6cd348f2b9618c'   # Renault B 세트에서 뽑은 대수 파일의 SHA-256
STRESS_NEW = [dict(size=60, mix='factory', option='base', relation='independent', batch='8-12', due='tight', order='clustered', kind='큰 묶음'),
              dict(size=60, mix='uniform', option='base', relation='independent', batch='8-12', due='urgent', order='random', kind='큰 묶음')]
SIZES = {'development': (10, 10, 16, 12), 'validation': (5, 5, 10, 7), 'holdout': (9, 9, 15, 12)}
COVER = {'development': 2, 'validation': 1, 'holdout': 1}

PROVENANCE = {
    'size': ['CELLO 가정', '표준 60대와 기존 규모 체계'],
    'mix': ['CELLO 가정', '다섯 가지 구성은 직접 정함. 외부 구성 주문서만 Renault 하루의 제품별 대수에서 뽑음'],
    'option': ['CELLO 가정', '기본 비율은 공장 설계 문서, 낮음과 높음은 임의'],
    'relation': ['공개 자료 통계 참고', 'Renault A·B 특성 간 의존 정도 중앙값 25%. 차종과 옵션 관계에 옮긴 것은 가정'],
    'batch': ['CELLO 가정', '공개 자료에 주문 단위가 없음. 10% 상한은 주문 수를 확보하려는 자체 규칙'],
    'due': ['CELLO 가정', '병목 부하 대비 압력. 종류가 많고 작업량과 약하게만 관련된다는 방향은 기관차 공장 사례 참고'],
    'order': ['CELLO 가정', '접수 순서의 실제 자료 없음'],
    'workMin': ['CELLO 가정', '공장 설계값. 실측 출처 없음'],
    'setup': ['CELLO 가정', '공장 설계값. 실측 출처 없음'],
}
REFERENCES = ['ROADEF Challenge 2005 Renault A·B', 'Deliktas 외 2023, 10.17632/rtzby7pv7m.1 (논문 표)', 'CSPLib 001', 'NIST e-Handbook 5.3.3']


# ---------- 조건 배치 ----------
def pair_list():
    return list(itertools.combinations(FACTORS, 2))


def feasible_pairs():
    return [(a, x, b, y) for a, b in pair_list() for x in FACTORS[a] for y in FACTORS[b] if (a, x, b, y) not in EXCLUDED]


def allowed(r):
    if any(r[a] == x and r[b] == y for a, x, b, y in EXCLUDED):
        return False
    return not (r['size'] == 30 and r['batch'] == 'small' and r['relation'] == 'associated')   # 주문이 15건이 되지 않는다


def pair_counts(rows):
    return collections.Counter((a, r[a], b, r[b]) for r in rows for a, b in pair_list())


def design(sizes, cover, seed, moves=60000, tries=6):
    """규모별 수는 고정하고, 가능한 두 조건 조합을 모두 cover번 이상 넣으면서 수준별 수를 고르게 한다."""
    need, n = feasible_pairs(), sum(sizes)
    want = {(f, x): n / len(FACTORS[f]) for f in FACTORS if f != 'size' for x in FACTORS[f]}
    for t in range(tries):
        r = base.rng(VERSION, seed, 'design', t)

        def fresh(size):
            while True:
                row = {'size': size, **{f: r.choice(FACTORS[f]) for f in FACTORS if f != 'size'}}
                if allowed(row):
                    return row
        rows = [fresh(s) for s, c in zip(FACTORS['size'], sizes) for _ in range(c)]
        pc, lc = pair_counts(rows), collections.Counter((f, row[f]) for row in rows for f in FACTORS if f != 'size')
        names = list(FACTORS)
        for step in range(moves):
            temp = 3 * (1 - step / moves) + .02
            row, f = r.choice(rows), r.choice(names[1:])
            old, new = row[f], r.choice(FACTORS[f])
            if new == old or not allowed({**row, f: new}):
                continue
            d = 0
            for g in names:
                if g == f:
                    continue
                key = lambda v: (f, v, g, row[g]) if names.index(f) < names.index(g) else (g, row[g], f, v)
                a, b = pc[key(old)], pc[key(new)]
                d += 5 * ((cover - a + 1 if a <= cover else 0) - (cover - b if b < cover else 0)) - 5 * (cover - a if a < cover else 0) + 5 * (cover - b - 1 if b + 1 < cover else 0)
            d += .3 * ((lc[f, old] - 1 - want[f, old]) ** 2 - (lc[f, old] - want[f, old]) ** 2 + (lc[f, new] + 1 - want[f, new]) ** 2 - (lc[f, new] - want[f, new]) ** 2)
            if d <= 0 or r.random() < math.exp(-d / temp):
                for g in names:
                    if g != f:
                        i, j = ((f, g) if names.index(f) < names.index(g) else (g, f))
                        pc[(i, old if i == f else row[g], j, old if j == f else row[g])] -= 1
                        pc[(i, new if i == f else row[g], j, new if j == f else row[g])] += 1
                lc[f, old] -= 1
                lc[f, new] += 1
                row[f] = new
        if all(pc[k] >= cover for k in need):
            r.shuffle(rows)
            return sorted(rows, key=lambda x: x['size'])
    raise SystemExit(f'{seed}: 조건 배치 실패')


# ---------- 연관성 ----------
def option_dependence(models, options, qty):
    """옵션 정보량 가운데 차종을 알면 설명되는 비율. 차량 수로 가중한다."""
    n, total, part = sum(qty), 0, 0
    for x in OPTIONS:
        by = collections.defaultdict(lambda: [0, 0])
        for m, o, q in zip(models, options, qty):
            by[m][0] += q
            by[m][1] += q * (x in o)
        h = base.entropy(sum(b for _, b in by.values()) / n)
        total += h
        part += h - sum(a / n * base.entropy(b / a) for a, b in by.values())
    return part / total if total else 0


def association(orders, shuffles, seed):
    """(섞었을 때의 평균을 뺀 의존 정도, 우연일 확률). 섞는 단위는 차량이 아니라 주문이다."""
    m, o, q = ([x[k] for x in orders] for k in ('model', 'options', 'qty'))
    real, r, mixed = option_dependence(m, o, q), random.Random(seed), []
    for _ in range(shuffles):
        m = m[:]
        r.shuffle(m)
        mixed.append(option_dependence(m, o, q))
    return real - statistics.mean(mixed), (1 + sum(x >= real - 1e-12 for x in mixed)) / (shuffles + 1)


# ---------- 주문서 1개 ----------
def split(n, lo, hi, r):
    while True:
        out = []
        while sum(out) < n:
            out.append(r.randint(lo, hi))
        if sum(out) == n:
            return out


def set_due(spec, orders, r, layout):
    old = base.GRID, base.LEAD, base.PRESSURE
    if spec['size'] == 10:   # 30분 단위로 올리면 여유와 빠듯이 같아진다
        base.GRID = 600
    if spec['due'] == 'loose':
        base.PRESSURE, base.LEAD = {**base.PRESSURE, 'loose': LOOSE[0]}, LOOSE[1]
    try:
        base.set_due(spec, orders, r, layout)
    finally:
        base.GRID, base.LEAD, base.PRESSURE = old


def arrange(orders, how, r):
    r.shuffle(orders)
    if how == 'clustered':
        first = {}
        for i, o in enumerate(orders):
            first.setdefault(o['model'], i)
        orders.sort(key=lambda o: first[o['model']])
    elif how == 'urgent_last':
        orders.sort(key=lambda o: -o['dueSec'])


def draw_factor(spec, r, layout):
    """general-3과 같은 확률로 차종과 옵션을 뽑는다. 주문 크기만 새 규칙을 쓴다."""
    qty = split(spec['size'], *BATCH[spec['size']][spec['batch']], r['batch'])
    old, base.BATCH = base.BATCH, {'given': None}
    old_split, base.split_batches = base.split_batches, lambda *_: qty
    base.BATCH['given'] = (0, 0)
    try:
        return base.draw({**spec, 'batch': 'given', 'order': 'random'}, *r['key'], layout)[0]
    finally:
        base.BATCH, base.split_batches = old, old_split


def draw_external(spec, r):
    """하루의 제품별 대수에서 spec 대수를 뽑아 CELLO의 64개 사양에 무작위로 짝짓고, 주문으로 나눈다. 짝에는 뜻이 없다."""
    picked = collections.Counter(r['mix'].sample([i for i, c in enumerate(spec['counts']) for _ in range(c)], spec['size']))
    products = [(m, [o for o, on in zip(OPTIONS, bits) if on]) for m in MODELS for bits in itertools.product((0, 1), repeat=3)]
    r['option'].shuffle(products)
    cap, amount = max(1, spec['size'] // 10), collections.Counter()
    for i, (_, c) in enumerate(sorted(picked.items(), key=lambda x: (-x[1], x[0]))):
        amount[min(i, 63)] += c
    orders = []
    for i, c in amount.items():
        while c:
            q = min(c, r['batch'].randint(1, cap))
            orders.append({'model': products[i][0], 'options': products[i][1], 'qty': q})
            c -= q
    return orders


def draw(spec, seed, attempt, layout):
    r = {k: base.rng(VERSION, seed, attempt, k) for k in ('batch', 'mix', 'option', 'due', 'order')}
    r['key'] = (f'{VERSION}/{seed}', attempt)
    orders = draw_external(spec, r) if 'counts' in spec else draw_factor(spec, r, layout)
    set_due(spec, orders, r['due'], layout)
    arrange(orders, spec['order'], r['order'])
    return orders


def shows_level(spec, orders, f):
    """정한 수준이 완성된 주문서에 나타나는가. 입력만 보고 알고리즘 결과는 보지 않는다."""
    lo, hi = PRESSURE_RANGE[spec['due']]
    ok = lo <= f['duePressure'] <= hi and len(orders) >= 10 and max(o['qty'] for o in orders) <= max(1, spec['size'] // 10)
    if spec['order'] == 'random' and f['orderDueRankCorr'] is not None:
        ok = ok and abs(f['orderDueRankCorr']) <= .2
    rate = sum(f['optionRate'].values()) / 3
    if 'counts' in spec:
        return ok and .25 <= rate <= .45
    top, de = f['topModelShare'], sum(f['modelCount'].get(m, 0) for m in 'DE') / spec['size']
    ok = ok and OPTION_RANGE[spec['option']][0] <= rate <= OPTION_RANGE[spec['option']][1]
    ok = ok and {'uniform': len(f['modelCount']) == 8 and top <= .25, 'factory': top < .4, 'concentrated': .4 <= top <= .6,
                 'powertrain': .7 <= max(f['hevShare'], 1 - f['hevShare']) <= .9, 'final': .7 <= de <= .9 and f['finalToMrg'] >= .92}[spec['mix']]
    if spec['batch'] == 'mixed':
        cap = spec['size'] // 10
        ok = ok and f['batchMin'] == 1 and f['batchMax'] >= cap - 1
    if ok and spec['relation'] == 'associated':
        if len(orders) < MIN_ASSOC_ORDERS:
            return False
        gap, p = association(orders, 1000, 1)
        ok = ASSOC_RANGE[0] <= gap <= ASSOC_RANGE[1] and p < ASSOC_CHANCE
    return ok


def build(spec, seed, layout):
    for attempt in range(1, 20001):
        orders = draw(spec, seed, attempt, layout)
        f = base.facts(orders, layout)
        if shows_level(spec, orders, f):
            gap, p = association(orders, 1000, 2)
            return orders, {**f, 'modelOptionDependence': round(gap, 4), 'dependenceChance': round(p, 4)}, attempt
    raise SystemExit(f'{seed}: 수준에 맞는 주문서를 만들지 못함 {spec}')


def files(name, split_name, spec, seed, layout):
    if split_name == 'stress':   # 극단 세트는 general-3의 규칙을 그대로 쓴다
        out = base.files(name, split_name, spec, seed, layout)
        meta = json.loads(out['spec.json'])
        meta.update(generator='scripts/make_orders_v1.py', generatorVersion=VERSION, baseGeneratorVersion=base.VERSION)
        return {**out, 'spec.json': dump(meta)}
    orders, f, attempt = build(spec, seed, layout)
    keep = base.build
    base.build = lambda *_: (orders, f, attempt)
    try:
        out = base.files(name, split_name, spec if 'counts' not in spec else {**spec, 'mix': 'external', 'option': 'external', 'relation': 'external', 'batch': 'external'}, seed, layout)
    finally:
        base.build = keep
    meta = json.loads(out['spec.json'])
    meta.update(generator='scripts/make_orders_v1.py', generatorVersion=VERSION, provenance=PROVENANCE, references=REFERENCES)
    if 'counts' in spec:
        given = ['공개 자료 통계 참고', 'Renault 하루의 제품별 대수에서 무작위로 뽑음. CELLO 사양과의 짝은 임의']
        meta['provenance'] = {**PROVENANCE, 'mix': given, 'option': given, 'relation': given}
        meta['external'] = {'source': 'ROADEF Challenge 2005', 'day': spec['day'], 'dayVehicles': sum(spec['counts']), 'dayProducts': len(spec['counts'])}
    return {**out, 'spec.json': dump(meta)}


def dump(x):
    return json.dumps(x, ensure_ascii=False, indent='\t') + '\n'


# ---------- 세트 ----------
def read_design(split_name):
    with open(os.path.join(RESULT, f'design_{split_name}.tsv'), encoding='utf-8', newline='') as f:
        return [{k: int(r[k]) if k == 'size' else r[k] for k in FACTORS} for r in csv.DictReader(f, delimiter='\t')]


def external_sets(split_name, prefix, start):
    with open(os.path.join(RESULT, 'renault_a_day_counts.json'), encoding='utf-8') as f:
        days = json.load(f)['days']
    out = []
    for i, (day, size, due, order) in enumerate(EXTERNAL[split_name], start):
        spec = dict(size=size, mix='external', option='external', relation='external', batch='external', due=due, order=order, day=day, counts=days[day])
        out.append((f'{prefix}{i:02d}_n{size}', split_name, spec, f'{split_name}/{i}'))
    return out


def fixed_sets():
    out = []
    for split_name, prefix in (('development', 'dev'), ('validation', 'val')):
        rows = read_design(split_name)
        out += [(f'{prefix}{i:02d}_n{r["size"]}', split_name, r, f'{split_name}/{i}') for i, r in enumerate(rows, 1)]
        out += external_sets(split_name, prefix, len(rows) + 1)
    stress = base.STRESS + STRESS_NEW   # 앞의 12개는 general-3과 시드까지 같다
    return out + [(f'x{i:02d}_n{r["size"]}', 'stress', r, f'stress/{i}') for i, r in enumerate(stress, 1)]


def renault_days(path):
    """생산일마다 제품(특성 조합)별 대수를 큰 순서로 돌려준다. 같은 날 목적식만 다른 파일은 한 번만 센다."""
    days = {}
    with tarfile.open(path) as t:
        for m in sorted(t.getmembers(), key=lambda m: m.name):
            if not m.name.endswith('/vehicles.txt'):
                continue
            text = io.TextIOWrapper(t.extractfile(m), encoding='latin-1').read()
            rows = [x.strip().rstrip(';').split(';') for x in text.splitlines() if x.strip()][1:]
            today = rows[-1][0]
            name = re.sub(r'_(EP|ENP|RAF)(?=_|$)', '', m.name.split('/')[-2]).upper()
            days.setdefault(name, sorted(collections.Counter(tuple(r[4:]) for r in rows if r[0] == today).values(), reverse=True))
    return days


def holdout_sets(sha, days):
    rows = design(SIZES['holdout'], COVER['holdout'], f'holdout/{sha}')
    out = [(f'hold{i:02d}_n{r["size"]}', 'holdout', r, f'holdout/{sha}/{i}') for i, r in enumerate(rows, 1)]
    r, left, taken = base.rng(VERSION, f'holdout/{sha}', 'external'), sorted(days), {}
    for i in sorted(range(len(HOLDOUT_EXTERNAL)), key=lambda i: -HOLDOUT_EXTERNAL[i][0]):   # 큰 주문서부터 그만큼 생산한 날을 고른다
        day = r.choice([d for d in left if sum(days[d]) >= HOLDOUT_EXTERNAL[i][0]])
        left.remove(day)
        taken[i] = day
    for i, (size, due, order) in enumerate(HOLDOUT_EXTERNAL):
        spec = dict(size=size, mix='external', option='external', relation='external', batch='external', due=due, order=order, day=taken[i], counts=days[taken[i]])
        k = len(rows) + 1 + i
        out.append((f'hold{k:02d}_n{size}', 'holdout', spec, f'holdout/{sha}/{k}'))
    return out


def save(root, items, layout):
    for name, split_name, spec, seed in items:
        d = os.path.join(root, split_name, name)
        os.makedirs(d, exist_ok=True)
        shutil.copy(base.LAYOUT, os.path.join(d, 'layout.json'))
        for f, text in files(name, split_name, copy.deepcopy(spec), seed, layout).items():
            with open(os.path.join(d, f), 'w', encoding='utf-8', newline='\n') as fp:
                fp.write(text)


def sha(path):
    with open(path, 'rb') as f:
        return hashlib.sha256(f.read()).hexdigest()


def manifest():
    """파일마다 해시를 적고, 그 목록의 해시를 데이터셋 해시로 삼는다. 줄 순서는 경로순."""
    lines = []
    for d, _, names in os.walk(OUT):
        for n in names:
            if n != 'SHA256SUMS':
                p = os.path.join(d, n)
                lines.append((os.path.relpath(p, OUT).replace(os.sep, '/'), sha(p)))
    text = ''.join(f'{h}  {p}\n' for p, h in sorted(lines))
    with open(os.path.join(OUT, 'SHA256SUMS'), 'w', encoding='utf-8', newline='\n') as f:
        f.write(text)
    print(len(lines), '개 파일, 데이터셋 해시', hashlib.sha256(text.encode()).hexdigest())


def main():
    with open(base.LAYOUT, encoding='utf-8') as f:
        layout = json.load(f)
    a = sys.argv[1:]
    if a == ['design']:
        for split_name in ('development', 'validation'):
            rows = design(SIZES[split_name], COVER[split_name], split_name)
            with open(os.path.join(RESULT, f'design_{split_name}.tsv'), 'w', encoding='utf-8', newline='') as f:
                w = csv.DictWriter(f, list(FACTORS), delimiter='\t', lineterminator='\n')
                w.writeheader()
                w.writerows(rows)
    elif a == ['make']:
        save(OUT, fixed_sets(), layout)
    elif a == ['check']:
        bad, items = [], fixed_sets()
        for name, split_name, spec, seed in items:
            for f, text in files(name, split_name, spec, seed, layout).items():
                with open(os.path.join(OUT, split_name, name, f), encoding='utf-8') as fp:
                    if fp.read() != text:
                        bad.append(f'{name}/{f}')
        print(f'{len(items)}개 가운데 다른 파일 {len(bad)}개', *bad)
        sys.exit(bool(bad))
    elif a == ['manifest']:
        manifest()
    elif len(a) == 3 and a[0] == 'counts':
        with open(a[1], 'rb') as f:
            sha = hashlib.sha256(f.read()).hexdigest()
        with open(a[2], 'w', encoding='utf-8', newline='\n') as f:
            f.write(dump({'source': 'ROADEF Challenge 2005 ' + os.path.basename(a[1]), 'sha256': sha,
                          'note': '생산일마다 제품(특성 조합)별 대수를 큰 순서로 적은 통계. 원본 차량 목록과 특성은 담지 않는다', 'days': renault_days(a[1])}))
    elif len(a) == 4 and a[0] == 'holdout' and re.fullmatch('[0-9a-f]{40}', a[1]):
        with open(a[2], 'rb') as f:
            raw = f.read()
        if hashlib.sha256(raw).hexdigest() != SHA_B:
            sys.exit('Renault B 세트의 대수 파일이 다르다')
        save(a[3], holdout_sets(a[1], json.loads(raw)['days']), layout)
    else:
        sys.exit(__doc__)


if __name__ == '__main__':
    main()
