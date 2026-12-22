"""일반화 검증용 주문서의 품질을 results/dataset-quality/protocol.md의 합격선으로 채점한다.

  python -I scripts/check_dataset_quality.py <v0.5 클래스 폴더>

v0.5 전략이 들어 있는 plan 소스(main 8ab19de)를 컴파일한 폴더에 scripts/DatasetProbe.java도 함께 컴파일해 둔다.
완료시간과 개선율은 데이터 점검용이며 알고리즘 성능 결과가 아니다."""
import collections
import concurrent.futures
import datetime
import glob
import hashlib
import itertools
import json
import math
import os
import random
import statistics as st
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import make_dataset_general as gen   # noqa: E402

PLAN = gen.PLAN
RESULT = os.path.join(PLAN, 'results', 'dataset-quality')
MAP = os.path.join(PLAN, '..', '..', '..', 'UNREAL', 'TestData', 'map_hong_factoryrun')
SHUFFLES = 10


def load(path):
    with open(path, encoding='utf-8') as f:
        return json.load(f)


def seconds(work, v):
    return (datetime.datetime.fromisoformat(v['dueAt']) - datetime.datetime.fromisoformat(work['startAt'])).total_seconds()


def product(v):
    return v['model'], tuple(sorted(v.get('options') or []))


def input_errors(work, layout):
    vs, e = work['vehicles'], []
    n = len(vs)
    if len({v['vehicleId'] for v in vs}) != n:
        e.append('차량 번호 중복')
    if [v['releaseSeq'] for v in vs] != list(range(1, n + 1)):
        e.append('투입 순서')
    if any(v['model'] not in gen.MODELS or not set(v['options']) <= set(gen.OPTIONS) for v in vs):
        return e + ['차종이나 옵션']   # 작업시간을 계산할 수 없다
    groups = [(k, list(g)) for k, g in itertools.groupby(vs, key=lambda v: v['orderId'])]
    if len({k for k, _ in groups}) != len(groups) or any(len({(product(v), v['dueAt']) for v in g}) > 1 for _, g in groups):
        e.append('주문 묶음')
    if any(seconds(work, v) < gen.work_sec(v, layout) for v in vs):
        e.append('작업시간보다 이른 납기')
    return e


def rank(x):
    return [sum(b < a for b in x) + sum(b == a for b in x) / 2 for a in x]


def spearman(y):
    a, b = rank(range(len(y))), rank(y)
    return st.correlation(a, b)


def expected_products(work):
    """60대를 뽑을 때 나올 제품 종류 수의 기댓값. 60대 주문서면 실제 종류 수와 같다."""
    c, n = collections.Counter(map(product, work['vehicles'])), len(work['vehicles'])
    return sum(1 - math.comb(n - k, 60) / math.comb(n, 60) for k in c.values())


def overlap(a, b):
    return sum(min(v, b.get(k, 0)) for k, v in a.items())


def shares(work):
    vs = work['vehicles']
    return {k: c / len(vs) for k, c in collections.Counter(map(product, vs)).items()}


def signature(work):
    return json.dumps([(product(v), v.get('dueAt') and seconds(work, v)) for v in work['vehicles']])


def reshuffle(src, dst, seed):
    work = load(os.path.join(src, 'workorder.json'))
    groups = [list(g) for _, g in itertools.groupby(work['vehicles'], key=lambda v: v['orderId'])]
    random.Random(seed).shuffle(groups)
    work['vehicles'] = [{**v, 'releaseSeq': i} for i, v in enumerate((v for g in groups for v in g), 1)]
    os.makedirs(dst)
    with open(os.path.join(dst, 'workorder.json'), 'w') as f:
        json.dump(work, f)
    with open(os.path.join(dst, 'layout.json'), 'w') as f:
        json.dump(load(os.path.join(src, 'layout.json')), f)


def simulate(classes, dirs, tmp):
    """폴더 목록을 코어 수만큼 나눠 돌린다."""
    k = os.cpu_count() or 2
    dirs = sorted(dirs, key=lambda d: -len(load(os.path.join(d, 'workorder.json'))['vehicles']))

    def job(i):
        out = os.path.join(tmp, f'out{i}.tsv')
        subprocess.run(['java', '-cp', classes, 'cello.plan.DatasetProbe', out, MAP, *dirs[i::k]], check=True)
        with open(out, encoding='utf-8') as f:
            return f.read().splitlines()
    with concurrent.futures.ThreadPoolExecutor(k) as ex:
        lines = [x for part in ex.map(job, range(min(k, len(dirs)))) for x in part]
    res = {}
    for line in lines:
        name, strategy, violations, kpi = line.split('\t')
        res[name, strategy] = {'violations': int(violations), **json.loads(kpi)}
    return res


def gain(res, name):
    return 100 * (1 - res[name, 'MAKESPAN']['makespanSec'] / res[name, 'FIFO']['makespanSec'])


def main():
    dirs = sorted(glob.glob(os.path.join(gen.OUT, '*', '*')))
    name = os.path.basename
    spec = {name(d): load(os.path.join(d, 'spec.json')) for d in dirs}
    work = {name(d): load(os.path.join(d, 'workorder.json')) for d in dirs}
    layout = load(gen.LAYOUT)
    dev = [k for k in spec if spec[k]['split'] == 'development']
    fair = [k for k in dev if spec[k]['levels']['order'] == 'random']
    with tempfile.TemporaryDirectory() as tmp:
        extra = []
        for d in dirs:
            if name(d) in fair:
                for i in range(SHUFFLES):
                    extra.append(os.path.join(tmp, f'{name(d)}__{i}'))
                    reshuffle(d, extra[-1], f'reshuffle/{name(d)}/{i}')
        res = simulate(sys.argv[1], dirs + extra, tmp)

    rows, checks = [], []

    def check(group, item, value, limit, ok):
        checks.append({'criterion': group, 'item': item, 'value': value, 'limit': limit, 'pass': bool(ok)})

    # 유효성
    errors = {k: input_errors(work[k], layout) for k in spec}
    check('유효성', '입력 오류가 있는 주문서', sum(map(bool, errors.values())), '0', not any(errors.values()))
    bad = sum(r['violations'] > 0 or not r['finished'] or r['completed'] != r['vehicles'] for r in res.values())
    check('유효성', f'제약 위반이나 미완료({len(res)}회 실행)', bad, '0', bad == 0)
    # 현실성
    graded = all(set(spec[k]['provenance']) == set(gen.PROVENANCE) for k in spec)
    check('현실성', '변수별 출처 등급 기록', '전부' if graded else '누락 있음', '전부', graded)
    inside = {}
    for k in dev:
        n = len(work[k]['vehicles'])
        if n >= 30:
            top = max(shares(work[k]).values())
            kinds = expected_products(work[k]) if n >= 60 else None
            inside[k] = .08 <= top <= .57 and (kinds is None or 6 <= kinds <= 37)
    r = sum(inside.values()) / len(inside)
    check('현실성', f'Renault 범위 안({sum(inside.values())}/{len(inside)})', round(r, 4), '0.8 이상', r >= .8)
    # 대표성
    lv = [spec[k]['levels'] for k in dev]
    pairs, need = gen.covered(lv), gen.feasible_pairs()
    check('대표성', '두 조건 조합', f'{pairs}/{need}', '전부', pairs == need and not any(map(gen.excluded, lv)))
    ratio = {f: max(c.values()) / min(c.values()) for f in gen.FACTORS if f != 'size' for c in [collections.Counter(x[f] for x in lv)]}
    check('대표성', '수준별 수의 차이(최대)', round(max(ratio.values()), 3), '1.5배 이하', max(ratio.values()) <= 1.5)
    sizes = [sum(x['size'] == s for x in lv) for s in gen.FACTORS['size']]
    check('대표성', '규모별 수', str(sizes), '[6, 6, 14, 6]', sizes == [6, 6, 14, 6])
    fin = sum(s['stressKind'] == 'FINAL 병목' and s['facts']['bottleneck'] == 'FINAL' for s in spec.values())
    check('대표성', '극단 세트의 FINAL 병목', fin, '4', fin == 4)
    shown = all(gen.shows_level({**s['levels'], 'size': len(work[k]['vehicles'])}, s['facts']) for k, s in spec.items() if k in dev)
    check('대표성', '정한 수준이 실제 주문서에 나타남', '전부' if shown else '아님', '전부', shown)
    # 다양성
    sig = {k: signature(work[k]) for k in spec}
    dup = len(sig) - len(set(sig.values()))
    check('다양성', '같은 주문서', dup, '0', dup == 0)
    comp = {k: tuple(sorted(shares(work[k]).items())) for k in spec}
    u = len({comp[k] for k in dev}) / len(dev)
    check('다양성', '서로 다른 차종·옵션 구성', u, '0.9 이상', u >= .9)
    # 독립성
    seeds = len({s['seed'] for s in spec.values()})
    check('독립성', '서로 다른 시드', f'{seeds}/{len(spec)}', '전부', seeds == len(spec))
    old = {}
    for p in glob.glob(os.path.join(PLAN, 'testdata*', '**', 'workorder.json'), recursive=True):
        if not os.path.abspath(p).startswith(gen.OUT):
            old[os.path.relpath(os.path.dirname(p), PLAN)] = load(p)
    same = set(sig.values()) & {signature(w) for w in old.values()}
    check('독립성', f'기존 주문서 {len(old)}개와 같은 것', len(same), '0', not same)
    sh, near = {k: shares(work[k]) for k in spec}, {}
    pool = {**sh, **{k: shares(w) for k, w in old.items()}}
    for k in spec:
        near[k] = max((round(overlap(sh[k], pool[j]), 4), j) for j in pool if j != k)
    worst = max((v, k) for k, v in near.items())
    check('독립성', f'구성 유사도 최댓값({worst[1]}, {worst[0][1]})', worst[0][0], '0.9 이하', worst[0][0] <= .9)
    # 공정성
    oc = collections.Counter(x['order'] for x in lv)
    check('공정성', '입력 순서 3종의 수', str(dict(oc)), '차이 1.5배 이하', max(oc.values()) <= 1.5 * min(oc.values()))
    rho = {}
    for k in fair:
        y = [seconds(work[k], next(g)) for _, g in itertools.groupby(work[k]['vehicles'], key=lambda v: v['orderId'])]
        if len(y) >= 8 and len(set(y)) >= 2:
            rho[k] = spearman(y)
    m = st.mean(rho.values())
    check('공정성', f'무작위 순서와 납기의 순위상관 평균({len(rho)}개)', round(m, 4), '±0.1 안', abs(m) <= .1)
    diff = {k: gain(res, k) - st.mean(gain(res, f'{k}__{i}') for i in range(SHUFFLES)) for k in fair}
    m = st.mean(diff.values())
    check('공정성', f'다시 섞었을 때 개선율 차이의 평균({len(diff)}개, %포인트)', round(m, 3), '±1 안', abs(m) <= 1)
    check('공정성', '성능을 이유로 뺀 주문서', 0 if len(dev) == 32 and len(spec) == 44 else '확인 필요', '0', len(dev) == 32 and len(spec) == 44)
    # 재현성
    changed = 0
    for n, split, s, seed in gen.fixed_sets():
        for f, text in gen.files(n, split, s, seed, layout).items():
            with open(os.path.join(gen.OUT, split, n, f), encoding='utf-8') as fp:
                changed += fp.read() != text
    check('재현성', '다시 만들었을 때 다른 파일', changed, '0', changed == 0)

    for k in spec:
        fifo = res[k, 'FIFO']['makespanSec']
        loose = st.mean(seconds(work[k], v) >= fifo for v in work[k]['vehicles'])
        rows.append({'scenario': k, 'split': spec[k]['split'], 'inputErrors': errors[k], 'violations': [res[k, s]['violations'] for s in ('FIFO', 'MAKESPAN')],
                     'products60': round(expected_products(work[k]), 2) if len(work[k]['vehicles']) >= 60 else None, 'topProductShare': round(max(sh[k].values()), 4),
                     'insideRenault': inside.get(k), 'nearest': near[k][1], 'nearestOverlap': near[k][0], 'orderDueRankCorr': k in rho and round(rho[k], 4) or None,
                     'dueNeverLateShare': round(loose, 4), 'tardinessUsable': loose <= .5, 'reshuffleGainDiff': k in diff and round(diff[k], 3) or None,
                     'sha256': hashlib.sha256(open(os.path.join(gen.OUT, spec[k]['split'], k, 'workorder.json'), 'rb').read()).hexdigest()})
    os.makedirs(RESULT, exist_ok=True)
    with open(os.path.join(RESULT, 'quality.json'), 'w', encoding='utf-8') as f:
        json.dump({'generatorVersion': gen.VERSION, 'note': '데이터 점검 결과. 알고리즘 성능 결과가 아님', 'checks': checks, 'scenarios': rows}, f, ensure_ascii=False, indent='\t')
        f.write('\n')
    with open(os.path.join(RESULT, 'probe_runs.tsv'), 'w', encoding='utf-8') as f:
        f.write('scenario\tstrategy\tviolations\tmakespanSec\tlateCount\ttotalTardinessSec\n')
        for (k, s), r in sorted(res.items()):
            f.write(f"{k}\t{s}\t{r['violations']}\t{r['makespanSec']:.0f}\t{r['lateCount']}\t{r['totalTardinessSec']:.0f}\n")
    for c in checks:
        print('합격' if c['pass'] else '미달', c['criterion'], c['item'], c['value'], f"(합격선 {c['limit']})", sep=' | ')
    sys.exit(not all(c['pass'] for c in checks))


if __name__ == '__main__':
    main()
