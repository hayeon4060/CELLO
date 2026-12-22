#!/usr/bin/env python3
"""experiment_master.csv를 검사하고 비교표·그래프(HTML 한 파일)를 만든다. 표준 라이브러리만 쓴다.

  python3 scripts/generate_report.py --check [--against origin/main]   검사만(추가 전용 확인 포함)
  python3 scripts/generate_report.py --out report.html                 검사 후 보고서 생성
"""
import argparse, csv, html, io, json, math, os, statistics as st, subprocess, sys
from collections import defaultdict

RES = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'results')
MASTER = 'experiment_master.csv'
RUN_COLS_EXCLUDED = {'metric_id', 'metric_value', 'unit', 'objective_id', 'value_resolution', 'note', 'evidence_ref'}
STRATS = ['MAKESPAN', 'SETUP', 'BALANCE', 'SLACK']
ALL = ['FIFO'] + STRATS


def load(res):
    schema = json.load(open(os.path.join(res, 'experiment_schema.json'), encoding='utf-8'))
    conf = json.load(open(os.path.join(res, 'experiment_configs.json'), encoding='utf-8'))
    with open(os.path.join(res, MASTER), encoding='utf-8', newline='') as f:
        rows = list(csv.DictReader(f))
    return schema, conf, rows


def check(schema, conf, rows, against=None, res=RES):
    """규칙 위반 목록을 돌려준다. 비어 있으면 통과."""
    err, seen, attrs, M = [], set(), {}, schema['metrics']
    byrun = {r['run_id']: r for r in rows if r['metric_id'] != 'run_void'}
    for i, r in enumerate(rows, 2):
        def bad(msg): err.append(f'{i}행 {r["run_id"]} {r["metric_id"]}: {msg}')
        for c in schema['required']:
            if r.get(c) in (None, ''): bad(f'{c} 비어 있음')
        for c, vals in schema['enums'].items():
            if r[c] not in vals: bad(f'{c}={r[c]} 허용값 아님')
        m = M.get(r['metric_id'])
        if not m: bad('사전에 없는 지표'); continue
        if r['metric_id'] == 'run_void':
            if not r['note'] or r['run_id'] not in byrun: bad('무효 행에는 사유와 존재하는 run_id가 필요')
            continue
        want = M[r['objective_id']]['unit'] if m['unit'] == 'objective' and r['objective_id'] in M else m['unit']
        if m['unit'] != 'objective' and r['unit'] != want: bad(f'단위 {r["unit"]} ≠ {want}')
        if r['metric_value'] == '':
            if r['execution_status'] == '완료': bad('완료 실행의 값이 비어 있음(행을 만들지 않는다)')
        else:
            try:
                if not math.isfinite(float(r['metric_value'])): bad('값이 유한하지 않음')
            except ValueError: bad('숫자가 아님')
        k = (r['run_id'], r['metric_id'], r['objective_id'])
        if k in seen: bad('같은 실행·지표가 두 번')
        seen.add(k)
        a = tuple(v for c, v in r.items() if c not in RUN_COLS_EXCLUDED)
        if attrs.setdefault(r['run_id'], a) != a: bad('같은 run_id인데 실행 정보가 다름')
        if r['evidence_type'] in ('재현', '코드 확인') and not r['git_commit']: bad('재현·코드 확인에는 git_commit 필요')
        if r['config_id'] not in conf['configs']: bad('configs에 없는 config_id')
        if r['experiment_id'] not in conf['experiments']: bad('experiments에 없는 experiment_id')
        if r['environment_id'] not in conf['environments']: bad('environments에 없는 environment_id')
        s = conf['scenarios'].get(r['scenario_id'])
        if not s: bad('scenarios에 없는 scenario_id')
        elif s['input_hash'] != r['input_hash']: bad('input_hash가 시나리오 정의와 다름')
        if m.get('derived') and not (r['reference_run_id'] and r['objective_id'] and r['note']): bad('파생 지표 저장에는 기준 실행·objective_id·note 필요')
        if r['metric_id'].startswith('objective_') and not r['objective_id']: bad('objective_id 필요')
        ref = byrun.get(r['reference_run_id'])
        if r['reference_run_id'] and not ref: bad('기준 실행이 없음')
        elif ref and ref['input_hash'] != r['input_hash']: bad('기준 실행과 입력이 다름')
        if r['optimality_proven'] == 'true' and (r['engine'] != 'Exact Solver' or r['solver_status'] != 'OPTIMAL'): bad('최적성 증명은 Exact Solver의 OPTIMAL만')
        if r['metric_id'] == 'optimality_gap_exact_pct' and not (ref and ref['optimality_proven'] == 'true'): bad('증명된 최적해가 기준이 아님')
    if against:
        rel = subprocess.run(['git', '-C', res, 'ls-files', '--full-name', MASTER], capture_output=True, text=True).stdout.strip()
        old = subprocess.run(['git', '-C', res, 'show', f'{against}:{rel}'], capture_output=True)
        if old.returncode == 0 and not open(os.path.join(res, MASTER), 'rb').read().replace(b'\r\n', b'\n').startswith(old.stdout.replace(b'\r\n', b'\n')):
            err.append(f'{against}의 기존 행이 바뀌거나 지워짐(추가 전용 위반)')
    return err


class Run:
    def __init__(self, r, conf):
        self.a, self.m = r, {}
        self.cond = conf['configs'][r['config_id']]['condition']
        self.label = r['config_id'].split('/')[1]
    def __getattr__(self, k): return self.a[k]
    def get(self, metric, obj=''): return self.m.get((metric, obj))


def runs_of(rows, conf):
    void = {r['run_id'] for r in rows if r['metric_id'] == 'run_void'}
    out = {}
    for r in rows:
        if r['run_id'] in void or r['metric_value'] == '' or r['validation_status'] == '실패': continue
        out.setdefault(r['run_id'], Run(r, conf)).m[r['metric_id'], r['objective_id']] = float(r['metric_value'])
    return out


def improvement(run, base, metric):
    """FIFO 대비 개선율(%). 원시값이 있으면 계산하고, 없으면 저장된 비율을 쓴다."""
    v, b = run.get(metric), base.get(metric) if base else None
    if v is not None and b: return 100 * (b - v) / b
    return run.get('improvement_vs_baseline_pct', metric)


def primary(run, base):
    """전략의 1차 KPI 이득(클수록 좋음)과 단위."""
    s = run.strategy
    if s == 'MAKESPAN': return improvement(run, base, 'makespan_sec')
    if s == 'SETUP': return improvement(run, base, 'setup_time_sec')
    k, sign, div = ('utilization_gap_pp', -1, 1) if s == 'BALANCE' else ('min_slack_sec', 1, 60)
    v, b = run.get(k), base.get(k)
    return None if v is None or b is None else sign * (v - b) / div


UNIT = {'MAKESPAN': '완료시간 단축 %', 'SETUP': '셋업시간 감소 %', 'BALANCE': '가동률 격차 감소 %p', 'SLACK': '최소 여유 증가 분'}


def success(run, base):
    """TuneV04.condV04와 같은 기준: 1차 KPI 개선 + 지연 대수 ≤ FIFO + 전략별 조건."""
    g = primary(run, base)
    if g is None: return None
    ok = g > 1e-9 and (run.get('tardy_vehicle_count') or 0) <= (base.get('tardy_vehicle_count') or 0)
    mk, su = improvement(run, base, 'makespan_sec'), improvement(run, base, 'setup_time_sec')
    if run.strategy != 'MAKESPAN': ok = ok and mk >= -2 - 1e-9
    if run.strategy == 'BALANCE': ok = ok and su >= -1e-9
    return ok


# ---------- 출력 ----------
CSS = """body{font:15px/1.6 system-ui,sans-serif;max-width:1000px;margin:32px auto;padding:0 16px;color:#191919;background:#fff}
h1{font-size:24px}h2{font-size:18px;margin-top:40px}p.n{color:#666;font-size:13px}
.t{overflow-x:auto}table{border-collapse:collapse;font-size:13px;margin:12px 0}th,td{padding:4px 10px;border-bottom:1px solid #e4e4e4;text-align:right;white-space:nowrap}
th:first-child,td:first-child,th.l,td.l{text-align:left}th{color:#666;font-weight:600}svg{max-width:100%;height:auto}svg text{font:12px system-ui,sans-serif;fill:#666}"""
PAL = {'FIFO': '#8a8a8a', 'MAKESPAN': '#257de0', 'SETUP': '#f47230', 'BALANCE': '#00b894', 'SLACK': '#f2a600'}


def fmt(v, d=1, plus=False):
    return '–' if v is None else f'{v:{"+" if plus else ""},.{d}f}'


def table(head, body):
    if not body: return '<p class="n">해당 데이터 없음</p>'
    h = ''.join(f'<th>{html.escape(x)}</th>' for x in head)
    return f'<div class="t"><table><tr>{h}</tr>' + ''.join('<tr>' + ''.join(f'<td>{html.escape(str(c))}</td>' for c in r) + '</tr>' for r in body) + '</table></div>'


def nice(hi):
    p = 10 ** math.floor(math.log10(hi)); return next(p * k for k in (1, 2, 2.5, 5, 10) if p * k * 4 >= hi)


def frame(hi, W, H, L, B, unit):
    step = nice(hi); n = math.ceil(hi / step - 1e-9); top = step * n
    y = lambda v: H - B - (H - B - 40) * v / top
    s = f'<text x="{L}" y="14">{html.escape(unit)}</text>'
    for k in range(n + 1):
        s += f'<line x1="{L}" x2="{W-10}" y1="{y(k*step)}" y2="{y(k*step)}" stroke="#e4e4e4"/><text x="{L-6}" y="{y(k*step)+4}" text-anchor="end">{k*step:g}</text>'
    return y, s


def legend(names, x, y=30):
    s = ''
    for n in names:
        s += f'<rect x="{x}" y="{y-9}" width="10" height="10" rx="2" fill="{PAL[n]}"/><text x="{x+14}" y="{y}">{n}</text>'; x += 100
    return s


def bars(groups, series, val, unit, d=1):
    W, H, L, B = 860, 280, 50, 30; vals = [val(g, s) for g in groups for s in series]; hi = max([v for v in vals if v is not None] + [0])
    if hi <= 0: return ''
    y, svg = frame(hi, W, H, L, B, unit); gw = (W - L - 10) / len(groups); bw = min(24, (gw - 16) / len(series) - 2)
    for i, g in enumerate(groups):
        x0 = L + gw * i + (gw - (bw + 2) * len(series)) / 2
        for j, s in enumerate(series):
            v = val(g, s)
            if v is None: continue
            x, t, b = x0 + j * (bw + 2), y(max(v, 0)), y(0); r = min(4, (b - t) / 2)
            svg += f'<path d="M{x},{b}V{t+r}Q{x},{t} {x+r},{t}H{x+bw-r}Q{x+bw},{t} {x+bw},{t+r}V{b}Z" fill="{PAL[s]}"><title>{g} · {s}: {v:.{d}f}</title></path><text x="{x+bw/2}" y="{t-4}" text-anchor="middle" style="font-size:10px">{v:.{d}f}</text>'
        svg += f'<text x="{L+gw*(i+.5)}" y="{H-10}" text-anchor="middle">{html.escape(g)}</text>'
    return f'<svg viewBox="0 0 {W} {H}" role="img" aria-label="{html.escape(unit)}">{svg}{legend(series, L + 170, 14) if len(series) > 1 else ""}</svg>'


def lines(xs, series, val, unit, xl):
    W, H, L, B = 860, 300, 50, 30; hi = max(val(x, s) or 0 for x in xs for s in series); y, svg = frame(hi, W, H, L, B, unit)
    X = lambda v: L + 20 + (W - L - 60) * v / max(xs)
    for s in series:
        pts = [(x, val(x, s)) for x in xs if val(x, s) is not None]
        svg += f'<polyline points="{" ".join(f"{X(a)},{y(b)}" for a, b in pts)}" fill="none" stroke="{PAL[s]}" stroke-width="2" stroke-linejoin="round"/>'
        for a, b in pts: svg += f'<circle cx="{X(a)}" cy="{y(b)}" r="4.5" fill="{PAL[s]}" stroke="#fff" stroke-width="2"><title>{s} · {a}{xl}: {b:.1f}</title></circle>'
    for a in xs: svg += f'<text x="{X(a)}" y="{H-10}" text-anchor="middle">{a}{xl}</text>'
    return f'<svg viewBox="0 0 {W} {H}" role="img" aria-label="{html.escape(unit)}">{svg}{legend(series, L + 170, 14)}</svg>'


def report(schema, conf, rows):
    R = runs_of(rows, conf); rep, RP = conf['representative'], conf['report']; out = []
    H = lambda t, n='': out.append(f'<h2>{t}</h2>' + (f'<p class="n">{n}</p>' if n else ''))
    base = {(r.experiment_id, r.scenario_id, r.cond, r.environment_id): r for r in R.values() if r.strategy == 'FIFO'}
    B = lambda r: base.get((r.experiment_id, r.scenario_id, r.cond, r.environment_id))
    main = [r for r in R.values() if r.engine == 'Java' and r.cond == 'std12' and r.dataset_split != 'regression']
    isrep = lambda r: r.strategy in ('FIFO', 'BALANCE') or r.label == rep.get(r.algorithm_version)

    def agg(rs):
        """한 전략·버전·집합의 요약. 평균·최악은 1차 KPI를 계산할 수 있는 시나리오만."""
        g = [x for x in (primary(r, B(r)) for r in rs) if x is not None]; ok = [x for x in (success(r, B(r)) for r in rs) if x is not None]
        late = [(r.get('tardy_vehicle_count') or 0, B(r).get('tardy_vehicle_count') or 0, r.get('total_tardiness_sec') or 0) for r in rs]
        imp = lambda m: [x for x in (improvement(r, B(r), m) for r in rs) if x is not None]
        mean = lambda v: st.mean(v) if v else None
        return dict(n=len(rs), mean=mean(g), worst=min(g) if g else None, ok=f'{sum(ok)}/{len(ok)}' if ok else '–', mk=mean(imp('makespan_sec')), su=mean(imp('setup_time_sec')), late=int(sum(a for a, _, _ in late)), flate=int(sum(b for _, b, _ in late)), tard=sum(c for *_, c in late) / 60)
    # 1
    H('1. FIFO 및 버전별 KPI 비교', '대표 설정(v0.2·v0.3 탐색값, v0.4 기본값), Java 예측. 실험마다 시나리오 집합이 달라 행끼리 바로 비교하지 않는다. 같은 조건의 FIFO 실행이 없는 실험은 뺐다. 버전 비교는 3절을 본다. 성공 = 1차 KPI 개선이면서 지연 대수가 FIFO 이하이고 전략별 조건을 지킨 시나리오. 모든 버전에 v0.4 채택 기준을 똑같이 적용해, 당시 기준을 쓴 v0.2·v0.3 문서의 BALANCE 성공 수와 다르다.')
    grp = defaultdict(list)
    for r in main:
        if r.strategy != 'FIFO' and isrep(r) and B(r): grp[r.experiment_id, r.dataset_split, r.strategy, r.algorithm_version].append(r)
    od = {'development': 0, 'validation': 1, 'holdout': 2, 'stress': 3}
    body = []
    for k in sorted(grp, key=lambda k: (k[0], od[k[1]], STRATS.index(k[2]), k[3])):
        a = agg(grp[k]); body.append([k[0], k[1], k[2], k[3], a['n'], UNIT[k[2]], fmt(a['mean']), fmt(a['worst']), a['ok'], fmt(a['mk']), fmt(a['su']), f"{a['late']} ({a['flate']})", fmt(a['tard'], 0)])
    out.append(table(['실험', '집합', '전략', '버전', '시나리오', '1차 KPI', '평균', '최악', '성공', '완료시간 개선 %', '셋업 개선 %', '지연 대수(FIFO)', '총 지연 분'], body))
    # 2
    H('2. 동일 시나리오 전략별 비교', RP['strategy_comparison']['title'] + '. 완료시간은 시간(h), 괄호는 지연 대수.')
    hs = [r for r in main if r.experiment_id == RP['strategy_comparison']['experiment'] and r.algorithm_version == RP['strategy_comparison']['version']]; scs = sorted({r.scenario_id for r in hs}); idx = {(r.scenario_id, r.strategy): r for r in hs}
    cell = lambda r: f"{fmt(r.get('makespan_sec') / 3600, 2) if r.get('makespan_sec') is not None else '–'} ({fmt(r.get('tardy_vehicle_count'), 0)})"
    out.append(table(['시나리오'] + ALL, [[s] + [cell(idx[s, k]) for k in ALL] for s in scs]))
    # 3
    H('3. 버전별 개선 추이', '모든 버전이 실행한 시나리오만 쓴다(' + ', '.join(RP['trend'].values()) + '의 공통 부분). 이 시나리오는 v0.3 이후 튜닝에 쓰였으므로 일반화 성능이 아니다.')
    ver = {}
    for r in main:
        if r.strategy == 'FIFO' or not isrep(r): continue
        if RP['trend'].get(r.algorithm_version) == r.experiment_id: ver.setdefault((r.algorithm_version, r.strategy), {})[r.scenario_id] = r
    vs = sorted({v for v, _ in ver}); body, A = [], {}
    for s in STRATS:
        has = [v for v in vs if (v, s) in ver]
        if not has: continue
        common = set.intersection(*(set(ver[v, s]) for v in has))
        for v in has: A[v, s] = agg([ver[v, s][c] for c in common])
        col = lambda k, f: [f(A[v, s][k]) if v in has else '–' for v in vs]
        body.append([s, UNIT[s], len(common)] + col('mean', fmt) + col('late', str) + [A[has[0], s]['flate']])
    out.append(table(['전략', '1차 KPI', '공통 시나리오'] + [f'{v} 평균' for v in vs] + [f'{v} 지연 대수' for v in vs] + ['FIFO 지연'], body))
    out.append(bars(vs, STRATS, lambda v, s: A[v, s]['late'] if (v, s) in A else None, '납기 지연 대수 합(대)', 0))
    # 4
    H('4. 규모별 계산시간', '같은 환경에서 5회 반복한 중앙값(ms). 병렬 탐색 중에 잰 옛 기록은 섞지 않았다. 규모마다 시나리오가 하나뿐이라 차종 구성의 영향이 함께 들어 있다.')
    rt = defaultdict(list)
    for r in R.values():
        if r.experiment_id in RP['runtime']: rt[int(r.vehicle_count), r.strategy].append(r.get('runtime_ms'))
    xs = sorted({x for x, _ in rt})
    if xs:
        out.append(table(['차량'] + ALL, [[x] + [fmt(st.median(rt[x, s])) for s in ALL] for x in xs])); out.append(lines(xs, ALL, lambda x, s: st.median(rt[x, s]), '계산시간 중앙값(ms)', '대'))
    # 5
    H('5. 최적해 대비 Optimality Gap', '증명된 최적해가 있으면 정확 격차, 없으면 유효한 하한을 이용한 격차의 상한을 쓴다. 하한은 v0.5의 조합 하한(병목 셀 2개에 차량을 나누는 모든 방법과 최소 셋업을 따진 완화)과 CP-SAT 하한 중 큰 값이다. 완료시간 기준이므로 SETUP·BALANCE·SLACK은 참고값이다. 첫 표는 개발·검증 시나리오, 둘째 표는 독립 검증 결과다.')
    opt = {}; lbs = {}
    for r in R.values():
        for (m, o), v in r.m.items():
            k = (r.input_hash, r.cond, o)
            if m == 'objective_lower_bound': lbs[k] = max(v, lbs.get(k, v))
            if r.optimality_proven == 'true' and m in ('objective_value', 'objective_upper_bound'): opt[k] = v
    body = []; C = {}
    for v in RP['gap']:
        for s in ALL:
            rs = [r for r in R.values() if r.engine == 'Java' and r.experiment_id == RP['gap'][v] and r.strategy == s and (s == 'FIFO' or r.algorithm_version == v) and isrep(r)]
            if s == 'FIFO' and v != list(RP['gap'])[-1]: continue
            c = [100 * (r.get('makespan_sec') / lbs[k] - 1) for r in rs if (k := (r.input_hash, r.cond, 'makespan_sec')) in lbs]
            e = [100 * (r.get('makespan_sec') / opt[k] - 1) for r in rs if (k := (r.input_hash, r.cond, 'makespan_sec')) in opt]
            if c: C[v, s] = st.mean(c); body.append(['–' if s == 'FIFO' else v, s, len(c), fmt(st.mean(c), 2), fmt(min(c), 2), fmt(max(c), 2), f'{sum(x < 3 for x in c)}/{len(c)}', f'{len(e)}개, 평균 {st.mean(e):.2f}' if e else '증명된 최적해 없음'])
    out.append(table(['버전', '전략', '시나리오', '격차 상한 평균 %', '최소', '최대', '3% 미만', '정확 격차 %'], body))
    if C: out.append(bars(list(RP['gap']), STRATS, lambda v, s: C.get((v, s)), '격차 상한 평균(%), 하한 대비'))
    fin = {(r.scenario_id, r.strategy, r.algorithm_version): r for r in R.values() if r.engine == 'Java' and r.experiment_id == RP['final']}; X = conf['experiments'][RP['final']]
    cols = sorted({(s, v) for _, s, v in fin}); body = []
    for sc in sorted({k[0] for k in fin}):
        g = lambda r: fmt(100 * (r.get('makespan_sec') / lbs[r.input_hash, r.cond, 'makespan_sec'] - 1), 2)
        body.append([sc] + [f"{g(fin[sc, s, v])} ({fmt(fin[sc, s, v].get('tardy_vehicle_count'), 0)})" for s, v in cols] + [X['verdict'][sc]])
    out.append(f"<p class=\"n\">{html.escape(X['title'])}({RP['final']}). 격차 상한 %, 괄호는 지연 대수. {html.escape(X['decision'])}.</p>")
    out.append(table(['시나리오'] + [s if s == 'FIFO' else f'{v} {s}' for s, v in cols] + ['v0.5 판정'], body))
    ex5 = {(r.scenario_id, r.strategy, r.algorithm_version): r for r in R.values() if r.engine == 'Java' and r.experiment_id == RP['exact']}; body = []
    for sc in sorted({k[0] for k in ex5}, key=lambda s: (int(conf['scenarios'][s]['vehicle_count']), s)):
        key = lambda o: opt.get((conf['scenarios'][sc]['input_hash'], 'std12', o))
        o, u = key('makespan_sec'), key('setup_time_sec')
        if o is None and u is None: continue
        m4, m5, s4 = (ex5.get((sc, s, v)) for s, v in (('MAKESPAN', 'v0.4'), ('MAKESPAN', 'v0.5'), ('SETUP', 'v0.4')))
        gap = lambda r: fmt(100 * (r.get('makespan_sec') / o - 1), 2) if r and o else '–'
        body.append([sc, conf['scenarios'][sc]['vehicle_count'], fmt(o, 0), gap(m4), gap(m5), fmt(u, 0), fmt(s4.get('setup_time_sec'), 0) if s4 else '–'])
    out.append('<p class="n">최적성이 증명된 소규모 시나리오(' + RP['exact'] + ', 정확 모델 CP-SAT). 최적 완료시간이 –이면 제한시간 안에 증명하지 못한 것이다. 원본 60대의 앞 N대만 남긴 문제다.</p>')
    out.append(table(['시나리오', '차량', '최적 완료 초', 'v0.4 MAKESPAN 격차 %', 'v0.5 MAKESPAN 격차 %', '최적 셋업 초', 'v0.4 SETUP 셋업 초'], body))
    # 6
    H('6. 규칙 조합별 기여', 'v0.4 규칙을 하나만 켜거나 끈 실행(' + RP['ablation'] + ', 주입 지연 없음). 시나리오가 v2_due50, f5_ev 2개뿐이라 경향 확인용이다.')
    ab = defaultdict(dict)
    for r in R.values():
        if r.experiment_id == RP['ablation'] and r.cond == 'std12' and r.scenario_id in ('v2_due50', 'f5_ev') and r.strategy in ('MAKESPAN', 'SETUP', 'BALANCE'): ab[r.strategy, r.label][r.scenario_id] = r
    out.append(table(['전략', '설정', '1차 KPI', '평균 이득', '지연 대수(FIFO)', '셋업 개선 %'], [[s, '전체 규칙' if l == 'default' else l, UNIT[s], fmt((a := agg(list(d.values())))['mean']), f"{a['late']} ({a['flate']})", fmt(a['su'])] for (s, l), d in sorted(ab.items(), key=lambda x: (STRATS.index(x[0][0]), x[0][1] != 'default', x[0][1]))]))
    # 7
    H('7. holdout 성공률과 평균·최악 성능', '규칙을 고정한 뒤 처음 실행한 집합만 모았다. 집합이 서로 달라 버전 간 직접 비교는 같은 실험 안에서만 한다. 성공은 1절의 FIFO 대비 기준이라 v0.5의 채택 판정(5절, 8개 중 5개 합격)과 다르다.')
    body = []
    for k in sorted((k for k in grp if k[1] == 'holdout'), key=lambda k: (k[0], STRATS.index(k[2]), k[3])):
        a = agg(grp[k]); body.append([k[0], k[2], k[3], a['ok'], UNIT[k[2]], fmt(a['mean']), fmt(a['worst']), f"{a['late']} ({a['flate']})"])
    out.append(table(['실험', '전략', '버전', '성공', '1차 KPI', '평균', '최악', '지연 대수(FIFO)'], body))
    # 8
    H('8. Java 예측과 Unreal 실행', 'FactoryRun 화면 실행(60대, 60배속, 전략마다 1회)과 같은 입력·같은 규칙 0.4의 Java 예측. 실행값은 문서에 보고된 값이며 원시 로그는 저장소에 없다(E009). 로그가 있는 v0.5 실행은 9절에 있다. 오차 = (실행 − 예측) ÷ 예측.')
    ex = {r.strategy: r for r in R.values() if r.experiment_id == 'E009'}; body = []; E = {}
    for s in ALL:
        if s in ex:
            r, p = ex[s], R[ex[s].reference_run_id]; E[s] = 100 * (r.get('makespan_sec') / p.get('makespan_sec') - 1)
            body.append([s, fmt(p.get('makespan_sec'), 0), fmt(r.get('makespan_sec'), 0), fmt(E[s], 1, True), fmt(p.get('setup_count'), 0), fmt(r.get('setup_count'), 0), fmt(improvement(p, R[ex['FIFO'].reference_run_id], 'makespan_sec')), fmt(improvement(r, ex['FIFO'], 'makespan_sec'))])
    out.append(table(['전략', '예측 완료 초', '실행 완료 초', '오차 %', '예측 셋업', '실행 셋업', '예측 FIFO 대비 단축 %', '실행 FIFO 대비 단축 %'], body))
    if E: out.append(bars(['완료시간 오차'], [s for s in ALL if s in E], lambda _, s: E[s], '실행이 예측보다 늦은 정도(%)'))
    out.append('<p class="n">주입 지연 실험(E006, E007, Unreal 코어)의 완료시간 오차 평균 %. 시험용 지연이며 실제 공장 화면의 지연이 아니다.</p>')
    dl = defaultdict(list)
    for r in R.values():
        if r.engine == 'Unreal 코어' and r.reference_run_id and (r.algorithm_version == 'v0.3' or r.label == 'default') and isrep(r): dl[r.algorithm_version, r.strategy, r.cond[6:]].append(100 * (r.get('makespan_sec') / R[r.reference_run_id].get('makespan_sec') - 1))
    pf = ['move', 'jam', 'work', 'combo']
    out.append(table(['버전', '전략'] + pf, [[v, s] + [fmt(st.mean(dl[v, s, p]), 1, True) if dl[v, s, p] else '–' for p in pf] for v in ('v0.3', 'v0.4') for s in ALL]))
    pm = defaultdict(list)
    for r in R.values():
        if (d := r.get('event_mismatch_count')) is not None: pm[r.experiment_id, r.algorithm_version].append(d)
    out.append('<p class="n">Java와 Unreal 코어의 사건 정합. 코어 소스를 엔진 없이 컴파일한 시험이며 FactoryRun 실행이 아니다.</p>')
    out.append(table(['실험', '규칙', '비교 실행', '사건 차이 합'], [[*k, len(v), fmt(sum(v), 0)] for k, v in sorted(pm.items())]))
    # 9
    CM = RP['common']; H('9. 공통 60대 주문서 기준값', '모든 모듈이 함께 쓰기로 한 60대 주문서(UNREAL/TestData/v2_due50, MES 주문서는 같은 내용에 납기만 7일 뒤)의 Java 예측(' + CM['java'] + ')과 Unreal 실행. Unreal –는 실행하지 않은 값이다. v0.5는 MAKESPAN만 v0.4와 다르다. 이 주문서는 규칙 개발에 쓰인 입력이라 일반화 성능의 근거가 아니다.')
    cj, cu = defaultdict(list), {}
    for r in R.values():
        if r.experiment_id == CM['java'] and r.engine == 'Java': cj[r.strategy, r.algorithm_version].append(r)
        if r.experiment_id in CM['unreal'] and r.engine == 'Unreal FactoryRun': cu[r.strategy, r.algorithm_version] = r
    body = []
    for (s, v), rs in sorted(cj.items(), key=lambda x: (ALL.index(x[0][0]), x[0][1])):
        r, u = rs[0], cu.get((s, v)); mk = r.get('makespan_sec'); um = u.get('makespan_sec') if u else None
        body.append([s, v, fmt(mk, 0), fmt(100 * (mk / lbs[r.input_hash, r.cond, 'makespan_sec'] - 1), 2), fmt(r.get('tardy_vehicle_count'), 0), fmt(r.get('total_tardiness_sec'), 0), fmt(r.get('setup_time_sec'), 0), fmt(r.get('constraint_violation_count'), 0), fmt(st.median(x.get('runtime_ms') for x in rs), 0), fmt(um, 0), fmt(100 * (um / mk - 1), 1, True) if um else '–'])
    out.append(table(['전략', '버전', '예측 완료 초', '격차 상한 %', '지연 대수', '총 지연 초', '셋업 초', '위반', '계산 중앙값 ms', 'Unreal 완료 초', '오차 %'], body))
    # 10
    H('10. v0.6 개발 데이터 현황', '개발·스트레스 데이터의 Java 예측이며 합격 판정이 아니다. 채택 기준은 독립 holdout 24개 모두 격차 2% 이하이고 1% 미만은 도전 목표다(results/v0.6/holdout_protocol.md). 10대는 증명된 최적값, 나머지는 하한 대비 격차다. 같은 절의 후보는 모두 실행한 시나리오만 비교한다. 납기 회귀는 v0.4보다 지연 대수나 총 지연이 늘어난 시나리오 수이며, 납기가 없는 시나리오는 0으로 본다.')
    dv = defaultdict(dict)
    for r in R.values():
        if r.experiment_id in RP['v06_dev'] and r.engine == 'Java' and r.strategy == 'MAKESPAN' and r.cond == 'std12': dv[r.dataset_split, r.config_id][r.scenario_id] = r
    body = []
    for sp in sorted({k[0] for k in dv}):
        cs = sorted(k[1] for k in dv if k[0] == sp); common = set.intersection(*(set(dv[sp, c]) for c in cs)); base = dv[sp, 'MAKESPAN@0.4/default/std12']
        for c in cs:
            rs = [dv[sp, c][s] for s in common]; q = [100 * (r.get('makespan_sec') / lbs[r.input_hash, r.cond, 'makespan_sec'] - 1) for r in rs]
            worse = sum(any((dv[sp, c][s].get(m) or 0) > (base[s].get(m) or 0) for m in ('tardy_vehicle_count', 'total_tardiness_sec')) for s in common)
            body.append([sp, c, len(q), fmt(st.mean(q), 2), fmt(st.median(q), 2), fmt(max(q), 2), f'{sum(x < 1 for x in q)}/{len(q)}', f'{sum(x <= 2 for x in q)}/{len(q)}', '기준' if c.startswith('MAKESPAN@0.4') else worse])
    out.append(table(['집합', '설정', '시나리오', '격차 평균 %', '중앙값', '최대', '1% 미만', '2% 이하', '납기 회귀'], body))
    body = []
    for r in sorted((r for r in R.values() if r.experiment_id == RP['v06_exact']), key=lambda r: r.scenario_id):
        b = R[r.reference_run_id]; lb = lbs[b.input_hash, b.cond, 'makespan_sec']; m = r.get('makespan_sec'); q = lambda v: fmt(100 * (v / lb - 1), 2)
        body.append([r.scenario_id, fmt(b.get('makespan_sec'), 0), fmt(m, 0), fmt(b.get('makespan_sec') - m, 0), q(b.get('makespan_sec')), q(m), f"{fmt(b.get('tardy_vehicle_count'), 0)} / {fmt(r.get('tardy_vehicle_count'), 0)}", fmt(r.get('runtime_ms') / 1000, 0), r.solver_status])
    out.append(f"<p class=\"n\">납기를 v0.5보다 악화시키지 않는 정확 모델이 찾은 해({RP['v06_exact']}). 운영 계산시간 밖에서 개선 가능성을 본 값이며 운영 성과가 아니다. 최적을 증명하지 못했다. 격차는 두 값 모두 원래 완료시간 문제의 하한 대비다.</p>")
    out.append(table(['시나리오', 'v0.5 완료 초', '정확 모델 완료 초', '단축 초', 'v0.5 격차 %', '정확 모델 격차 %', '지연 대수(v0.5 / 모델)', '풀이 초', 'Solver 상태'], body))
    ne = len({r['experiment_id'] for r in rows}); ev = defaultdict(set)
    for r in rows: ev[r['evidence_type']].add(r['run_id'])
    head = f'<h1>CELLO 실험 비교 보고서</h1><p class="n">experiment_master.csv에서 자동 생성. 실험 {ne}개, 실행 {len({r["run_id"] for r in rows}):,}회, {len(rows):,}행. 근거: ' + ', '.join(f'{k} {len(v):,}회' for k, v in ev.items()) + '. Java 결과는 예측이며 실제 공장 실행 성과가 아니다.</p>'
    return f'<!DOCTYPE html><html lang="ko"><meta charset="utf-8"><meta name="viewport" content="width=device-width"><title>CELLO 실험 비교 보고서</title><style>{CSS}</style>{head}{"".join(out)}</html>'


if __name__ == '__main__':
    p = argparse.ArgumentParser(); p.add_argument('--results', default=RES); p.add_argument('--check', action='store_true'); p.add_argument('--against'); p.add_argument('--out', default='report.html'); a = p.parse_args()
    schema, conf, rows = load(a.results); errs = check(schema, conf, rows, a.against, a.results)
    for e in errs[:50]: print('오류:', e, file=sys.stderr)
    if errs: sys.exit(f'검사 실패 {len(errs)}건')
    print(f'검사 통과: {len(rows):,}행')
    if not a.check:
        open(a.out, 'w', encoding='utf-8').write(report(schema, conf, rows)); print('작성:', a.out)
