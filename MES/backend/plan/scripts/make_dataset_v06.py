"""v0.6 일반화 검증용 주문 데이터 생성기. 모든 데이터는 합성이다(실제 공장 주문이 아니다).

기존 생성기(UNREAL/TestData/v2_tools.py)와 다른 점
- 차종 대수를 비중대로 고정하지 않고 주문마다 차종을 뽑는다. 시드가 다르면 차종 구성(병목 문제)도 달라진다.
- 납기를 고정값에서 고르지 않고, 병목(MRG) 누적 부하에 목표 압력을 적용해 정한다.
- 시각은 "가동 시각"이다. 시뮬레이터에 야간 정지가 없으므로 하루를 16시간으로 이어 붙인다(1일차 0~16h, 2일차 16~32h).
공장은 모두 같다: 셀 12개, AGV 12대, 버퍼 3칸, 0.4 m/s, map_hong_factoryrun. 작업·셋업 시간은 mixmap/layout.json과 같다.

  python -I scripts/make_dataset_v06.py make                       # development, validation, stress를 만든다
  python -I scripts/make_dataset_v06.py check                      # 저장된 파일이 생성기 결과와 같은지 본다
  python -I scripts/make_dataset_v06.py holdout <커밋 SHA> <폴더>  # 알고리즘 고정 커밋으로 시드를 정해 holdout을 만든다

holdout은 평가 기준과 구성이 확정되고 알고리즘 고정 커밋이 정해진 뒤에만 만든다. 그 전에는 시드도 내용도 존재하지 않는다."""
import collections
import datetime
import hashlib
import json
import os
import random
import re
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PLAN = os.path.dirname(HERE)
LAYOUT = os.path.join(PLAN, '..', '..', '..', 'UNREAL', 'TestData', 'mixmap', 'layout.json')
OUT = os.path.join(PLAN, 'testdata_v06')
START = datetime.datetime.fromisoformat('2026-12-22T06:00:00+09:00')
MODELS = 'ABCDEFGH'
CELL_TYPES = ('TRIM', 'MRG', 'FLEX', 'FINAL', 'INSP')

# 차종 구성: 차종별 비중. skew는 시나리오마다 비중 자체를 새로 뽑는다(디리클레 0.4).
MIX = {
    'base': [22, 16, 14, 12, 8, 8, 12, 8],      # 공장 문서의 8종 비중
    'uniform': [1] * 8,
    'hev': [30, 6, 6, 20, 14, 3, 17, 4],        # HEV 약 80%
    'ev': [8, 25, 22, 5, 3, 15, 5, 17],         # EV 약 80%
    'skew': None,
    'final': [15, 0, 0, 40, 40, 0, 5, 0],       # FINAL 작업이 MRG보다 긴 차종 위주
    'one': [1, 0, 0, 0, 0, 0, 0, 0],
}
# 옵션: 주문마다 선택될 확률
OPT = {
    'none': {'ADAS': 0, 'SUNROOF': 0, 'SEAT': 0},
    'base': {'ADAS': .4, 'SUNROOF': .3, 'SEAT': .3},   # 공장 문서의 기본 선택률
    'high': {'ADAS': .8, 'SUNROOF': .7, 'SEAT': .7},
    'seat': {'ADAS': .4, 'SUNROOF': .3, 'SEAT': 1},
    'all': {'ADAS': 1, 'SUNROOF': 1, 'SEAT': 1},
}
# 주문 1건의 대수 범위(균등)
BATCH = {'single': (1, 1), 'small': (2, 4), 'large': (8, 12), 'wide': (1, 12)}
# 납기: 병목 부하 압력. 1을 넘으면 모두 제때 끝내는 것이 불가능하다.
DUE = {'loose': .75, 'tight': .92, 'over': 1.10, 'mixed': None, 'none': None}
LEAD_SEC = 7200      # 병목 앞뒤 공정에 필요한 시간의 어림값(차 1대가 혼자 지나가는 데 약 2시간)
DUE_GRID = 7200      # 납기는 2시간 단위

BASE = dict(n=60, mix='base', opt='base', batch='small', due='loose')


def _c(seed, **kw):
    return dict(BASE, seed=seed, **kw)


# 통제 실험: d01을 기준으로 한 번에 한 조건만 바꾼다. 난수 흐름을 조건별로 나눠, 바꾸지 않은 조건은 d01과 같게 둔다.
DEVELOPMENT = {
    'd01_base': _c(9001),
    'd02_mix_uniform': _c(9001, mix='uniform'),
    'd03_mix_skew': _c(9001, mix='skew'),
    'd04_mix_hev': _c(9001, mix='hev'),
    'd05_mix_ev': _c(9001, mix='ev'),
    'd06_opt_none': _c(9001, opt='none'),
    'd07_opt_high': _c(9001, opt='high'),
    'd08_batch_single': _c(9001, batch='single', countsOf='small'),   # 차종별 대수는 d01과 같게 두고 묶음만 바꾼다
    'd09_batch_large': _c(9001, batch='large', countsOf='small'),
    'd10_due_tight': _c(9001, due='tight'),
    'd11_due_mixed': _c(9001, due='mixed'),
    'd12_due_over': _c(9001, due='over'),
    'd13_size_10': _c(9001, n=10),
    'd14_size_30': _c(9001, n=30),
    'd15_size_120': _c(9001, n=120),
    'd16_size_300': _c(9001, n=300),
    'd17_seed_b': _c(9002),
    'd18_seed_c': _c(9003),
}
STRESS = {
    's01_final_bottleneck': _c(9301, mix='final', opt='seat', batch='wide'),
    's02_final_single': _c(9302, mix='final', opt='seat', batch='single', due='tight'),
    's03_options_all': _c(9303, opt='all', due='tight'),
    's04_one_model': _c(9304, mix='one', batch='large'),
    's05_no_due': _c(9305, mix='uniform', batch='single', due='none'),
    's06_overload_single': _c(9306, mix='uniform', batch='single', due='over'),
    's07_overload_120': _c(9307, n=120, mix='skew', batch='wide', due='over'),
    's08_large_300': _c(9308, n=300, mix='uniform', batch='single', due='tight'),
}


def compound(prefix, sizes, per_size, key):
    """복합 실험: 규모마다 조건 수준을 고르게 섞어 뽑는다(라틴 방식). 수준이 한쪽에 몰리지 않는다."""
    out, i = {}, 0
    levels = {'mix': ['base', 'uniform', 'skew', 'hev', 'ev', 'skew'], 'opt': ['none', 'base', 'high'],
              'batch': ['single', 'small', 'large', 'wide'], 'due': ['loose', 'tight', 'mixed', 'over']}
    r = rng(key, 'design')
    deck = {k: [] for k in levels}
    for n in sizes:
        for _ in range(per_size):
            i += 1
            s = {'n': n}
            for k in levels:
                if not deck[k]:
                    deck[k] = levels[k][:]
                    r.shuffle(deck[k])
                s[k] = deck[k].pop()
            s['seed'] = f'{key}/{i}'
            out[f'{prefix}{i:02d}_n{n}_{s["mix"]}_{s["batch"]}_{s["due"]}'] = s
    return out


def rng(seed, stream):
    return random.Random(int(hashlib.sha256(f'cello-v06/{seed}/{stream}'.encode()).hexdigest()[:16], 16))


def sets():
    return {'development': {**DEVELOPMENT, **compound('d5', (10, 30, 60, 120), 2, 'dev-compound')},
            'validation': compound('v', (10, 30, 60, 120), 4, 'validation'), 'stress': STRESS}


HOLDOUT_SIZES, HOLDOUT_PER_SIZE, HOLDOUT_LARGE = (10, 30, 60, 120), 6, 2


def holdout_specs(sha):
    a = compound('t', HOLDOUT_SIZES, HOLDOUT_PER_SIZE, f'holdout/{sha}')
    a.update(compound('tx', (300,), HOLDOUT_LARGE, f'holdout-large/{sha}'))
    return a


def pick(weights, u):
    x, acc = u * sum(weights), 0
    for i, w in enumerate(weights):
        acc += w
        if x < acc:
            return i
    return max(i for i, w in enumerate(weights) if w)


def build(spec, layout):
    """조건 → 차량 목록. 난수는 차종·묶음·옵션·납기로 나눠 쓴다."""
    seed = spec['seed']
    rm, rb, ro, rd = (rng(seed, x) for x in ('mix', 'batch', 'option', 'due'))
    share = MIX[spec['mix']]
    if share is None:
        rs = rng(seed, 'share')
        share = [rs.gammavariate(.4, 1) for _ in MODELS]
    lo, hi = (min(x, spec['n'] * 2 // 5) for x in BATCH[spec['batch']])   # 10대에서 주문 하나가 전체를 차지하지 않게 한다
    lines = []   # (차종, 대수)
    if 'countsOf' in spec:
        same = dict(spec, batch=spec['countsOf'], due='none')
        del same['countsOf']
        cnt = collections.Counter(v['model'] for v in build(same, layout))
        for m in sorted(cnt):
            while cnt[m]:
                q = min(cnt[m], rb.randint(lo, hi))
                lines.append((m, q))
                cnt[m] -= q
        rb.shuffle(lines)
    else:
        left = spec['n']
        while left:
            q = min(left, rb.randint(lo, hi))
            lines.append((MODELS[pick(share, rm.random())], q))
            left -= q
    orders = []
    for m, q in lines:
        opts = [o for o in ('ADAS', 'SUNROOF', 'SEAT') if ro.random() < OPT[spec['opt']][o]]
        orders.append({'orderId': f'O-{len(orders) + 1:04d}', 'model': m, 'qty': q, 'options': opts})
    if spec['due'] != 'none':
        work = lambda o: layout['models'][o['model']]['workMin']['MRG'] * 60 * o['qty'] / 2   # 병목 셀 2개
        rank = sorted(orders, key=lambda _: rd.random())
        urgent = len(rank) if spec['due'] != 'mixed' else max(1, round(len(rank) * .3))
        acc = 0
        for i, o in enumerate(rank):
            acc += work(o)
            rho = DUE[spec['due']] or (DUE['tight'] if i < urgent else DUE['loose'])
            o['dueSec'] = int(-(-(LEAD_SEC + acc / rho) // DUE_GRID) * DUE_GRID) if spec['due'] != 'over' else \
                int(max(2 * DUE_GRID, (LEAD_SEC + acc / rho) // DUE_GRID * DUE_GRID))
    vs = []
    for o in orders:
        for _ in range(o['qty']):
            v = {'vehicleId': f'V-{len(vs) + 1:04d}', 'orderId': o['orderId'], 'model': o['model'], 'options': o['options'],
                 'releaseSeq': len(vs) + 1, 'releaseAt': 0}
            if 'dueSec' in o:
                v['dueAt'] = (START + datetime.timedelta(seconds=o['dueSec'])).isoformat()
            vs.append(v)
    return vs


def write(d, name, spec, layout):
    os.makedirs(d, exist_ok=True)
    shutil.copy(LAYOUT, os.path.join(d, 'layout.json'))
    w = {'runId': 'R-' + name.upper(), 'scheduleId': 'S-' + name.upper(), 'startAt': START.isoformat(), 'seed': 1, 'stepSec': 1,
         'vehicles': build(spec, layout), 'cellRules': ['noSetup', 'shortestWait', 'nearest'], 'agvCount': 12,
         'bufferSize': {k: 3 for k in CELL_TYPES}, 'variation': {'workTimePct': 0}}
    for f, x in (('workorder.json', w), ('spec.json', dict(spec, split=os.path.basename(os.path.dirname(d))))):
        with open(os.path.join(d, f), 'w', encoding='utf-8', newline='\n') as fp:
            fp.write(json.dumps(x, ensure_ascii=False, indent='\t') + '\n')


def main():
    layout = json.load(open(LAYOUT, encoding='utf-8'))
    cmd = sys.argv[1] if len(sys.argv) > 1 else ''
    if cmd == 'make':
        for split, specs in sets().items():
            for name, spec in specs.items():
                write(os.path.join(OUT, split, name), name, spec, layout)
            print(split, len(specs))
    elif cmd == 'check':
        bad = n = 0
        for split, specs in sets().items():
            for name, spec in specs.items():
                n += 1
                w = json.load(open(os.path.join(OUT, split, name, 'workorder.json'), encoding='utf-8'))
                bad += w['vehicles'] != build(spec, layout)
        print(f'{n}개 가운데 다른 것 {bad}개')
        sys.exit(bool(bad))
    elif cmd == 'holdout' and len(sys.argv) == 4 and re.fullmatch('[0-9a-f]{40}', sys.argv[2]):
        for name, spec in holdout_specs(sys.argv[2]).items():
            write(os.path.join(sys.argv[3], 'holdout', name), name, spec, layout)
    else:
        sys.exit(__doc__)


if __name__ == '__main__':
    main()
