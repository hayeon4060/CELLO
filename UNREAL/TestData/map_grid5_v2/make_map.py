"""5열 공장 맵(144 x 71 m, L_Dev_Yuseong_FactoryGrid5)의 points.csv / edges.csv를 만든다.

좌표는 레벨에서 읽은 값(cm)을 그대로 쓴다. 맵을 고치면 아래 숫자를 고치고 다시 돌린다.
형식과 만드는 방식은 map_flow5/make_map.py(홍인기)를 따랐다.

- 열 하나가 공정 하나(TRIM, MRG, FLEX, FINAL, INSP), 왼쪽 입고 -> 오른쪽 출고.
- 셀은 통과형: 서쪽 대기 칸으로 들어가 셀을 지나 동쪽 세로 통로로 빠진다.
- 열 사이 세로 통로 V1~V4는 2차로(서쪽 차로 남행, 동쪽 차로 북행, 우측통행).
  V0(입고 쪽)와 V5(출고 쪽)는 1차로 양방향이다. 입고·출고가 세로 가운데에 있어 위아래로 모두 가야 한다.
- 대기 칸 3개(W1~W3)는 셀 입구 앞에 나란히. W2만 셀로 곧장 들어가고 W1/W3은 W2가 비면 옆으로 옮긴다.
- 빈 AGV는 출고 -> 남쪽 복귀 차선(서행) -> 충전 구역 -> 입고.

레벨은 x가 동쪽, y가 남쪽이다(위에서 보면 y가 아래로 커진다).
CSV는 입고 지점이 (0,0)이다. 레벨 좌표(cm) = CSV + LEVEL_OFFSET.
"""
import csv, math, os, sys

# 사용법: python make_map.py            -> 이 폴더에 기본안(남쪽 복귀 차선)
#         python make_map.py north <폴더> -> 북쪽 공급 차선으로 복귀하는 변형을 <폴더>에
VARIANT = sys.argv[1] if len(sys.argv) > 1 else 'south'

INB = (700.0, 3500.0)          # 입고 지점 (Zone_Inbound 중심)
OUTB = (13700.0, 3500.0)       # 출고 지점 (Zone_Outbound 중심)
LEVEL_OFFSET = INB

ROWS = {1: 1300.0, 2: 2750.0, 3: 4200.0}              # 줄 중심 y (1 = 북쪽)
COLS = {  # 열: (셀 중심 x, 대기 칸 x)
    1: (2900.0, 1940.0), 2: (5200.0, 4240.0), 3: (7500.0, 6540.0), 4: (9800.0, 8840.0), 5: (12100.0, 11140.0)}
V_LANES = {  # 세로 통로: (남행 x, 북행 x). 같은 값이면 1차로 양방향
    0: (1600.0, 1600.0), 1: (3575.0, 3925.0), 2: (5875.0, 6225.0), 3: (8175.0, 8525.0),
    4: (10475.0, 10825.0), 5: (12800.0, 12800.0)}
CELLS = {  # (열, 줄): cellId    ※ 빈 자리 (2,2) (4,2) (5,2)는 증설 자리
    (1, 1): 'TRIM-01', (1, 2): 'TRIM-02', (1, 3): 'TRIM-03',
    (2, 1): 'MRG-01', (2, 3): 'MRG-02',
    (3, 1): 'FLEX-01', (3, 2): 'FLEX-02', (3, 3): 'FLEX-03',
    (4, 1): 'FINAL-01', (4, 3): 'FINAL-02',
    (5, 1): 'INSP-01', (5, 3): 'INSP-02'}
SLOT = 280.0                   # 대기 칸 간격
# 레벨의 대기 칸 번호: 1줄은 W1이 북쪽, 2·3줄은 W1이 남쪽이다.
W1_SIGN = {1: -1, 2: 1, 3: 1}
SUP_Y = 350.0                  # 북쪽 공급 차선 중심 (SupplyLane)
RET_Y = 6700.0                 # 복귀 차선 중심 (ReturnLane)
RET_E, RET_W = (OUTB[0], RET_Y), (INB[0], RET_Y)
CHG_IN, CHG, CHG_OUT = (700.0, 6000.0), (400.0, 5400.0), (700.0, 4800.0)   # Zone_AGVCharging

points, edges = {}, []


def P(pid, typ, xy, cell=''):
    points[pid] = (typ, cell, xy)


def Ed(a, b):
    (xa, ya), (xb, yb) = points[a][2], points[b][2]
    edges.append((a, b, round(math.hypot(xb - xa, yb - ya), 1)))


def lane_id(v, d, y):
    return f'V{v}{d}-{int(round(y))}'


def dirs(v):
    sx, nx = V_LANES[v]
    return [('B', sx)] if sx == nx else [('S', sx), ('N', nx)]


# 세로 통로 지점: 각 줄의 y-280, y, y+280. V0와 V5에는 입고·출고 높이 지점을 더한다.
YS = sorted({ry + k * SLOT for ry in ROWS.values() for k in (-1, 0, 1)})
for v in V_LANES:
    ys = sorted(set(YS) | ({INB[1]} if v == 0 else set()) | ({OUTB[1]} if v == 5 else set()))
    for d, x in dirs(v):
        for y in ys:
            P(lane_id(v, d, y), 'LANE', (x, y))
        if d in ('S', 'B'):                       # 남행: y가 커지는 쪽
            for a, b in zip(ys, ys[1:]):
                Ed(lane_id(v, d, a), lane_id(v, d, b))
        if d in ('N', 'B'):                       # 북행: y가 작아지는 쪽
            for a, b in zip(ys[::-1], ys[::-1][1:]):
                Ed(lane_id(v, d, a), lane_id(v, d, b))
    if len(dirs(v)) == 2:                         # 양 끝에서 차로를 바꿔 되돌아간다
        Ed(lane_id(v, 'S', ys[-1]), lane_id(v, 'N', ys[-1]))
        Ed(lane_id(v, 'N', ys[0]), lane_id(v, 'S', ys[0]))

for (c, r), cid in CELLS.items():
    cx, bx = COLS[c]
    ry = ROWS[r]
    P(cid, 'CELL', (cx, ry), cid)
    slots = ((W1_SIGN[r], 'W1'), (0, 'W2'), (-W1_SIGN[r], 'W3'))
    for k, name in slots:
        P(f'{cid}-{name}', 'WAIT', (bx, ry + k * SLOT), cid)
    # 들어가기: 앞 통로(V c-1)에서 같은 높이의 대기 칸으로
    for k, name in slots:
        for d, _ in dirs(c - 1):
            Ed(lane_id(c - 1, d, ry + k * SLOT), f'{cid}-{name}')
    Ed(f'{cid}-W1', f'{cid}-W2')
    Ed(f'{cid}-W3', f'{cid}-W2')
    Ed(f'{cid}-W2', cid)
    # 빠지기: 셀 뒤(동쪽) 통로 V c로 곧장
    for d, _ in dirs(c):
        Ed(cid, lane_id(c, d, ry))

# 입고 -> V0, V5 -> 출고 -> 복귀 차선 -> 충전 구역 -> 입고
P('INBOUND', 'INBOUND', INB)
Ed('INBOUND', lane_id(0, 'B', INB[1]))
P('OUTBOUND', 'OUTBOUND', OUTB)
Ed(lane_id(5, 'B', OUTB[1]), 'OUTBOUND')
if VARIANT == 'north':
    # 변형: 빈 AGV가 출고 -> V5 북행 -> 북쪽 공급 차선(서행) -> V0 남행 -> 입고로 돌아온다
    v5, v0 = V_LANES[5][0], V_LANES[0][0]
    P('SUP-E', 'LANE', (v5, SUP_Y)); P('SUP-W', 'LANE', (v0, SUP_Y))
    Ed('OUTBOUND', lane_id(5, 'B', OUTB[1]))
    Ed(lane_id(5, 'B', YS[0]), 'SUP-E'); Ed('SUP-E', 'SUP-W'); Ed('SUP-W', lane_id(0, 'B', YS[0]))
    Ed(lane_id(0, 'B', INB[1]), 'INBOUND')
    # 충전 구역은 복귀 길에서 벗어나므로 입고에서 드나든다
    P('CHG-OUT', 'LANE', CHG_OUT); P('CHARGE', 'CHARGER', CHG)
    Ed('INBOUND', 'CHG-OUT'); Ed('CHG-OUT', 'CHARGE'); Ed('CHARGE', 'CHG-OUT'); Ed('CHG-OUT', 'INBOUND')
else:
    P('RET-E', 'LANE', RET_E); P('RET-W', 'LANE', RET_W)
    P('CHG-IN', 'LANE', CHG_IN); P('CHARGE', 'CHARGER', CHG); P('CHG-OUT', 'LANE', CHG_OUT)
    Ed('OUTBOUND', 'RET-E'); Ed('RET-E', 'RET-W'); Ed('RET-W', 'CHG-IN')
    Ed('CHG-IN', 'CHG-OUT')                 # 충전하지 않는 AGV는 그냥 지나간다
    Ed('CHG-IN', 'CHARGE'); Ed('CHARGE', 'CHG-OUT')
    Ed('CHG-OUT', 'INBOUND')

# 쓰이지 않는 지점(어느 길에도 안 붙은 차로 지점)은 뺀다
used = {a for a, _, _ in edges} | {b for _, b, _ in edges}
points = {k: v for k, v in points.items() if k in used}

here = os.path.dirname(os.path.abspath(__file__))
if len(sys.argv) > 2:
    here = os.path.abspath(sys.argv[2]); os.makedirs(here, exist_ok=True)
with open(os.path.join(here, 'points.csv'), 'w', newline='', encoding='utf-8') as f:
    w = csv.writer(f, lineterminator='\n'); w.writerow(['id', 'type', 'cellId', 'x', 'y'])
    for pid, (typ, cell, (x, y)) in sorted(points.items(), key=lambda kv: (kv[1][0] != 'CELL', kv[0])):
        w.writerow([pid, typ, cell, round(x - INB[0], 1), round(y - INB[1], 1)])
with open(os.path.join(here, 'edges.csv'), 'w', newline='', encoding='utf-8') as f:
    w = csv.writer(f, lineterminator='\n'); w.writerow(['from', 'to', 'distance'])
    for e in edges:
        w.writerow(e)
print(len(points), 'points', len(edges), 'edges')
