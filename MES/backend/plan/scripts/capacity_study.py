#!/usr/bin/env python3
"""하루(16시간) 생산 가능 수량 연구: 차종, 옵션, 묶음을 바꾸며 대수를 늘려 본다. 합성 주문이며 Java 예측값이다(Unreal 실행 아님).

  python3 scripts/capacity_study.py run <규칙 0.5가 있는 plan 폴더> <작업 폴더> <출력 JSONL>
  python3 scripts/capacity_study.py summary <출력 JSONL>

주문은 UNREAL/TestData/v2_tools.py의 make_orders로 만든다(기존 60대 주문서와 같은 방식, 대수만 다름). 납기는 모두 시작 후 16시간.
공장 조건은 std12(셀 12, AGV 12, 버퍼 3, 0.4 m/s, map_hong_factoryrun), 규칙 0.5.0-draft, 전략 5종.
하한은 opt/bounds.py의 완료시간 하한이다. 하한이 16시간을 넘으면 어떤 순서로도 그 주문을 16시간 안에 모두 끝낼 수 없다.
샤시 부하 = 샤시(MRG) 두 셀의 작업+셋업 ÷ (2 × 16시간). 100% 이하여도 빈 공장에서 시작하면 앞뒤 공정 시간 때문에 16시간을 넘을 수 있다."""
import collections, importlib.util, json, os, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
DATA = os.path.abspath(os.path.join(HERE, '..', '..', '..', '..', 'UNREAL', 'TestData'))
DAY = 57600
BASE = [22, 16, 14, 12, 8, 8, 12, 8]
O = lambda a, r, s: [('ADAS', a), ('SUNROOF', r), ('SEAT', s)]
STD = O(.4, .3, .3)
# 이름: (설명, A~H 비중, 옵션 선택률, 주문당 대수). base에서 한 번에 한 조건만 바꾼다.
CASES = {
    'base': ('기준: 8종 문서 비중, 기본 옵션, 3대 묶음', BASE, STD, 3),
    'mix_light': ('샤시 작업이 짧은 차종 위주(A·C·G)', [25, 0, 35, 0, 0, 0, 40, 0], STD, 3),
    'mix_heavy': ('샤시 작업이 긴 차종 위주(B·F·H)', [0, 35, 0, 0, 0, 40, 0, 25], STD, 3),
    'mix_hev': ('HEV 편중', [30, 6, 6, 20, 14, 3, 17, 4], STD, 3),
    'mix_ev': ('EV 편중', [8, 25, 22, 5, 3, 15, 5, 17], STD, 3),
    'mix_verify3': ('3종(A 50, B 30, C 20)', [50, 30, 20, 0, 0, 0, 0, 0], STD, 3),
    'mix_final': ('파이널 작업이 긴 차종 위주(D·E)', [15, 0, 0, 40, 40, 0, 5, 0], STD, 3),
    'opt_none': ('옵션 없음', BASE, O(0, 0, 0), 3),
    'opt_all': ('모든 차에 옵션 3종', BASE, O(1, 1, 1), 3),
    'batch1': ('1대씩 섞인 주문', BASE, STD, 1),
    'batch10': ('10대씩 묶인 주문', BASE, STD, 10),
}
SIZES, SEEDS = list(range(42, 73, 3)), [7101, 7102, 7103, 7104, 7105]
LB_SIZES = (57, 60, 63)   # 하한은 오래 걸려 판단이 갈리는 대수에서만 계산한다
STRATEGIES = ['FIFO', 'MAKESPAN', 'SLACK', 'SETUP', 'BALANCE']


def tools():
    spec = importlib.util.spec_from_file_location('v2_tools', os.path.join(DATA, 'v2_tools.py'))
    m = importlib.util.module_from_spec(spec); spec.loader.exec_module(m)
    return m


def jobs_of():
    return [(c, s, n) for c in CASES for s in SEEDS for n in SIZES + ([80, 100] if c == 'base' else [])]


def build(t, work, job):
    case, seed, n = job; _, share, opt, batch = CASES[case]
    t.OPTIONS = opt
    orders = t.make_orders(share, batch, seed, n)
    for o in orders: o['dueSec'] = DAY
    d = os.path.join(work, 'sc', f'{case}-{seed}-{n}'); os.makedirs(d, exist_ok=True)
    t.dump(os.path.join(d, 'workorder.json'), t.workorder(os.path.basename(d), t.vehicles_from(orders), ['shortestWait', 'nearest'], 12, 3))
    with open(os.path.join(DATA, 'mixmap', 'layout.json'), 'rb') as a, open(os.path.join(d, 'layout.json'), 'wb') as b: b.write(a.read())
    return d


def lower_bound(plan, cp, work, d):
    inst = os.path.join(work, os.path.basename(d) + '.inst.json')
    subprocess.run(['java', '-cp', cp, 'cello.plan.ExportInstance', d, inst, '--agv', '12', '--buffer', '3', '--map', os.path.join(DATA, 'map_hong_factoryrun'), '--speed', '40'], check=True, capture_output=True)
    code = 'import sys,json;sys.path.insert(0,sys.argv[1]);from bounds import makespan_lb;from cello_cp import load;print(json.dumps(makespan_lb(load(sys.argv[2]))[0]))'
    return json.loads(subprocess.run([sys.executable, '-c', code, os.path.join(plan, 'opt'), inst], check=True, capture_output=True, text=True).stdout)


def run(plan, work, out):
    plan = os.path.abspath(plan); cp = os.path.join(work, 'out'); src = os.path.join(plan, 'src', 'cello', 'plan'); os.makedirs(cp, exist_ok=True)
    subprocess.run(['javac', '-encoding', 'UTF-8', '-d', cp] + [os.path.join(src, f) for f in os.listdir(src) if f.endswith('.java') and f != 'ExperimentRun.java']
                   + [os.path.join(HERE, '..', 'src', 'cello', 'plan', 'ExperimentRun.java')], check=True, capture_output=True)   # 기록용 실행기는 이 폴더의 것을 쓴다
    t = tools(); todo = jobs_of(); dirs = [build(t, work, j) for j in todo]; k = os.cpu_count() or 1

    def part(i):
        f = os.path.join(work, f'jobs{i}.tsv'); r = os.path.join(work, f'raw{i}.jsonl')
        with open(f, 'w', encoding='utf-8') as h:
            for d in dirs[i::k]:
                for s in STRATEGIES: h.write(f'{os.path.basename(d)}|{s}\t{d}\t' + json.dumps(dict(strategyId=s, ruleSetVersion='0.5.0-draft', params={})) + '\n')
        if not os.path.exists(r): subprocess.run(['java', '-Dfile.encoding=UTF-8', '-cp', cp, 'cello.plan.ExperimentRun', f, r, '12', '3', os.path.join(DATA, 'map_hong_factoryrun'), '40'], check=True)
        return [json.loads(x) for x in open(r, encoding='utf-8')]

    with ThreadPoolExecutor(k) as p:
        runs = {j['key']: j for x in p.map(part, range(k)) for j in x}
        lbs = list(p.map(lambda x: lower_bound(plan, cp, work, x[1]) if x[0][2] in LB_SIZES else None, zip(todo, dirs)))
    with open(out, 'w', encoding='utf-8', newline='\n') as f:
        for (case, seed, n), d, lb in zip(todo, dirs, lbs):
            r = dict(case=case, seed=seed, vehicles=n, makespan_lb_sec=lb, runs={})
            for s in STRATEGIES:
                j = runs[f'{os.path.basename(d)}|{s}']; q = j['kpi']; mrg = [v for c, v in q['cellUtil'].items() if c.startswith('MRG')]
                assert len(mrg) == 2 and q['finished'], d
                r['runs'][s] = dict(makespan_sec=q['makespanSec'], done_16h=q['completedWithin16h'], tardy=q['lateCount'], violations=j['violations'],
                                    mrg_load_pct=round(100 * sum(mrg) * q['makespanSec'] / 2 / DAY, 2), setup_count=q['setupCount'], bottleneck=q['bottleneckType'])
            f.write(json.dumps(r, ensure_ascii=False) + '\n')


def summary(path):
    rows = [json.loads(x) for x in open(path, encoding='utf-8')]; by = collections.defaultdict(dict)
    for r in rows: by[r['case'], r['seed']][r['vehicles']] = r
    def top(g, ok):   # 작은 대수부터 늘려 처음 실패하기 직전의 대수. 시험한 간격(3대)만큼 거칠다
        best = 0
        for n in SIZES:
            if not ok(g[n]): break
            best = n
        return best
    span = lambda v: str(v[0]) if v[0] == v[-1] else f'{v[0]}~{v[-1]}'
    mean = lambda v: sum(v) / len(v)
    print('| 구성 | 16시간 안에 모두 완료: FIFO | 최선 전략 | 샤시 부하 100% 이하: FIFO | MAKESPAN | 60대일 때 MAKESPAN 완료(h) / 부하(%) | 60대 하한(h) |\n|---|---|---|---|---|---|---|')
    for case in CASES:
        gs = [by[case, s] for s in SEEDS]; f = lambda ok: span(sorted(top(g, ok) for g in gs)); m = [g[60]['runs']['MAKESPAN'] for g in gs]
        print('|', ' | '.join([CASES[case][0], f(lambda r: r['runs']['FIFO']['makespan_sec'] <= DAY), f(lambda r: min(x['makespan_sec'] for x in r['runs'].values()) <= DAY),
              f(lambda r: r['runs']['FIFO']['mrg_load_pct'] <= 100), f(lambda r: r['runs']['MAKESPAN']['mrg_load_pct'] <= 100),
              f"{mean([x['makespan_sec'] for x in m]) / 3600:.1f} / {mean([x['mrg_load_pct'] for x in m]):.0f}",
              '~'.join(f'{v / 3600:.1f}' for v in (min(g[60]['makespan_lb_sec'] for g in gs), max(g[60]['makespan_lb_sec'] for g in gs)))]), '|')
    print('\n| 대수(기준 구성) | FIFO 완료(h) / 부하(%) / 16h 안 완료(대) | MAKESPAN 완료(h) / 부하(%) / 16h 안 완료(대) |\n|---|---|---|')
    for n in SIZES + [80, 100]:
        print(f'| {n} |', ' | '.join('{:.1f} / {:.0f} / {:.1f}'.format(*(mean([by['base', s][n]['runs'][k][m] for s in SEEDS]) / d for m, d in (('makespan_sec', 3600), ('mrg_load_pct', 1), ('done_16h', 1)))) for k in ('FIFO', 'MAKESPAN')), '|')
    for n in LB_SIZES: print(f'\n{n}대: 하한만으로 16시간 초과가 증명된 주문', sum(r['makespan_lb_sec'] > DAY for r in rows if r['vehicles'] == n), '/', sum(r['vehicles'] == n for r in rows), end='')
    print('\n제약 위반', sum(x['violations'] for r in rows for x in r['runs'].values()), '건, 실행', sum(len(r['runs']) for r in rows), '회')


if __name__ == '__main__':
    {'run': run, 'summary': summary}[sys.argv[1]](*sys.argv[2:])
