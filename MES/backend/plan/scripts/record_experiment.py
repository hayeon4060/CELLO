#!/usr/bin/env python3
"""새 실행 결과를 results/experiment_master.csv 끝에 붙인다. 기존 행은 건드리지 않는다. 표준 라이브러리만 쓴다.

Java 전략 실행(FIFO를 기준으로 함께 돌린다):
  python3 scripts/record_experiment.py java --experiment E011 --title "v0.5 후보 평가" --purpose "v0.4 대비" \\
      --version v0.5 --rule 0.5.0-draft --split validation --scenarios g1_group3,g2_verify3 [--strategies MAKESPAN,SETUP] \\
      [--label default] [--params '{"MAKESPAN": {"window": 6}}'] [--representative]

Solver·Unreal 등 다른 원시 결과:
  python3 scripts/record_experiment.py import --experiment E012 --title ... --purpose ... --raw results/raw/E012-solver.jsonl
  한 줄이 실행 하나다. 필수: measured_at, algorithm_version, engine, method, strategy, rule_set_version, config_id, scenario_id,
  dataset_split, environment_id, metrics{지표 또는 "지표@목적함수": 값}. 선택: git_commit, reference_run_id, execution_status,
  solver_status, optimality_proven, validation_status(기본 미검증), evidence_type(기본 보고), evidence_ref(기본 이 파일의 줄),
  baseline(true면 뒤에 나오는 같은 시나리오 실행의 기준), note.
  config_id와 environment_id는 experiment_configs.json에 먼저 적는다.
"""
import argparse, csv, hashlib, json, os, platform, subprocess, sys, tempfile
from generate_report import MASTER, RES, check, load

PLAN = os.path.dirname(RES)
REPO = os.path.abspath(os.path.join(PLAN, '..', '..', '..'))
SCENARIO_DIRS = ['UNREAL/TestData', 'MES/backend/plan/testdata_unseen', 'MES/backend/plan/testdata_final',
                 'MES/backend/plan/testdata_v04_unseen', 'MES/backend/plan/testdata_holdout', 'MES/backend/plan/testdata_holdout_v05', 'MES/backend/plan/testdata_opt', 'MES/backend/plan/testdata_capacity',
                 *(f'MES/backend/plan/testdata_v06/{x}' for x in ('development', 'validation', 'stress', 'holdout'))]
STRATEGIES = 'MAKESPAN,SLACK,SETUP,BALANCE'


def git(*a):
    return subprocess.run(['git', '-C', REPO, *a], capture_output=True, text=True, check=True).stdout.strip()


def scenario(name, conf):
    """시나리오 정보. 이미 등록돼 있으면 입력이 그대로인지 확인한다."""
    known = conf['scenarios'].get(name)
    path = known['path'] if known else next((f'{d}/{name}' for d in SCENARIO_DIRS if os.path.exists(os.path.join(REPO, d, name, 'workorder.json'))), None)
    if not path: sys.exit(f'시나리오를 찾을 수 없음: {name}')
    h = hashlib.sha256()
    for f in ('workorder.json', 'layout.json'):
        with open(os.path.join(REPO, path, f), 'rb') as fh: h.update(fh.read().replace(b'\r\n', b'\n'))
    if known:
        if known['input_hash'] != h.hexdigest()[:16]: sys.exit(f'{name}의 입력이 등록된 것과 다르다. 다른 이름의 시나리오로 추가한다')
        return known
    order = json.load(open(os.path.join(REPO, path, 'workorder.json'), encoding='utf-8'))
    layout = json.load(open(os.path.join(REPO, path, 'layout.json'), encoding='utf-8'))
    ids = {v['orderId'] for v in order['vehicles'] if 'orderId' in v}
    # workorder.json의 seed는 생성 시드가 아니므로 옮기지 않는다. 알면 configs에 직접 적는다.
    conf['scenarios'][name] = s = dict(path=path, input_hash=h.hexdigest()[:16], order_count=len(ids) or None, vehicle_count=len(order['vehicles']),
                                       seed=None, has_due=any('dueAt' in v for v in order['vehicles']), cells=len(layout['cells']))
    return s


def run_java(a, conf):
    if git('status', '--porcelain', '--', 'MES/backend/plan/src'): sys.exit('plan/src에 커밋하지 않은 변경이 있다. 먼저 커밋해야 실행 커밋을 남길 수 있다')
    cond = conf['conditions'][a.condition]; params = json.loads(a.params); names = [s for s in a.scenarios.split(',') if s]
    locked = [n for n in names if n in conf.get('locked_scenarios', [])]
    if locked: sys.exit(f'최종 검증용으로 잠근 시나리오라 실행하지 않는다: {", ".join(locked)}')
    if cond.get('base'): sys.exit('Java 실행은 지연 없는 조건만 지원한다')
    specs = [('FIFO', {})] + [(s, params.get(s, {})) for s in a.strategies.split(',')]
    jobs = []
    for n in names:
        path = os.path.join(REPO, scenario(n, conf)['path'])
        jobs += [f'{n}|{s}\t{path}\t' + json.dumps(dict(strategyId=s, ruleSetVersion=a.rule, params=p)) for s, p in specs]
    k = 1
    while os.path.exists(raw := os.path.join(RES, 'raw', f'{a.experiment}-{k}.jsonl')): k += 1
    java = subprocess.run(['java', '-version'], capture_output=True, text=True).stderr
    java = next(l for l in java.splitlines() if 'version "' in l).split('"')[1]
    env = a.environment or f'{platform.system()}-{platform.machine()}-{os.cpu_count()}c-jdk{java}'
    conf['environments'].setdefault(env, dict(cpu=platform.processor() or platform.machine(), logical_cpus=os.cpu_count(), runtime=f'JDK {java}', threads=1))
    with tempfile.TemporaryDirectory() as t:
        src = os.path.join(PLAN, 'src', 'cello', 'plan')
        subprocess.run(['javac', '-encoding', 'UTF-8', '-d', t] + [os.path.join(src, f) for f in sorted(os.listdir(src)) if f.endswith('.java')], check=True)
        with open(os.path.join(t, 'jobs.tsv'), 'w', encoding='utf-8') as f: f.write('\n'.join(jobs) + '\n')
        subprocess.run(['java', '-Dfile.encoding=UTF-8', '-cp', t, 'cello.plan.ExperimentRun', os.path.join(t, 'jobs.tsv'), os.path.join(t, 'raw.jsonl'),
                        str(cond['agv']), str(cond['buffer']), os.path.join(REPO, cond['map']), str(cond['agv_speed_cm_s'])], check=True)
        text = open(os.path.join(t, 'raw.jsonl'), encoding='utf-8').read()
    commit, out = git('rev-parse', 'HEAD'), []
    for line in text.splitlines():
        j = json.loads(line); name, strat = j['key'].split('|'); q = j['kpi']; label = 'default' if strat == 'FIFO' else a.label
        cid = f'{strat}@{a.rule[:3]}/{label}/{a.condition}'
        c = dict(condition=a.condition, strategy=strat, rule_set_version=a.rule, params=j['spec']['params'])
        if conf['configs'].setdefault(cid, c) != c: sys.exit(f'{cid}가 다른 파라미터로 이미 등록돼 있다. --label을 바꾼다')
        m = dict(makespan_sec=q['makespanSec'], setup_count=q['setupCount'], setup_time_sec=q['setupTotalSec'], utilization_gap_pp=q['cellUtilSpreadPct'],
                 completed_vehicle_count=q['completed'], constraint_violation_count=j['violations'], runtime_ms=q['computeMillis'])
        if q['minSlackSec'] is not None:
            m.update(tardy_vehicle_count=q['lateCount'], total_tardiness_sec=q['totalTardinessSec'], max_tardiness_sec=max(0.0, -q['minSlackSec']), min_slack_sec=q['minSlackSec'])
        m['objective_lower_bound@makespan_sec'] = q['bottleneckWorkPerCellSec']
        ok = q['finished'] and q['completed'] == q['vehicles']
        out.append(dict(measured_at=j['finishedAt'], algorithm_version=a.version, git_commit=commit, engine='Java', method='규칙 기반', strategy=strat,
                        rule_set_version=a.rule, config_id=cid, scenario_id=name, dataset_split=a.split, environment_id=env, metrics=m, baseline=strat == 'FIFO',
                        execution_status='완료' if ok else '시간 초과', validation_status='통과' if ok and not j['violations'] else '실패', evidence_type='재현',
                        evidence_ref=f'MES/backend/plan/results/raw/{os.path.basename(raw)}#{j["key"]}'))
    return out, (raw, text)


def read_import(a, conf):
    path = os.path.abspath(a.raw); rel = os.path.relpath(path, REPO).replace(os.sep, '/')
    out = []
    for i, line in enumerate(open(path, encoding='utf-8'), 1):
        r = json.loads(line)
        if rel.startswith('..') and 'evidence_ref' not in r: sys.exit('원시 파일을 저장소에 먼저 넣거나 evidence_ref를 적는다')
        r.setdefault('evidence_ref', f'{rel}#{i}'); scenario(r['scenario_id'], conf); out.append(r)
    return out, None


def append(a, runs, schema, conf, rows):
    n = 1 + max([int(r['run_id'].split('-')[1]) for r in rows if r['experiment_id'] == a.experiment], default=0)
    new, base = [], {}
    for r in runs:
        rid = f'R{a.experiment[1:]}-{n:04d}'; n += 1; s = conf['scenarios'][r['scenario_id']]
        ref = r.get('reference_run_id') or ('' if r.get('baseline') else base.get(r['scenario_id'], ''))
        if r.get('baseline'): base[r['scenario_id']] = rid
        for key, v in r['metrics'].items():
            if v is None: continue
            metric, _, obj = key.partition('@'); unit = schema['metrics'].get(metric, {}).get('unit', '')
            if unit == 'objective': unit = schema['metrics'].get(obj, {}).get('unit', 'objective')
            row = dict(solver_status='해당없음', optimality_proven='', execution_status='완료', validation_status='미검증', evidence_type='보고', value_resolution=0, note='', git_commit='')
            row.update({k: x for k, x in r.items() if k not in ('metrics', 'baseline')})
            if isinstance(row['optimality_proven'], bool): row['optimality_proven'] = str(row['optimality_proven']).lower()
            if isinstance(v, float): v = int(v) if v == int(v) else round(v, 6)
            row.update(experiment_id=a.experiment, run_id=rid, order_count=s['order_count'], vehicle_count=s['vehicle_count'], seed=s['seed'], input_hash=s['input_hash'],
                       config_ref='MES/backend/plan/results/experiment_configs.json', metric_id=metric, objective_id=obj, metric_value=v, unit=unit, reference_run_id=ref)
            new.append({c: '' if row.get(c) is None else str(row[c]) for c in rows[0]})
    return new


def main():
    p = argparse.ArgumentParser(); sub = p.add_subparsers(dest='cmd', required=True)
    j, i = sub.add_parser('java'), sub.add_parser('import')
    for q in (j, i):
        q.add_argument('--experiment', required=True); q.add_argument('--title', required=True); q.add_argument('--purpose', required=True)
    for o in ('--version', '--rule', '--scenarios'): j.add_argument(o, required=True)
    j.add_argument('--split', required=True, choices=['development', 'validation', 'holdout', 'regression', 'stress'])
    j.add_argument('--strategies', default=STRATEGIES); j.add_argument('--label', default='default'); j.add_argument('--params', default='{}')
    j.add_argument('--condition', default='std12'); j.add_argument('--environment'); j.add_argument('--representative', action='store_true', help='이 설정을 버전 대표로 삼아 추이·격차 표에 넣는다')
    i.add_argument('--raw', required=True); a = p.parse_args()
    schema, conf, rows = load(RES); head = dict(title=a.title, purpose=a.purpose)
    if conf['experiments'].setdefault(a.experiment, head) != head: sys.exit(f'{a.experiment}는 다른 실험이 쓰고 있다')
    runs, raw = run_java(a, conf) if a.cmd == 'java' else read_import(a, conf)
    new = append(a, runs, schema, conf, rows)
    if a.cmd == 'java' and a.representative:
        conf['representative'][a.version] = a.label; conf['report']['trend'][a.version] = a.experiment; conf['report']['gap'][a.version] = a.experiment
    errs = check(schema, conf, rows + new)
    if errs: sys.exit('기록하지 않음:\n' + '\n'.join(errs[:20]))
    if raw: open(raw[0], 'x', encoding='utf-8', newline='\n').write(raw[1])
    with open(os.path.join(RES, 'experiment_configs.json'), 'w', encoding='utf-8', newline='\n') as f: json.dump(conf, f, ensure_ascii=False, indent=1); f.write('\n')
    with open(os.path.join(RES, MASTER), 'a', encoding='utf-8', newline='') as f: csv.DictWriter(f, list(rows[0]), lineterminator='\n').writerows(new)
    print(f'{a.experiment}: 실행 {len(runs)}회, {len(new)}행 추가')


if __name__ == '__main__':
    main()
