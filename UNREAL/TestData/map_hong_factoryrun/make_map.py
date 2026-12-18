"""홍인기 님 공장 배치(152 x 65 m, 통과형 5열)의 points.csv / edges.csv를 만든다.

    python make_map.py

기준 레벨: Content/Maps/Dev/hong/L_Dev_hong_FactoryRun (셀, 대기 칸, 통로는 L_Dev_hong_FactoryGrid5와 같다).
좌표는 레벨 좌표(cm, x 동쪽, y 남쪽)로 적고, CSV에는 입고 지점을 (0, 0)으로 옮겨 쓴다.
    레벨 좌표 = CSV + INB

길의 규칙은 map_flow5(홍인기 님 제안)와 같다.
- 셀은 통과형: 서쪽 대기 칸으로 들어가 셀을 지나 동쪽 세로 통로로 빠진다.
- 열 사이 세로 통로 V1~V4는 2차로(서쪽 차로 남행, 동쪽 차로 북행). V0는 북행, V5는 남행 1차로.
- 대기 칸 W1~W3은 셀 입구 앞에 남북으로 나란하다. W2만 셀로 곧장 들어간다.
- 빈 AGV는 출고 -> 남쪽 복귀 차선(서행) -> 충전 갈림길 -> 입고.

입고와 출고 자리를 바꿀 때는 아래 INB, OUTB 두 값만 고치고 다시 돌린다.
"""
import csv, math, os

# --- 입고와 출고 (레벨 좌표, cm). 레벨에서 잰 값 ---
INB = (975.0, 4150.0)          # CELLOFactoryRun.cpp의 DropPos (차를 내려놓는 자리)
OUTB = (14150.0, 4930.0)       # CELLOFactoryRun.cpp의 LiftPos (바퀴 리프트)
# L_Dev_hong_FactoryGrid5 기준으로 바꾸려면: INB = (975.0, 5200.0)  Lane_Inbound 중심,
#                                           OUTB = (14500.0, 4930.0) Zone_Outbound 중심

ROWS = {1: 1200.0, 2: 2600.0, 3: 4000.0}             # 줄 중심 y (1 = 북쪽)
COLS = {  # 열: (셀 중심 x, 대기 칸 x)
    1: (3000.0, 2125.0), 2: (5450.0, 4575.0), 3: (7900.0, 7025.0), 4: (10350.0, 9475.0), 5: (12800.0, 11925.0)}
V_LANES = {  # 세로 통로: (남행 x, 북행 x). None은 그 방향 차로 없음
    0: (None, 1600.0), 1: (3775.0, 4125.0), 2: (6225.0, 6575.0), 3: (8675.0, 9025.0),
    4: (11125.0, 11475.0), 5: (13600.0, None)}
CELLS = {  # (열, 줄): cellId    ※ 빈 자리 (2,2) (4,2) (5,2)는 레벨의 ReserveSlot(증설 자리)
    (1, 1): 'TRIM-01', (1, 2): 'TRIM-02', (1, 3): 'TRIM-03',
    (2, 1): 'MRG-01', (2, 3): 'MRG-02',
    (3, 1): 'FLEX-01', (3, 2): 'FLEX-02', (3, 3): 'FLEX-03',
    (4, 1): 'FINAL-01', (4, 3): 'FINAL-02',
    (5, 1): 'INSP-01', (5, 3): 'INSP-02'}
SLOT = 300.0                   # 대기 칸 간격. W1이 북쪽(y - 300), W3이 남쪽(y + 300)
RET_Y = 6100.0                 # 복귀 차선 중심 (ReturnLane y 5900~6300)
CHG = (425.0, 5150.0)          # Zone_Charger 중심
CHG_IN_Y, CHG_OUT_Y = 5700.0, 4600.0

points, edges = {}, []


def P(pid, typ, xy, cell=''):
    points[pid] = (typ, cell, xy)


def Ed(a, b):
    (xa, ya), (xb, yb) = points[a][2], points[b][2]
    edges.append((a, b, round(math.hypot(xb - xa, yb - ya), 1)))


def lane_id(v, d, y):
    return f'V{v}{d}-{int(round(y))}'


# 세로 통로 지점: 각 줄의 y-300, y, y+300. 북쪽(작은 y)부터
YS = sorted({ry + k * SLOT for ry in ROWS.values() for k in (-1, 0, 1)})
for v, (sx, nx) in V_LANES.items():
    if sx is not None:                              # 남행: y가 커지는 쪽
        for y in YS:
            P(lane_id(v, 'S', y), 'LANE', (sx, y))
        for a, b in zip(YS, YS[1:]):
            Ed(lane_id(v, 'S', a), lane_id(v, 'S', b))
    if nx is not None:                              # 북행: y가 작아지는 쪽
        for y in YS:
            P(lane_id(v, 'N', y), 'LANE', (nx, y))
        for a, b in zip(YS[::-1], YS[::-1][1:]):
            Ed(lane_id(v, 'N', a), lane_id(v, 'N', b))
    if sx is not None and nx is not None:           # 양 끝에서 차로를 바꿔 되돌아간다
        Ed(lane_id(v, 'N', YS[0]), lane_id(v, 'S', YS[0]))
        Ed(lane_id(v, 'S', YS[-1]), lane_id(v, 'N', YS[-1]))

for (c, r), cid in CELLS.items():
    cx, bx = COLS[c]
    ry = ROWS[r]
    P(cid, 'CELL', (cx, ry), cid)
    for k, name in ((-1, 'W1'), (0, 'W2'), (1, 'W3')):
        P(f'{cid}-{name}', 'WAIT', (bx, ry + k * SLOT), cid)
    # 들어가기: 앞 통로(V c-1)의 두 차로에서 같은 높이의 대기 칸으로
    sx, nx = V_LANES[c - 1]
    for k, name in ((-1, 'W1'), (0, 'W2'), (1, 'W3')):
        for d, x in (('S', sx), ('N', nx)):
            if x is not None:
                Ed(lane_id(c - 1, d, ry + k * SLOT), f'{cid}-{name}')
    Ed(f'{cid}-W1', f'{cid}-W2')
    Ed(f'{cid}-W3', f'{cid}-W2')
    Ed(f'{cid}-W2', cid)
    # 빠지기: 셀 뒤(동쪽) 통로 V c의 두 차로로 곧장
    sx, nx = V_LANES[c]
    for d, x in (('S', sx), ('N', nx)):
        if x is not None:
            Ed(cid, lane_id(c, d, ry))

# 입고 -> V0, V5 -> 출고 -> 복귀 차선 -> 충전 갈림길 -> 입고
P('INBOUND', 'INBOUND', INB)
Ed('INBOUND', lane_id(0, 'N', YS[-1]))
P('OUTBOUND', 'OUTBOUND', OUTB)
P('V5S-END', 'LANE', (V_LANES[5][0], OUTB[1]))
Ed(lane_id(5, 'S', YS[-1]), 'V5S-END')
Ed('V5S-END', 'OUTBOUND')
P('RET-E', 'LANE', (OUTB[0], RET_Y)); P('RET-W', 'LANE', (INB[0], RET_Y))
P('CHG-IN', 'LANE', (INB[0], CHG_IN_Y)); P('CHARGE', 'CHARGER', CHG); P('CHG-OUT', 'LANE', (INB[0], CHG_OUT_Y))
Ed('OUTBOUND', 'RET-E'); Ed('RET-E', 'RET-W'); Ed('RET-W', 'CHG-IN')
Ed('CHG-IN', 'CHG-OUT')                 # 충전하지 않는 AGV는 그냥 지나간다
Ed('CHG-IN', 'CHARGE'); Ed('CHARGE', 'CHG-OUT')
Ed('CHG-OUT', 'INBOUND')

# 어느 길에도 안 붙은 차로 지점은 뺀다
used = {a for a, _, _ in edges} | {b for _, b, _ in edges}
points = {k: v for k, v in points.items() if k in used}

here = os.path.dirname(os.path.abspath(__file__))
with open(os.path.join(here, 'points.csv'), 'w', newline='', encoding='utf-8') as f:
    w = csv.writer(f, lineterminator='\n'); w.writerow(['id', 'type', 'cellId', 'x', 'y'])
    for pid, (typ, cell, (x, y)) in sorted(points.items(), key=lambda kv: (kv[1][0] != 'CELL', kv[0])):
        w.writerow([pid, typ, cell, round(x - INB[0], 1), round(y - INB[1], 1)])
with open(os.path.join(here, 'edges.csv'), 'w', newline='', encoding='utf-8') as f:
    w = csv.writer(f, lineterminator='\n'); w.writerow(['from', 'to', 'distance'])
    for e in edges:
        w.writerow(e)
print(len(points), 'points', len(edges), 'edges', '| 오프셋', INB)
