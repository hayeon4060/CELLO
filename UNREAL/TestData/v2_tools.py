"""공장 문서(Confluence "공장 · 셀 구성") 기준 발주서·작업지시 생성과 비교 실행.

기준값(모두 문서에서 가져옴)
- 하루 960분(16시간), 하루 약 60대. 차 1대를 960초마다 투입한다.
- 8종 주문 비중 A22 B16 C14 D12 E8 F8 G12 H8(%), 검증 3종은 A50 B30 C20(%).
- 옵션 선택률 ADAS 40%, 선루프 30%, 시트 30% (주문 단위로 선택).
- AGV 상한 16대, 셀 앞 버퍼 1칸, 작업시간 변동 0.
- 파워트레인: HEV = A D E G, EV = B C F H.

사용
  python -I v2_tools.py make     # v2_* 시나리오 폴더를 만든다(orders.json, workorder.json, layout.json)
  python -I v2_tools.py sweep    # Java 계산기로 순서 x 규칙 비교표를 출력한다
"""
import collections
import datetime
import json
import os
import random
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PLAN_OUT = os.path.join(HERE, '..', '..', 'MES', 'backend', 'plan', 'out')
HEV = 'ADEG'
MODELS = 'ABCDEFGH'
SHARE8 = [22, 16, 14, 12, 8, 8, 12, 8]
SHARE3 = [50, 30, 20, 0, 0, 0, 0, 0]
OPTIONS = [('ADAS', 0.40), ('SUNROOF', 0.30), ('SEAT', 0.30)]
DAY_SEC = 57600
INTERVAL = 960
TOTAL = 60

# 시나리오 이름: (설명, 차종 비중, 주문당 차 대수, 시드)
SCENARIOS = {
    'v2_verify3': ('검증 3종: A·B·C 50/30/20, 같은 차종 3대씩 묶음', SHARE3, 3, 101),
    'v2_base8': ('8종 기본: 같은 차종 3대씩 묶인 주문이 무작위 순서로 (문서의 1차 목표)', SHARE8, 3, 102),
    'v2_mixed8': ('8종 완전 섞임: 주문이 1대씩 들어옴 (문서의 시연용)', SHARE8, 1, 103),
    'v2_group5': ('8종, 5대씩 묶인 주문', SHARE8, 5, 104),
    'v2_group10': ('8종, 10대씩 묶인 주문', SHARE8, 10, 105),
    'v2_hev8': ('8종, HEV 편중(약 70%), 3대씩 묶음', [30, 6, 6, 20, 14, 3, 17, 4], 3, 106),
    'v2_ev8': ('8종, EV 편중(약 70%), 3대씩 묶음', [8, 25, 22, 5, 3, 15, 5, 17], 3, 107),
}


def counts(share, total):
    raw = [total * s / sum(share) for s in share]
    base = [int(x) for x in raw]
    rest = sorted(range(len(raw)), key=lambda i: raw[i] - base[i], reverse=True)
    for i in rest[:total - sum(base)]:
        base[i] += 1
    return base


def make_orders(share, group, seed, total=TOTAL):
    rnd = random.Random(seed)
    seq = []
    for model, count in zip(MODELS, counts(share, total)):
        while count > 0:
            q = min(group, count)
            seq.append((model, q))
            count -= q
    rnd.shuffle(seq)
    orders = []
    for i, (model, q) in enumerate(seq):
        opts = [name for name, p in OPTIONS if rnd.random() < p]
        orders.append({'orderId': f'O-{i + 1:04d}', 'model': model, 'qty': q, 'options': opts})
    return orders


def vehicles_from(orders):
    out = []
    for o in orders:
        qty = o.get('qty', o.get('quantity'))
        if type(qty) is not int or qty < 1 or o.get('quantity', qty) != qty:
            raise ValueError(f"Invalid order quantity: {o['orderId']}")
        for _ in range(qty):
            out.append({'orderId': o['orderId'], 'model': o['model'], 'options': o['options'], 'dueSec': o.get('dueSec'),
                        **{k: o[k] for k in ('dueAt', 'stdSec') if k in o}})
    return out


def arrange(vehicles, kind):
    if kind == 'FIFO':
        return list(vehicles)
    if kind == '파워트레인 묶음':
        return sorted(vehicles, key=lambda v: v['model'] not in HEV)
    if kind == '차종 묶음':
        return sorted(vehicles, key=lambda v: (v['model'] not in HEV, v['model']))
    if kind == '납기 순':
        return sorted(vehicles, key=lambda v: v['dueSec'])
    if kind == '납기+차종 묶음':
        return sorted(vehicles, key=lambda v: (v['dueSec'], v['model'] not in HEV, v['model']))
    raise ValueError(kind)


START = datetime.datetime.fromisoformat('2026-12-15T06:00:00+09:00')
# MES가 작업지시에 주는 납기(날짜+시각). D1 = 12/15, D2 = 12/16. 근무 06:00~22:00.
DUE_D1 = [12 * 3600, 16 * 3600]                      # D1 18:00, 22:00
DUE_D2 = [(24 + h) * 3600 for h in (4, 8, 12, 16)]   # D2 10:00, 14:00, 18:00, 22:00


def due_iso(sec):
    return (START + datetime.timedelta(seconds=sec)).isoformat()


def add_due(orders, d1_ratio, seed):
    """주문마다 납기를 붙인다. d1_ratio는 D1 납기 주문 비율(MES의 하루치 주문은 시기에 따라 다르다)."""
    rnd = random.Random(seed + 1000)
    for o in orders:
        o['dueSec'] = rnd.choice(DUE_D1) if rnd.random() < d1_ratio else rnd.choice(DUE_D2)
        o['dueAt'] = due_iso(o['dueSec'])
    return orders


def workorder(name, vehicles, rules, agv=16, buffer=1):
    base = json.load(open(os.path.join(HERE, 'mixmap', 'workorder.json'), encoding='utf-8'))
    vs = []
    for i, v in enumerate(vehicles):
        item = {'vehicleId': f'V-{i + 1:04d}', 'orderId': v['orderId'], 'model': v['model'],
                'options': v['options'], 'releaseSeq': i + 1, 'releaseAt': INTERVAL * i}
        if v.get('dueSec') is not None:
            item['dueAt'] = due_iso(v['dueSec'])
        for key in ('dueAt', 'stdSec'):
            if key in v:
                item[key] = v[key]
        vs.append(item)
    return {'runId': 'R-' + name.upper(), 'scheduleId': 'S-' + name.upper(), 'startAt': '2026-12-15T06:00:00+09:00',
            'seed': base['seed'], 'stepSec': base['stepSec'], 'vehicles': vs, 'cellRules': rules,
            'agvCount': agv, 'bufferSize': {k: buffer for k in ('TRIM', 'MRG', 'FLEX', 'FINAL', 'INSP')},
            'variation': {'workTimePct': 0}}


def dump(path, obj):
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        f.write(json.dumps(obj, ensure_ascii=False, indent='\t') + '\n')


def make():
    layout = os.path.join(HERE, 'mixmap', 'layout.json')
    for name, (desc, share, group, seed) in SCENARIOS.items():
        d = os.path.join(HERE, name)
        os.makedirs(d, exist_ok=True)
        shutil.copy(layout, d)
        orders = make_orders(share, group, seed)
        dump(os.path.join(d, 'orders.json'), {
            'description': desc, 'startAt': '2026-12-15T06:00:00+09:00', 'releaseIntervalSec': INTERVAL,
            'agvCount': 16, 'orders': orders})
        dump(os.path.join(d, 'workorder.json'),
             workorder(name, vehicles_from(orders), ['noSetup', 'shortestWait', 'nearest']))
    # 같은 발주서(v2_base8)를 차종 묶음 + 대기 짧은 셀 우선으로 투입하는 비교용 시나리오
    for suffix, kind, rules in (('power', '파워트레인 묶음', ['shortestWait', 'nearest']),
                                ('model', '차종 묶음', ['shortestWait', 'nearest'])):
        name = f'v2_base8_{suffix}'
        d = os.path.join(HERE, name)
        os.makedirs(d, exist_ok=True)
        shutil.copy(layout, d)
        orders = make_orders(SHARE8, 3, 102)
        dump(os.path.join(d, 'workorder.json'), workorder(name, arrange(vehicles_from(orders), kind), rules))
    # 파워트레인 전담 규칙을 켠 비교용 시나리오 (FIFO 투입)
    for src, (desc, share, group, seed) in (('v2_base8', SCENARIOS['v2_base8']), ('v2_hev8', SCENARIOS['v2_hev8'])):
        name = f'{src}_dedicated'
        d = os.path.join(HERE, name)
        os.makedirs(d, exist_ok=True)
        shutil.copy(layout, d)
        orders = make_orders(share, group, seed)
        dump(os.path.join(d, 'workorder.json'),
             workorder(name, vehicles_from(orders), ['dedicated', 'shortestWait', 'nearest']))
    # 납기가 있는 시나리오: D1 납기 비율 30/50/70%
    for pct in (30, 50, 70):
        name = f'v2_due{pct}'
        d = os.path.join(HERE, name)
        os.makedirs(d, exist_ok=True)
        shutil.copy(layout, d)
        orders = add_due(make_orders(SHARE8, 3, 102), pct / 100, 102)
        dump(os.path.join(d, 'orders.json'), {
            'description': f'8종, 3대씩 묶음, D1 납기 {pct}% (납기는 임시 가정)', 'startAt': '2026-12-15T06:00:00+09:00',
            'releaseIntervalSec': INTERVAL, 'agvCount': 16, 'orders': orders})
        dump(os.path.join(d, 'workorder.json'), workorder(name, vehicles_from(orders), ['shortestWait', 'nearest']))
        if pct == 50:
            for suffix, kind in (('edf', '납기 순'), ('model', '차종 묶음'), ('hybrid', '납기+차종 묶음')):
                nm = f'{name}_{suffix}'
                dd = os.path.join(HERE, nm)
                os.makedirs(dd, exist_ok=True)
                shutil.copy(layout, dd)
                dump(os.path.join(dd, 'workorder.json'),
                     workorder(nm, arrange(vehicles_from(orders), kind), ['shortestWait', 'nearest']))
    # MES가 stdSec(셀 유형별 작업시간, 옵션 반영)를 주는 경우. v2_due50과 같은 결과가 나와야 한다.
    lay = json.load(open(layout, encoding='utf-8'))
    name = 'v2_due50_std'
    d = os.path.join(HERE, name)
    os.makedirs(d, exist_ok=True)
    shutil.copy(layout, d)
    wo = json.load(open(os.path.join(HERE, 'v2_due50', 'workorder.json'), encoding='utf-8'))
    wo['runId'], wo['scheduleId'] = 'R-' + name.upper(), 'S-' + name.upper()
    for v in wo['vehicles']:
        std = {}
        for t, m in lay['models'][v['model']]['workMin'].items():
            std[t] = (m + sum(lay['optionAddMin'].get(o, {}).get(t, 0) for o in v['options'])) * 60
        v['stdSec'] = std
    dump(os.path.join(d, 'workorder.json'), wo)
    print('만든 시나리오:', ', '.join(list(SCENARIOS) + ['v2_base8_power', 'v2_base8_model', 'v2_base8_dedicated', 'v2_hev8_dedicated']))


RULES = {
    '가까운 셀만': ['nearest'],
    '대기 짧은 셀': ['shortestWait', 'nearest'],
    '셋업 없는 셀 우선': ['noSetup', 'shortestWait', 'nearest'],
    '파워트레인 전담': ['dedicated', 'shortestWait', 'nearest'],
}
ORDERS = ['FIFO', '파워트레인 묶음', '차종 묶음']
DUE_ORDERS = ['FIFO', '납기 순', '차종 묶음', '납기+차종 묶음']


def run_java(work_dir, wo, layout_src):
    os.makedirs(work_dir, exist_ok=True)
    shutil.copy(layout_src, work_dir)
    dump(os.path.join(work_dir, 'workorder.json'), wo)
    r = subprocess.run(['java', '-Dfile.encoding=UTF-8', '-cp', PLAN_OUT, 'cello.plan.Main', work_dir,
                        os.path.join(work_dir, 'out.json')], capture_output=True)
    if r.returncode != 0:
        raise RuntimeError(r.stderr.decode('utf-8', 'replace'))
    return json.load(open(os.path.join(work_dir, 'out.json'), encoding='utf-8'))['events']


def metrics(events):
    done = {e['vehicleId']: e['t'] for e in events if e['kind'] == 'vehicle.completed'}
    rel = {e['vehicleId']: e['t'] for e in events if e['kind'] == 'vehicle.released'}
    end = max(done.values())
    setups = [e for e in events if e['kind'] == 'vehicle.setup']
    busy = collections.defaultdict(float)
    start = {}
    for e in events:
        if e['kind'] == 'vehicle.cellIn':
            start[(e['vehicleId'], e['cellId'])] = e['t']
        elif e['kind'] == 'vehicle.cellOut':
            busy[e['cellId']] += e['t'] - start[(e['vehicleId'], e['cellId'])]
        elif e['kind'] == 'vehicle.setup':
            busy[e['cellId']] += e['durationSec']
    mrg = sum(b for c, b in busy.items() if c.startswith('MRG'))
    mrg_setup = sum(e['durationSec'] for e in setups if e['cellId'].startswith('MRG'))
    return {
        'end_h': end / 3600,
        'within_day': sum(t <= DAY_SEC for t in done.values()),
        'lead_min': sum(done[v] - rel[v] for v in done) / len(done) / 60,
        'setup_min': sum(e['durationSec'] for e in setups) / 60,
        'mrg_setup_min': mrg_setup / 60,
        'mrg_load': mrg / (2 * DAY_SEC),
        'mrg_cells': '/'.join(f'{b / end * 100:.0f}%' for c, b in sorted(busy.items()) if c.startswith('MRG')),
        'wait': sum(e['kind'] == 'vehicle.releaseWait' for e in events),
        'block': sum(e['kind'] == 'vehicle.blockStart' for e in events),
    }


def due_metrics(events, vehicles):
    done = {e['vehicleId']: e['t'] for e in events if e['kind'] == 'vehicle.completed'}
    late, slack = 0, None
    for i, v in enumerate(vehicles):
        margin = v['dueSec'] - done[f'V-{i + 1:04d}']
        late += margin < 0
        slack = margin if slack is None else min(slack, margin)
    return late, slack / 60


def sweep():
    tmp = os.path.join(os.environ.get('TEMP', '.'), 'cello_v2_sweep')
    shutil.rmtree(tmp, ignore_errors=True)
    shutil.copytree(os.path.join(HERE, 'map_grid5'), os.path.join(tmp, 'map_grid5'))
    layout = os.path.join(HERE, 'mixmap', 'layout.json')
    n = [0]

    def go(vehicles, rules, agv=16, buffer=1):
        n[0] += 1
        return metrics(run_java(os.path.join(tmp, f'r{n[0]}'), workorder('sweep', vehicles, rules, agv, buffer), layout))

    fixed = {name: vehicles_from(make_orders(sh, g, sd)) for name, (_, sh, g, sd) in SCENARIOS.items()}
    print('## A. 투입 순서 x 셀 선택 규칙  (마지막 완료 시간 h / 하루 안에 끝난 대수 / 샤시 부하 %)')
    for name in ('v2_verify3', 'v2_base8', 'v2_mixed8', 'v2_hev8', 'v2_ev8'):
        print(f'\n### {name}')
        print('| 투입 순서 | ' + ' | '.join(RULES) + ' |')
        print('|---|' + '---|' * len(RULES))
        for o in ORDERS:
            cells = []
            for rules in RULES.values():
                m = go(arrange(fixed[name], o), rules)
                cells.append(f"{m['end_h']:.1f} / {m['within_day']} / {m['mrg_load'] * 100:.0f}")
            print(f'| {o} | ' + ' | '.join(cells) + ' |')
    print('\n## F. 파워트레인 전담 있음/없음 (FIFO, 마지막 완료 h / 샤시 부하 % / 샤시 셋업 분 / 두 샤시 셀 가동률)')
    print('| 발주서 | HEV/EV | 전담 없음 (대기 짧은 셀) | 전담 있음 |')
    print('|---|---|---|---|')
    for name in ('v2_base8', 'v2_mixed8', 'v2_hev8', 'v2_ev8'):
        vs = fixed[name]
        hev = sum(v['model'] in HEV for v in vs)
        cells = []
        for rk in ('대기 짧은 셀', '파워트레인 전담'):
            m = go(arrange(vs, 'FIFO'), RULES[rk])
            cells.append(f"{m['end_h']:.1f} / {m['mrg_load'] * 100:.0f} / {m['mrg_setup_min']:.0f} / {m['mrg_cells']}")
        print(f'| {name} | {hev}/{len(vs) - hev} | ' + ' | '.join(cells) + ' |')
    print('\n## G. 납기 (대기 짧은 셀 우선, 8종 3대씩 묶음)  지연 대수 / 최소 여유 분 / 샤시 셋업 분 / 마지막 완료 h')
    print('| D1 납기 비율 | ' + ' | '.join(DUE_ORDERS) + ' |')
    print('|---|' + '---|' * len(DUE_ORDERS))
    for pct in (30, 50, 70):
        vs = vehicles_from(add_due(make_orders(SHARE8, 3, 102), pct / 100, 102))
        cells = []
        for o in DUE_ORDERS:
            arr = arrange(vs, o)
            n[0] += 1
            events = run_java(os.path.join(tmp, f'r{n[0]}'), workorder('sweep', arr, RULES['대기 짧은 셀']), layout)
            m = metrics(events)
            late, slack = due_metrics(events, arr)
            cells.append(f"{late} / {slack:.0f} / {m['mrg_setup_min']:.0f} / {m['end_h']:.1f}")
        print(f'| {pct}% | ' + ' | '.join(cells) + ' |')
    print('\n## B. 투입 순서 상세 (v2_base8, 대기 짧은 셀 우선)')
    print('| 투입 순서 | 마지막 완료 h | 하루 안 완료 | 셋업 합계 분 | 샤시 셋업 분 | 샤시 부하 % | 차 1대 평균 분 | 투입 대기 | 블로킹 |')
    print('|---|---|---|---|---|---|---|---|---|')
    for o in ORDERS:
        m = go(arrange(fixed['v2_base8'], o), RULES['대기 짧은 셀'])
        print(f"| {o} | {m['end_h']:.1f} | {m['within_day']} | {m['setup_min']:.0f} | {m['mrg_setup_min']:.0f} | "
              f"{m['mrg_load'] * 100:.0f} | {m['lead_min']:.0f} | {m['wait']} | {m['block']} |")
    print('\n## C. 주문 묶음 크기 (FIFO, 셋업 없는 셀 우선)  샤시 부하 % / 샤시 셋업 분 / 마지막 완료 h')
    print('| 묶음 | 샤시 부하 | 샤시 셋업 | 마지막 완료 |')
    print('|---|---|---|---|')
    for label, name in (('1대씩', 'v2_mixed8'), ('3대씩', 'v2_base8'), ('5대씩', 'v2_group5'), ('10대씩', 'v2_group10')):
        m = go(arrange(fixed[name], 'FIFO'), RULES['셋업 없는 셀 우선'])
        print(f"| {label} | {m['mrg_load'] * 100:.0f}% | {m['mrg_setup_min']:.0f}분 | {m['end_h']:.1f} |")
    print('\n## D. AGV 대수 (v2_base8, 차종 묶음 + 대기 짧은 셀 우선)')
    print('| AGV | 마지막 완료 h | 하루 안 완료 | 차 1대 평균 분 | 투입 대기 | 블로킹 |')
    print('|---|---|---|---|---|---|')
    for agv in (6, 8, 10, 12, 14, 16):
        m = go(arrange(fixed['v2_base8'], '차종 묶음'), RULES['대기 짧은 셀'], agv=agv)
        print(f"| {agv} | {m['end_h']:.1f} | {m['within_day']} | {m['lead_min']:.0f} | {m['wait']} | {m['block']} |")
    print('\n## E. 셀 앞 버퍼 칸 수 (v2_base8, 차종 묶음 + 대기 짧은 셀 우선, AGV 16)')
    print('| 버퍼 | 마지막 완료 h | 하루 안 완료 | 블로킹 |')
    print('|---|---|---|---|')
    for b in (0, 1, 2, 3):
        m = go(arrange(fixed['v2_base8'], '차종 묶음'), RULES['대기 짧은 셀'], buffer=b)
        print(f"| {b} | {m['end_h']:.1f} | {m['within_day']} | {m['block']} |")


if __name__ == '__main__':
    {'make': make, 'sweep': sweep}[sys.argv[1]]()
