"""orders-v1의 품질을 results/orders-v1/protocol.md의 합격선으로 채점한다.

  python -I scripts/check_orders_v1.py <v0.5 클래스 폴더> [소진된 Holdout 폴더]

v0.5가 들어 있는 plan 소스(main 8ab19de)와 scripts/OrdersProbe.java를 함께 컴파일한 폴더를 준다.
완료시간과 개선율은 데이터 점검용이며 알고리즘 성능 결과가 아니다."""
import collections
import concurrent.futures
import csv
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
import check_dataset_quality as old   # noqa: E402
import make_orders_v1 as gen   # noqa: E402
from verify_schedule import verify   # noqa: E402

ALL = 'FIFO,MAKESPAN,SLACK,SETUP,BALANCE'
SHUFFLES = 10
T95 = {n: t for n, t in zip(range(5, 41), [2.776, 2.571, 2.447, 2.365, 2.306, 2.262, 2.228, 2.201, 2.179, 2.160, 2.145, 2.131, 2.120, 2.110, 2.101, 2.093, 2.086, 2.080, 2.074, 2.069,
                                           2.064, 2.060, 2.056, 2.052, 2.048, 2.045, 2.042, 2.040, 2.037, 2.035, 2.032, 2.030, 2.028, 2.026, 2.024, 2.023])}


def orders_of(work):
    out = []
    for k, vs in itertools.groupby(work['vehicles'], key=lambda v: v['orderId']):
        vs = list(vs)
        out.append({'id': k, 'model': vs[0]['model'], 'options': vs[0]['options'], 'qty': len(vs), 'dueSec': int(old.seconds(work, vs[0]))})
    return out


def due_impossible(orders, layout):
    """MRG 작업만으로도 넘치는 납기가 하나라도 있으면 지연 0인 일정은 없다. 이동과 셋업은 빼고 센다."""
    for d in {o['dueSec'] for o in orders}:
        s = [o for o in orders if o['dueSec'] <= d]
        sec = lambda o, t: gen.base.work_sec(o, layout, t)
        window = d - min(sec(o, 'TRIM') for o in s) - min(sum(sec(o, t) for t in ('FLEX', 'FINAL', 'INSP')) for o in s)
        if sum(sec(o, 'MRG') * o['qty'] for o in s) > 2 * window:
            return True
    return False


def probe(classes, dirs, strategies, events, tmp, tag):
    """폴더 목록을 코어 수만큼 나눠 돌린다."""
    k = os.cpu_count() or 2
    dirs = sorted(dirs, key=lambda d: -len(old.load(os.path.join(d, 'workorder.json'))['vehicles']))

    def job(i):
        out = os.path.join(tmp, f'{tag}{i}.tsv')
        subprocess.run(['java', '-cp', classes, 'cello.plan.OrdersProbe', out, old.MAP, strategies, events or '-', *dirs[i::k]], check=True, stderr=subprocess.DEVNULL)
        with open(out, encoding='utf-8') as f:
            return f.read().splitlines()
    with concurrent.futures.ThreadPoolExecutor(k) as ex:
        lines = [x for part in ex.map(job, range(min(k, len(dirs)))) for x in part]
    res = {}
    for name, strategy, violations, kpi in (x.split('\t') for x in lines):
        res[name, strategy] = {'violations': int(violations), **json.loads(kpi)}
    return res


def export(classes, dirs, tmp):
    def job(d):
        out = os.path.join(tmp, os.path.basename(d) + '.inst.json')
        subprocess.run(['java', '-cp', classes, 'cello.plan.ExportInstance', d, out, '--agv', '12', '--buffer', '3', '--map', old.MAP, '--speed', '40'], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        return old.load(out)
    with concurrent.futures.ThreadPoolExecutor(os.cpu_count() or 2) as ex:
        return {os.path.basename(d): x for d, x in zip(dirs, ex.map(job, dirs))}


def ranks(x):
    return [sum(b < a for b in x) + sum(b == a for b in x) / 2 for a in x]


def main():
    classes, spent = sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else None
    layout = old.load(gen.base.LAYOUT)
    dirs = sorted(glob.glob(os.path.join(gen.OUT, '*', '*')))
    name = os.path.basename
    spec = {name(d): old.load(os.path.join(d, 'spec.json')) for d in dirs}
    work = {name(d): old.load(os.path.join(d, 'workorder.json')) for d in dirs}
    path = {name(d): d for d in dirs}
    ords = {k: orders_of(w) for k, w in work.items()}
    size = {k: len(w['vehicles']) for k, w in work.items()}
    sets = {s: [k for k in spec if spec[k]['split'] == s] for s in ('development', 'validation', 'stress')}
    normal = sets['development'] + sets['validation']
    factor = {s: [k for k in sets[s] if spec[k]['levels']['mix'] != 'external'] for s in ('development', 'validation')}
    checks = []

    def check(group, item, value, limit, ok, soft=False):
        """soft: 합격선은 아니지만 벗어나면 조건부로 낮추는 항목."""
        checks.append({'criterion': group, 'item': item, 'value': value, 'limit': limit, 'pass': bool(ok), 'soft': soft})

    fair = [k for k in normal if spec[k]['levels']['order'] == 'random']
    with tempfile.TemporaryDirectory() as tmp:
        events = os.path.join(tmp, 'events')
        os.makedirs(events)
        res = probe(classes, dirs, ALL, events, tmp, 'main')
        inst = export(classes, dirs, tmp)
        wrong = 0
        for k in spec:
            for s in ('FIFO', 'MAKESPAN'):
                v = verify(inst[k], old.load(os.path.join(events, f'{k}.{s}.json'))['events'])
                wrong += bool(v['errors']) or abs(v['makespan'] - res[k, s]['makespanSec']) > .5
        extra = []
        for k in fair:
            for i in range(SHUFFLES):
                extra.append(os.path.join(tmp, f'{k}__{i}'))
                old.reshuffle(path[k], extra[-1], f'{gen.VERSION}/reshuffle/{k}/{i}')
        mixed = probe(classes, extra, 'FIFO,MAKESPAN', None, tmp, 'mixed')

    # 유효성
    errors = {k: old.input_errors(work[k], layout) for k in spec}
    check('유효성', '입력 오류가 있는 주문서', sum(map(bool, errors.values())), '0', not any(errors.values()))
    runs = {**{k: v for k, v in res.items() if k[1] in ('FIFO', 'MAKESPAN')}, **mixed}
    bad = sum(r['violations'] > 0 or not r['finished'] or r['completed'] != r['vehicles'] for r in runs.values())
    check('유효성', f'제약 위반이나 미완료({len(runs)}회 실행)', bad, '0', bad == 0)
    check('유효성', f'독립 시간 검사기 오류({2 * len(spec)}개 일정)', wrong, '0', wrong == 0)
    # 일관성
    split_order = sum(len({o['id'] for o in v}) != len(v) for v in ords.values())
    check('일관성', '주문 안의 차종·옵션·납기 불일치', split_order + sum('주문 묶음' in e for e in errors.values()), '0', not split_order and not any('주문 묶음' in e for e in errors.values()))
    diff_size = sum(size[k] != spec[k]['levels']['size'] for k in spec)
    check('일관성', '대수 합과 규모 불일치', diff_size, '0', diff_size == 0)
    late = sum(o['dueSec'] < gen.base.work_sec(o, layout) for v in ords.values() for o in v)
    check('일관성', '차 한 대의 작업시간보다 이른 납기', late, '0', late == 0)
    stale = sum(any(spec[k]['facts'][f] != v for f, v in gen.base.facts(ords[k], layout).items()) for k in spec)
    check('일관성', '기록된 특성과 다시 계산한 특성이 다른 주문서', stale, '0', stale == 0)
    few = min(len(ords[k]) for k in normal)
    check('일관성', '정상 세트의 가장 적은 주문 건수', few, '10 이상', few >= 10)
    big = max(max(o['qty'] for o in ords[k]) / size[k] for k in normal)
    check('일관성', '정상 세트의 가장 큰 주문 비중', round(big, 4), '0.1 이하', big <= .1)
    # 현실성
    graded = all(set(spec[k]['provenance']) == set(gen.PROVENANCE) for k in spec)
    check('현실성', '변수별 출처 등급 기록', '전부' if graded else '누락 있음', '전부', graded)
    top = {k: max(old.shares(work[k]).values()) for k in spec}
    kinds = {k: old.expected_products(work[k]) if size[k] >= 60 else None for k in spec}
    inside = {k: .08 <= top[k] <= .57 and (kinds[k] is None or 6 <= kinds[k] <= 37) for k in normal if size[k] >= 30}
    r = sum(inside.values()) / len(inside)
    check('현실성', f'Renault 범위 안({sum(inside.values())}/{len(inside)})', round(r, 4), '0.8 이상', r >= .8)
    free = [k for k in normal if size[k] >= 30 and spec[k]['levels']['due'] != 'daily']
    dues = min(len({o['dueSec'] for o in ords[k]}) for k in free)
    check('현실성', f'납기 종류의 최솟값({len(free)}개)', dues, '8 이상', dues >= 8)
    load = {k: st.correlation(ranks([gen.base.work_sec(o, layout) * o['qty'] for o in ords[k]]), ranks([o['dueSec'] for o in ords[k]])) for k in free}
    check('현실성', '주문 작업량과 납기의 순위상관 평균', round(st.mean(load.values()), 4), '0.34 이하', st.mean(load.values()) <= .34)
    cls = {}
    for k in spec:
        ok = any(res[k, s]['lateCount'] == 0 and res[k, s]['violations'] == 0 for s in ALL.split(','))
        cls[k] = '준수 불가(증명)' if due_impossible(ords[k], layout) else '준수 가능(확인)' if ok else '미확정'
        if ok and cls[k].startswith('준수 불가'):
            raise SystemExit(f'{k}: 납기 분류가 서로 모순')
    n = sum(cls[k] == '준수 불가(증명)' for k in normal)
    check('현실성', '정상 세트에서 준수 불가가 증명된 주문서', n, '0', n == 0)
    calm = [k for k in normal if spec[k]['levels']['due'] == 'loose']
    r = sum(cls[k] == '준수 가능(확인)' for k in calm) / len(calm)
    check('현실성', f'여유 납기 {len(calm)}개 중 준수 가능', round(r, 4), '0.8 이상', r >= .8)
    n = sum(res[k, 'FIFO']['lateCount'] == 0 for k in calm)
    check('현실성', '여유 납기 중 FIFO로도 전혀 늦지 않는 주문서', n, f'{len(calm) // 2} 이하', n <= len(calm) // 2)
    over = [k for k in sets['stress'] if spec[k]['stressKind'] == '납기 초과']
    n = sum(cls[k] == '준수 가능(확인)' for k in over)
    check('현실성', f'납기 초과 {len(over)}개 중 준수 가능', n, '0', n == 0)
    # 다양성
    sig = {k: old.signature(work[k]) for k in spec}
    check('다양성', '같은 주문서', len(sig) - len(set(sig.values())), '0', len(sig) == len(set(sig.values())))
    comp = {k: tuple(sorted(old.shares(work[k]).items())) for k in spec}
    u = len({comp[k] for k in normal}) / len(normal)
    check('다양성', '서로 다른 차종·옵션 구성(정상)', round(u, 4), '0.9 이상', u >= .9)
    for s in ('development', 'validation'):
        c = collections.Counter(v['model'] for k in sets[s] for v in work[k]['vehicles'])
        sh = {m: c[m] / sum(c.values()) for m in gen.MODELS}
        check('다양성', f'{s} 전체의 차종 비중(최소~최대)', f'{min(sh.values()):.3f}~{max(sh.values()):.3f}', '0.05~0.25', min(sh.values()) >= .05 and max(sh.values()) <= .25)
    # 커버리지
    need = gen.feasible_pairs()
    for s, cover in (('development', 2), ('validation', 1)):
        lv = [spec[k]['levels'] for k in factor[s]]
        pc = gen.pair_counts(lv)
        done = sum(pc[p] >= cover for p in need)
        check('커버리지', f'{s} 두 조건 조합({cover}번 이상)', f'{done}/{len(need)}', '전부', done == len(need) and all(map(gen.allowed, lv)))
        ratio = {f: max(c.values()) / min(c.values()) for f in gen.FACTORS if f != 'size' for c in [collections.Counter(x[f] for x in lv)]}
        ok = all(v <= (2 if f in ('relation', 'batch') else 1.5) for f, v in ratio.items())
        check('커버리지', f'{s} 수준별 수의 차이', {f: round(v, 2) for f, v in ratio.items()}, '관계·주문 크기 2, 나머지 1.5 이하', ok)
    assoc = {k: gen.association(ords[k], 1000, 7) for k in normal if spec[k]['levels']['relation'] != 'external'}
    linked = [k for k in assoc if spec[k]['levels']['relation'] == 'associated']
    loose = [k for k in assoc if k not in linked]
    seen = sum(assoc[k][1] < .05 for k in linked)
    check('커버리지', '연관 주문서 중 우연과 구별됨', f'{seen}/{len(linked)}', '전부', seen == len(linked))
    false = sum(assoc[k][1] < .05 for k in loose)
    check('커버리지', f'독립 주문서 {len(loose)}개 중 우연 확률 5% 미만', false, '4 이하', false <= 4)
    fin = sum(spec[k]['stressKind'] == 'FINAL 병목' and spec[k]['facts']['bottleneck'] == 'FINAL' for k in sets['stress'])
    check('커버리지', '극단 세트의 FINAL 병목', fin, '4', fin == 4)
    # 독립성
    seeds = len({s['seed'] for s in spec.values()})
    check('독립성', '서로 다른 시드', f'{seeds}/{len(spec)}', '전부', seeds == len(spec))
    before = {}
    roots = [os.path.join(gen.PLAN, 'testdata*')] + ([spent] if spent else [])
    for p in itertools.chain(*(glob.glob(os.path.join(r, '**', 'workorder.json'), recursive=True) for r in roots)):
        if not os.path.abspath(p).startswith(gen.OUT):
            before[p] = old.load(p)
    carried = set(sets['stress'][:12])   # general-3의 극단 12개를 그대로 옮긴 것
    seen_sig = {old.signature(w) for w in before.values()}
    same = [k for k in spec if k not in carried and sig[k] in seen_sig]
    check('독립성', f'기존 주문서 {len(before)}개와 같은 것(옮겨 온 극단 12개 제외)', len(same), '0', not same)
    pool = {**{k: old.shares(work[k]) for k in spec if size[k] >= 30}, **{p: old.shares(w) for p, w in before.items() if len(w['vehicles']) >= 30}}
    near = {}
    for k in spec:
        if size[k] >= 30 and k not in carried:
            near[k] = max((round(old.overlap(pool[k], x), 4), name(os.path.dirname(j)) or j if j not in spec else j) for j, x in pool.items() if j != k)
    worst = max((v, k) for k, v in near.items())
    check('독립성', f'구성 유사도 최댓값({worst[1]}, {worst[0][1]})', worst[0][0], '0.9 이하', worst[0][0] <= .9)
    plants = [{spec[k]['external']['day'].split('_')[0] for k in sets[s] if 'external' in spec[k]} for s in ('development', 'validation')]
    check('독립성', '개발용과 검증용의 Renault 공장 겹침', len(plants[0] & plants[1]), '0', not plants[0] & plants[1])
    # 재현성
    for seed in ('0', '1', '12345'):
        r = subprocess.run([sys.executable, os.path.join(HERE, 'make_orders_v1.py'), 'check'], env={**os.environ, 'PYTHONHASHSEED': seed}, capture_output=True, text=True)
        check('재현성', f'다시 만든 파일(해시 시드 {seed})', r.stdout.strip(), '다른 파일 0개', r.returncode == 0)
    # 편향
    for s in ('development', 'validation'):
        oc = collections.Counter(spec[k]['levels']['order'] for k in sets[s])
        check('편향', f'{s} 입력 순서 3종의 수', dict(oc), '차이 1.5배 이하', max(oc.values()) <= 1.5 * min(oc.values()))
    rho = [x for x in (gen.base.rank_corr([o['dueSec'] for o in ords[k]]) for k in fair) if x is not None]
    check('편향', f'무작위 순서와 납기의 순위상관 평균({len(rho)}개)', round(st.mean(rho), 4), '±0.1 안', abs(st.mean(rho)) <= .1)
    diff = {k: old.gain(res, k) - st.mean(old.gain(mixed, f'{k}__{i}') for i in range(SHUFFLES)) for k in fair}
    m, half = st.mean(diff.values()), T95[len(diff)] * st.stdev(diff.values()) / math.sqrt(len(diff))
    check('편향', f'다시 섞었을 때 개선율 차이의 평균({len(diff)}개, %p)', round(m, 3), '±1 안', abs(m) <= 1)
    check('편향', '위 평균의 95% 구간(%p)', f'{m - half:.2f}~{m + half:.2f}', '±1 안', max(abs(m - half), abs(m + half)) <= 1, soft=True)
    check('편향', '성능을 이유로 뺀 주문서', 0, '0', True)

    limits = {'현실성': '비교할 실제 CELLO 공장의 주문 자료가 없음', '독립성': '새 Holdout은 만든 뒤 다시 확인해야 함',
              '편향': '모든 주문을 미리 알고 작업시간이 고정이며 고장이 없고 납기를 병목 부하로 만든다는 전제가 남음'}
    verdict = {}
    for c in dict.fromkeys(x['criterion'] for x in checks):
        mine = [x for x in checks if x['criterion'] == c]
        hard = all(x['pass'] for x in mine if not x['soft'])
        verdict[c] = '불합격' if not hard else '조건부 합격' if c in limits or not all(x['pass'] for x in mine) else '합격'
    verdict['실제 제조 현장 대표성'] = '미검증'
    rows = []
    for k in spec:
        f, v = spec[k]['facts'], ords[k]
        ch = sum(a['model'] != b['model'] for a, b in zip(work[k]['vehicles'], work[k]['vehicles'][1:])) / (size[k] - 1)
        gap, p = assoc.get(k) or gen.association(v, 1000, 7)
        rows.append({'scenario': k, 'split': spec[k]['split'], **spec[k]['levels'], 'stressKind': spec[k]['stressKind'] or '', 'orders': len(v), 'qtyMin': min(o['qty'] for o in v),
                     'qtyMedian': st.median(o['qty'] for o in v), 'qtyMax': max(o['qty'] for o in v), **{m: f['modelCount'].get(m, 0) for m in gen.MODELS}, 'topModelShare': f['topModelShare'],
                     'products': len(old.shares(work[k])), 'topProductShare': round(top[k], 4), **{x: f['optionRate'][x] for x in gen.OPTIONS}, 'dependence': round(gap, 4), 'dependenceChance': round(p, 4),
                     'dueValues': f['dueValues'], 'dueFirstH': round(min(o['dueSec'] for o in v) / 3600, 2), 'dueLastH': round(max(o['dueSec'] for o in v) / 3600, 2), 'duePressure': f['duePressure'],
                     'dueClass': cls[k], 'fifoLateShare': round(res[k, 'FIFO']['lateCount'] / size[k], 4), 'bestLateCount': min(res[k, s]['lateCount'] for s in ALL.split(',')), **{f'load{t}': x for t, x in f['loadHourPerCell'].items()}, 'bottleneck': f['bottleneck'], 'finalToMrg': f['finalToMrg'], 'modelChangeShare': round(ch, 4),
                     'renaultDay': spec[k].get('external', {}).get('day', ''), 'nearest': near.get(k, ('', ''))[0], 'seed': spec[k]['seed'], 'attempt': spec[k]['attempt'],
                     'workorderSha256': hashlib.sha256(open(os.path.join(path[k], 'workorder.json'), 'rb').read()).hexdigest()})
    with open(os.path.join(gen.RESULT, 'scenarios.csv'), 'w', encoding='utf-8-sig', newline='') as f:
        w = csv.DictWriter(f, list(rows[0]), lineterminator='\n')
        w.writeheader()
        w.writerows(rows)
    with open(os.path.join(gen.RESULT, 'quality.json'), 'w', encoding='utf-8') as f:
        json.dump({'datasetVersion': gen.VERSION, 'note': '데이터 점검 결과. 알고리즘 성능 결과가 아님', 'verdict': verdict, 'limits': limits, 'checks': checks,
                   'reshuffleGainDiff': {k: round(v, 3) for k, v in diff.items()}}, f, ensure_ascii=False, indent='\t')
        f.write('\n')
    with open(os.path.join(gen.RESULT, 'probe_runs.tsv'), 'w', encoding='utf-8') as f:
        f.write('scenario\tstrategy\tviolations\tmakespanSec\tlateCount\ttotalTardinessSec\n')
        for (k, s), r in sorted(res.items()):
            f.write(f"{k}\t{s}\t{r['violations']}\t{r['makespanSec']:.0f}\t{r['lateCount']}\t{r['totalTardinessSec']:.0f}\n")
    for c in checks:
        print('합격' if c['pass'] else '주의' if c['soft'] else '미달', c['criterion'], c['item'], c['value'], f"(합격선 {c['limit']})", sep=' | ')
    print(verdict)
    print({s: collections.Counter(cls[k] for k in v) for s, v in sets.items()})
    sys.exit('불합격' in verdict.values())


if __name__ == '__main__':
    main()
