"""일반화 검증용 주문서 생성기. 규칙과 합격선은 results/dataset-quality/protocol.md. 모든 주문은 합성이다.

  python -I scripts/make_dataset_general.py make                      # 개발용 32개와 극단 12개를 만든다
  python -I scripts/make_dataset_general.py check                     # 저장된 파일이 생성 결과와 같은지 본다
  python -I scripts/make_dataset_general.py holdout <커밋 SHA> <Renault X 세트 zip> <폴더>
                                                                      # 요인 설계 42개와 외부 구조 18개. 알고리즘을 고정한 뒤 한 번만 쓴다

v0.6 생성기(make_dataset_v06.py)는 protocol이 해시로 잠갔으므로 건드리지 않고 따로 둔다.
시각은 가동 시각이다(하루 16시간을 이어 붙인다)."""
import collections
import csv
import datetime
import hashlib
import itertools
import json
import math
import os
import random
import re
import shutil
import statistics
import sys
import zipfile

VERSION = 'general-3'
HERE = os.path.dirname(os.path.abspath(__file__))
PLAN = os.path.dirname(HERE)
LAYOUT = os.path.join(PLAN, '..', '..', '..', 'UNREAL', 'TestData', 'mixmap', 'layout.json')
DESIGN = os.path.join(PLAN, 'results', 'dataset-quality', 'development_design.tsv')   # 승인된 개발용 조건표
OUT = os.path.join(PLAN, 'testdata_general')
START = datetime.datetime.fromisoformat('2026-12-22T06:00:00+09:00')
MODELS, OPTIONS = 'ABCDEFGH', ('ADAS', 'SUNROOF', 'SEAT')
CELL_TYPES = ('TRIM', 'MRG', 'FLEX', 'FINAL', 'INSP')
HEV = set('ADEG')
DAY, LEAD, GRID = 57600, 7200, 1800   # 하루 가동 16시간, 병목 앞뒤 공정 어림값, 납기 단위

FACTORS = {
    'size': [10, 30, 60, 120],
    'mix': ['uniform', 'factory', 'concentrated', 'powertrain', 'final'],
    'option': ['low', 'base', 'high'],
    'relation': ['independent', 'associated'],
    'batch': ['1', '2-4', '8-12', '1-12'],
    'due': ['loose', 'tight', 'urgent', 'daily'],
    'order': ['random', 'clustered', 'urgent_last'],
}
EXCLUDED = {('size', 10, 'batch', '8-12'), ('size', 10, 'due', 'daily'), ('size', 30, 'due', 'daily')}
FACTORY = [22, 16, 14, 12, 8, 8, 12, 8]
RATE = {'low': (.20, .15, .15), 'base': (.40, .30, .30), 'high': (.80, .70, .70), 'seat': (.40, .30, 1), 'all': (1, 1, 1)}
RATE_RANGE = {'low': (.05, .25), 'base': (.25, .45), 'high': (.60, 1)}
BATCH = {'1': (1, 1), '2-4': (2, 4), '8-12': (8, 12), '1-12': (1, 12)}
PRESSURE = {'loose': .75, 'tight': .92, 'daily': .92, 'over110': 1.10, 'over125': 1.25}
ASSOC_TARGET = .25

PROVENANCE = {
    'size': ['CELLO 가정', '표준 60대와 기존 규모 체계'],
    'mix': ['CELLO 가정', '한 차종 집중의 정도만 Renault A·B의 최다 제품 비중(8~57%)을 참고'],
    'option': ['CELLO 가정', '기본 비율은 공장 설계 문서, 낮음과 높음은 임의'],
    'relation': ['추출한 분포', 'Renault 옵션 간 의존 정도 중앙값 25%. 차종과 옵션 관계에 옮긴 것은 CELLO 가정'],
    'batch': ['CELLO 가정', '공개 자료에 주문 단위가 없음'],
    'due': ['CELLO 가정', '날짜 단위는 API 명세의 기본 납기(근무 종료). 압력 값은 임의'],
    'order': ['CELLO 가정', '접수 순서의 실제 자료 없음'],
    'workMin': ['CELLO 가정', '공장 설계값. 실측 출처 없음'],
    'setup': ['CELLO 가정', '공장 설계값. 실측 출처 없음'],
}
REFERENCES = ['ROADEF Challenge 2005 Renault A·B (제품 쏠림, 옵션 의존 정도)', 'NIST e-Handbook 5.3.3 (요인 배치)']

STRESS = [
    dict(size=60, mix='factory', option='base', relation='independent', batch='2-4', due='over110', order='random', kind='납기 초과'),
    dict(size=60, mix='concentrated', option='high', relation='associated', batch='1', due='over125', order='urgent_last', kind='납기 초과'),
    dict(size=60, mix='powertrain', option='low', relation='associated', batch='1-12', due='over110', order='clustered', kind='납기 초과'),
    dict(size=120, mix='uniform', option='base', relation='independent', batch='8-12', due='over125', order='random', kind='납기 초과'),
    dict(size=30, mix='final', option='seat', relation='independent', batch='1', due='tight', order='random', kind='FINAL 병목'),
    dict(size=60, mix='final', option='seat', relation='independent', batch='2-4', due='loose', order='clustered', kind='FINAL 병목'),
    dict(size=60, mix='final', option='seat', relation='independent', batch='1', due='urgent', order='urgent_last', kind='FINAL 병목'),
    dict(size=120, mix='final', option='seat', relation='independent', batch='1-12', due='daily', order='random', kind='FINAL 병목'),
    dict(size=60, mix='one', option='base', relation='independent', batch='2-4', due='tight', order='random', kind='한 차종'),
    dict(size=120, mix='one', option='high', relation='independent', batch='8-12', due='loose', order='urgent_last', kind='한 차종'),
    dict(size=60, mix='uniform', option='all', relation='independent', batch='1', due='tight', order='random', kind='옵션 전부'),
    dict(size=120, mix='factory', option='all', relation='independent', batch='2-4', due='urgent', order='clustered', kind='옵션 전부'),
]

EXTERNAL_SHA = 'd0f3ff26d0d446188d12eef65369233996a6e114be30d06e36ab9b5d3f3c5e30'   # roadef.org Instances_set_X.zip
EXTERNAL_PLAN = [(10, 'loose'), (10, 'tight'), (10, 'urgent'), (30, 'loose'), (30, 'tight'), (30, 'urgent'),
                 *[(60, d) for d in ('loose', 'tight', 'urgent') for _ in range(3)], (120, 'loose'), (120, 'tight'), (120, 'urgent')]


def rng(*key):
    return random.Random(int(hashlib.sha256('/'.join(['cello-general', *map(str, key)]).encode()).hexdigest()[:16], 16))


# ---------- 조건 배치 ----------
def pair_list():
    return list(itertools.combinations(FACTORS, 2))


def covered(rows):
    return len({(a, r[a], b, r[b]) for r in rows for a, b in pair_list()} - EXCLUDED)


def feasible_pairs():
    return sum(len(FACTORS[a]) * len(FACTORS[b]) for a, b in pair_list()) - len(EXCLUDED)


def excluded(r):
    return any(r[a] == x and r[b] == y for a, x, b, y in EXCLUDED)


def design(sizes, seed, tries=4, moves=4000):
    """수준별 수를 고르게 고정하고 자리만 바꿔 두 조건 조합을 모두 넣는다. 다 못 넣으면 오류."""
    n = sum(sizes)

    def score(rows):
        s = 500 * sum(map(excluded, rows))
        for a, b in pair_list():
            c = collections.Counter((r[a], r[b]) for r in rows)
            e = n / len(FACTORS[a]) / len(FACTORS[b])
            for x in FACTORS[a]:
                for y in FACTORS[b]:
                    s += (c[x, y] - e) ** 2 / e + (50 if not c[x, y] and (a, x, b, y) not in EXCLUDED else 0)
        return s
    best = None
    for t in range(tries):
        r, col = rng(seed, 'design', t), {}
        for k, lv in FACTORS.items():
            col[k] = [x for x, c in zip(lv, sizes) for _ in range(c)] if k == 'size' else [lv[i % len(lv)] for i in range(n)]
            r.shuffle(col[k])
        rows, temp = [{k: col[k][i] for k in FACTORS} for i in range(n)], 2.0
        cur = score(rows)
        for _ in range(moves):
            k = r.choice(list(FACTORS))
            i, j = r.sample(range(n), 2)
            if rows[i][k] == rows[j][k]:
                continue
            rows[i][k], rows[j][k] = rows[j][k], rows[i][k]
            new = score(rows)
            if new <= cur or r.random() < math.exp((cur - new) / temp):
                cur = new
            else:
                rows[i][k], rows[j][k] = rows[j][k], rows[i][k]
            temp *= .999
        if best is None or cur < best[0]:
            best = cur, rows
    rows = best[1]
    if any(map(excluded, rows)) or covered(rows) != feasible_pairs():
        raise SystemExit('조건 배치 실패')
    return rows


# ---------- 주문서 1개 ----------
def entropy(p):
    return 0 if p in (0, 1) else -p * math.log2(p) - (1 - p) * math.log2(1 - p)


def dependence(prob, share):
    """옵션 엔트로피 가운데 차종으로 설명되는 비율."""
    tot = part = 0
    for j in range(3):
        mean = sum(s * prob[m][j] for m, s in zip(MODELS, share))
        tot += entropy(mean)
        part += entropy(mean) - sum(s * entropy(prob[m][j]) for m, s in zip(MODELS, share))
    return part / tot if tot else 0


def option_prob(rate, relation, share, r):
    if relation == 'independent':
        return {m: tuple(rate) for m in MODELS}
    sign = {m: [r.choice((-1, 1)) for _ in rate] for m in MODELS}

    def at(strength):
        out = {m: [0] * 3 for m in MODELS}
        for j, base in enumerate(rate):
            lo, hi = -40, 40   # 전체 장착률이 base가 되도록 절편을 맞춘다
            for _ in range(60):
                mid = (lo + hi) / 2
                p = [1 / (1 + math.exp(-mid - strength * sign[m][j])) for m in MODELS]
                lo, hi = (mid, hi) if sum(s * x for s, x in zip(share, p)) < base else (lo, mid)
            for m, x in zip(MODELS, p):
                out[m][j] = x
        return out
    lo, hi = 0, 12
    for _ in range(40):
        mid = (lo + hi) / 2
        lo, hi = (mid, hi) if dependence(at(mid), share) < ASSOC_TARGET else (lo, mid)
    return at(hi)


def split_batches(n, lo, hi, r):
    hi = min(hi, max(1, n * 2 // 5))
    lo = min(lo, hi)
    while True:
        out = []
        while sum(out) < n:
            out.append(r.randint(lo, hi))
        if sum(out) == n:
            return out


def external_days(path):
    """생산일마다 특성 조합별 대수를 읽는다. 도장색과 원본의 순서는 쓰지 않는다."""
    days = {}
    with zipfile.ZipFile(path) as z:
        for name in sorted(n for n in z.namelist() if n.endswith('/vehicles.txt')):
            rows = [x.strip().rstrip(';').split(';') for x in z.read(name).decode('latin-1').splitlines() if x.strip()][1:]
            today = rows[-1][0]   # 앞부분은 전날 생산분이다
            days[name.split('/')[-2]] = collections.Counter(tuple(r[4:]) for r in rows if r[0] == today)
    return days


def external_specs(days, seed):
    """하루를 한 번만 쓴다. 큰 주문서부터 그만큼 생산한 날을 고른다."""
    r, left, out = rng(seed, 'external'), sorted(days), {}
    for i in sorted(range(len(EXTERNAL_PLAN)), key=lambda i: -EXTERNAL_PLAN[i][0]):
        size, due = EXTERNAL_PLAN[i]
        day = r.choice([d for d in left if sum(days[d].values()) >= size])
        left.remove(day)
        out[i] = dict(size=size, mix='external', option='external', relation='external', batch='1', due=due, order='random', day=day, classes=days[day])
    return [out[i] for i in range(len(EXTERNAL_PLAN))]


def draw_external(spec, r):
    """하루에서 차를 뽑고, 특성 조합을 CELLO의 64개 사양에 임의로 짝짓는다. 짝에는 뜻이 없다."""
    picked = collections.Counter(r['mix'].sample([k for k, c in sorted(spec['classes'].items()) for _ in range(c)], spec['size']))
    products = [(m, [o for o, on in zip(OPTIONS, bits) if on]) for m in MODELS for bits in itertools.product((0, 1), repeat=3)]
    r['option'].shuffle(products)
    orders = []
    for i, (_, c) in enumerate(sorted(picked.items(), key=lambda x: (-x[1], x[0]))):
        m, opts = products[min(i, len(products) - 1)]   # 64개를 넘으면 드문 조합을 합친다
        orders += [{'model': m, 'qty': 1, 'options': opts} for _ in range(c)]
    return orders


def draw(spec, seed, attempt, layout):
    r = {k: rng(seed, attempt, k) for k in ('batch', 'mix', 'option', 'due', 'order')}
    if 'classes' in spec:
        orders = draw_external(spec, r)
        set_due(spec, orders, r['due'], layout)
        r['order'].shuffle(orders)
        return orders, None
    qty = split_batches(spec['size'], *BATCH[spec['batch']], r['batch'])
    main = r['mix'].choice(MODELS)
    if spec['mix'] == 'uniform':
        weight = [1] * 8
    elif spec['mix'] == 'factory':
        weight = FACTORY
    elif spec['mix'] == 'one':
        weight = [int(m == main) for m in MODELS]
    elif spec['mix'] == 'concentrated':
        rest = sum(w for m, w in zip(MODELS, FACTORY) if m != main)
        weight = [rest if m == main else w for m, w in zip(MODELS, FACTORY)]
    elif spec['mix'] == 'powertrain':
        side = [m for m in MODELS if (m in HEV) == (main in HEV)]
        a, b = (sum(w for m, w in zip(MODELS, FACTORY) if (m in side) == x) for x in (True, False))
        weight = [w * (.8 / a if m in side else .2 / b) for m, w in zip(MODELS, FACTORY)]
    else:
        weight = [15, 0, 0, 40, 40, 0, 5, 0]
    share = [w / sum(weight) for w in weight]
    if spec['mix'] == 'uniform':
        deck = []
        while len(deck) < len(qty):
            d = list(MODELS)
            r['mix'].shuffle(d)
            deck += d
        models = deck[:len(qty)]
    else:
        models = r['mix'].choices(MODELS, share, k=len(qty))
    prob = option_prob(RATE[spec['option']], spec['relation'], share, r['option'])
    orders = [{'model': m, 'qty': q, 'options': [o for o, p in zip(OPTIONS, prob[m]) if r['option'].random() < p]} for m, q in zip(models, qty)]
    set_due(spec, orders, r['due'], layout)
    # 입력 순서
    r['order'].shuffle(orders)
    if spec['order'] == 'clustered':
        first = {}
        for i, o in enumerate(orders):
            first.setdefault(o['model'], i)
        orders.sort(key=lambda o: first[o['model']])
    elif spec['order'] == 'urgent_last':
        orders.sort(key=lambda o: -o['dueSec'])
    return orders, dependence(prob, share)


def work_sec(o, layout, cell=None):
    t = layout['models'][o['model']]['workMin']
    return 60 * sum(t[c] + sum(layout['optionAddMin'][x].get(c, 0) for x in o['options']) for c in ([cell] if cell else CELL_TYPES))


def set_due(spec, orders, r, layout):
    rank = orders[:]
    r.shuffle(rank)
    urgent = max(1, round(len(rank) * .3))
    acc = 0
    for i, o in enumerate(rank):
        acc += work_sec(o, layout, 'MRG') * o['qty'] / 2
        rho = PRESSURE.get(spec['due']) or PRESSURE['tight' if i < urgent else 'loose']
        need = LEAD + acc / rho
        if spec['due'] == 'daily':
            o['dueSec'] = math.ceil(need / DAY) * DAY
        else:   # 이 주문을 혼자 처리해도 필요한 시간(작업 + 이동 어림 30분 + 병목 연속 처리)
            alone = work_sec(o, layout) + 1800 + (math.ceil(o['qty'] / 2) - 1) * work_sec(o, layout, 'MRG')
            o['dueSec'] = math.ceil(max(need, alone) / GRID) * GRID


def rank_corr(due):
    """입력 순서와 납기의 순위상관. 주문이 8건보다 적거나 납기가 한 가지면 재지 않는다."""
    if len(due) < 8 or len(set(due)) < 2:
        return None
    rank = lambda x: [sum(b < a for b in x) + sum(b == a for b in x) / 2 for a in x]
    return statistics.correlation(rank(range(len(due))), rank(due))


def facts(orders, layout):
    n, rho = sum(o['qty'] for o in orders), rank_corr([o['dueSec'] for o in orders])
    c = collections.Counter()
    for o in orders:
        c[o['model']] += o['qty']
    cells = collections.Counter(x['type'] for x in layout['cells'])
    load = {t: sum(work_sec(o, layout, t) * o['qty'] for o in orders) / cells[t] / 3600 for t in CELL_TYPES}
    due, acc, press = sorted((o['dueSec'], work_sec(o, layout, 'MRG') * o['qty'] / 2) for o in orders), 0, 0
    for i, (d, w) in enumerate(due):
        acc += w
        if (i + 1 == len(due) or due[i + 1][0] != d):
            press = max(press, acc / (d - LEAD)) if d > LEAD else math.inf
    return {
        'modelCount': dict(sorted(c.items())), 'topModelShare': round(max(c.values()) / n, 4),
        'hevShare': round(sum(v for m, v in c.items() if m in HEV) / n, 4),
        'optionRate': {x: round(sum(o['qty'] for o in orders if x in o['options']) / n, 4) for x in OPTIONS},
        'orderCount': len(orders), 'batchMin': min(o['qty'] for o in orders), 'batchMax': max(o['qty'] for o in orders),
        'orderDueRankCorr': rho if rho is None else round(rho, 4),
        'dueValues': len({o['dueSec'] for o in orders}), 'duePressure': round(press, 4),
        'loadHourPerCell': {k: round(v, 3) for k, v in load.items()}, 'bottleneck': max(load, key=load.get),
        'finalToMrg': round(load['FINAL'] / load['MRG'], 4)}


def shows_level(spec, f):
    """뽑힌 주문서에 정한 수준이 실제로 나타나는가. 입력만 본다."""
    top, de = f['topModelShare'], sum(f['modelCount'].get(m, 0) for m in 'DE') / spec['size']
    ok = {'factory': top < .4, 'concentrated': .4 <= top <= .6, 'powertrain': .7 <= max(f['hevShare'], 1 - f['hevShare']) <= .9}.get(spec['mix'], True)
    if spec['mix'] == 'final':
        ok = .7 <= de <= .9 and (f['finalToMrg'] > 1 if spec['option'] == 'seat' else .92 <= f['finalToMrg'] <= 1)
    if spec['option'] in RATE_RANGE:
        lo, hi = RATE_RANGE[spec['option']]
        ok = ok and lo <= sum(f['optionRate'].values()) / 3 <= hi
    if spec['batch'] == '1-12':   # 8~12대나 2~4대 묶음과 구별되게 작은 주문과 큰 주문을 모두 둔다
        ok = ok and f['batchMin'] <= 3 and f['batchMax'] >= (3 if spec['size'] == 10 else 8)
    if spec['relation'] == 'associated':
        ok = ok and .1 <= f['modelOptionDependence'] <= .5
    if spec['order'] == 'random' and f['orderDueRankCorr'] is not None:   # 우연히 납기순이나 그 반대로 치우친 순서를 피한다
        ok = ok and abs(f['orderDueRankCorr']) <= .2
    if spec['due'].startswith('over'):
        ok = ok and f['duePressure'] > 1
    return ok


def build(spec, seed, layout):
    for attempt in range(1, 5001):
        orders, dep = draw(spec, seed, attempt, layout)
        f = {**facts(orders, layout), 'modelOptionDependence': dep if dep is None else round(abs(dep), 4)}
        if shows_level(spec, f):
            return orders, f, attempt
    raise SystemExit(f'{seed}: 수준에 맞는 주문서를 만들지 못함 {spec}')


def files(name, split, spec, seed, layout):
    orders, f, attempt = build(spec, seed, layout)
    vs = []
    for i, o in enumerate(orders, 1):
        for _ in range(o['qty']):
            k = len(vs) + 1
            vs.append({'vehicleId': f'V-{k:04d}', 'orderId': f'O-{i:04d}', 'model': o['model'], 'options': o['options'], 'releaseSeq': k,
                       'releaseAt': 0, 'dueAt': (START + datetime.timedelta(seconds=o['dueSec'])).isoformat()})
    work = {'runId': 'R-' + name.upper(), 'scheduleId': 'S-' + name.upper(), 'startAt': START.isoformat(), 'seed': 1, 'stepSec': 1, 'vehicles': vs,
            'cellRules': ['noSetup', 'shortestWait', 'nearest'], 'agvCount': 12, 'bufferSize': {k: 3 for k in CELL_TYPES}, 'variation': {'workTimePct': 0}}
    meta = {'scenarioId': name, 'split': split, 'synthetic': True, 'generator': 'scripts/make_dataset_general.py', 'generatorVersion': VERSION,
            'seed': seed, 'attempt': attempt, 'levels': {k: spec[k] for k in FACTORS}, 'stressKind': spec.get('kind'), 'facts': f,
            'provenance': PROVENANCE, 'references': REFERENCES,
            'orderHash': hashlib.sha256(json.dumps([[v['model'], v['options'], v['dueAt'], v['orderId']] for v in vs]).encode()).hexdigest()[:16]}
    if 'classes' in spec:
        given = ['추출한 분포', 'Renault 하루의 특성 조합별 대수에서 무작위로 뽑음. CELLO 사양과의 짝은 임의']
        meta['provenance'] = {**PROVENANCE, 'mix': given, 'option': given, 'relation': given}
        meta['external'] = {'source': 'ROADEF Challenge 2005 Instances_set_X.zip', 'sha256': EXTERNAL_SHA, 'day': spec['day'], 'dayVehicles': sum(spec['classes'].values())}
    dump = lambda x: json.dumps(x, ensure_ascii=False, indent='\t') + '\n'
    return {'workorder.json': dump(work), 'spec.json': dump(meta)}


def fixed_sets():
    with open(DESIGN, encoding='utf-8', newline='') as f:
        rows = [{k: int(r[k]) if k == 'size' else r[k] for k in FACTORS} for r in csv.DictReader(f, delimiter='\t')]
    out = [(f'g{i:02d}_n{r["size"]}', 'development', r, f'development/{i}') for i, r in enumerate(rows, 1)]
    return out + [(f'x{i:02d}_n{r["size"]}', 'stress', r, f'stress/{i}') for i, r in enumerate(STRESS, 1)]


def holdout_sets(sha, days):
    rows = design((9, 9, 15, 9), f'holdout/{sha}') + external_specs(days, f'holdout/{sha}')
    return [(f'h{i:02d}_n{r["size"]}', 'holdout', r, f'holdout/{sha}/{i}') for i, r in enumerate(rows, 1)]


def save(root, items, layout):
    for name, split, spec, seed in items:
        d = os.path.join(root, split, name)
        os.makedirs(d, exist_ok=True)
        shutil.copy(LAYOUT, os.path.join(d, 'layout.json'))
        for f, text in files(name, split, spec, seed, layout).items():
            with open(os.path.join(d, f), 'w', encoding='utf-8', newline='\n') as fp:
                fp.write(text)


def main():
    layout = json.load(open(LAYOUT, encoding='utf-8'))
    a = sys.argv[1:]
    if a == ['make']:
        save(OUT, fixed_sets(), layout)
    elif a == ['check']:
        bad = []
        items = fixed_sets()
        for name, split, spec, seed in items:
            for f, text in files(name, split, spec, seed, layout).items():
                if open(os.path.join(OUT, split, name, f), encoding='utf-8').read() != text:
                    bad.append(f'{name}/{f}')
        print(f'{len(items)}개 가운데 다른 파일 {len(bad)}개', *bad)
        sys.exit(bool(bad))
    elif len(a) == 4 and a[0] == 'holdout' and re.fullmatch('[0-9a-f]{40}', a[1]):
        with open(a[2], 'rb') as f:
            if hashlib.sha256(f.read()).hexdigest() != EXTERNAL_SHA:
                sys.exit('Renault X 세트 원본이 다르다')
        save(a[3], holdout_sets(a[1], external_days(a[2])), layout)
    else:
        sys.exit(__doc__)


if __name__ == '__main__':
    main()
