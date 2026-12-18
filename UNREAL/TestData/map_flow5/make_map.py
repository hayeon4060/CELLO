"""5열 통과형 셀 맵(map_flow5)의 points.csv / edges.csv를 만든다.

설계 요약 (자세한 설명은 README.md):
- 열 하나가 공정 하나(TRIM, MRG, FLEX, FINAL, INSP), 왼쪽 입고 -> 오른쪽 출고.
- 셀은 통과형: 서쪽 대기 칸으로 들어가 셀을 지나 동쪽 세로 통로로 빠진다. 후진 이탈 없음.
- 열 사이 세로 통로 V1~V4는 2차로(남행 서쪽, 북행 동쪽, 우측통행). V0는 북행, V5는 남행 1차로.
- 대기 칸 3개(W1~W3)는 셀 입구 앞에 나란히. W2만 셀로 곧장 들어가고 W1/W3은 W2가 비면 옆으로 옮긴다.
- 빈 AGV는 출고 -> 남쪽 복귀로(서행) -> 충전 갈림길 -> 입고.

좌표: 건물 남서쪽 모서리 기준 m로 설계하고, CSV는 cm이며 입고 지점이 (0,0)이다.
레벨 좌표(cm) = CSV + LEVEL_OFFSET.
"""
import csv, math, os

M = 100.0                      # m -> cm
INB = (6.0, 14.0)              # 입고 지점 (건물 좌표, m)
LEVEL_OFFSET = (INB[0] * M, INB[1] * M)

ROWS = {1: 50.0, 2: 38.0, 3: 26.0, 4: 14.0}          # 줄 중심 y (1 = 북쪽)
COLS = {  # 열: (셀 중심 x, 대기 칸 x)
    1: (27.5, 18.75), 2: (52.0, 43.25), 3: (76.5, 67.75), 4: (101.0, 92.25), 5: (125.5, 116.75)}
V_LANES = {  # 세로 통로: (남행 x, 북행 x). None은 그 방향 차로 없음
    0: (None, 14.0), 1: (35.25, 38.75), 2: (59.75, 63.25), 3: (84.25, 87.75), 4: (108.75, 112.25), 5: (133.5, None)}
CELLS = {  # (열, 줄): cellId    ※ 증설 자리: (1,4) TRIM-04, (2,4) MRG-03, (4,4) FINAL-03
    (1, 1): 'TRIM-01', (1, 2): 'TRIM-02', (1, 3): 'TRIM-03',
    (2, 2): 'MRG-01', (2, 3): 'MRG-02',
    (3, 1): 'FLEX-01', (3, 2): 'FLEX-02', (3, 3): 'FLEX-03',
    (4, 2): 'FINAL-01', (4, 3): 'FINAL-02',
    (5, 2): 'INSP-01', (5, 3): 'INSP-02'}
RESERVED = {(1, 4): 'TRIM-04', (2, 4): 'MRG-03', (4, 4): 'FINAL-03'}
SLOT = 3.0                     # 대기 칸 간격 (m)
OUTB = (140.0, 8.0)
RET_E, RET_W = (140.0, 4.0), (6.0, 4.0)
CHG_IN, CHG, CHG_OUT = (6.0, 7.0), (2.5, 9.0), (6.0, 11.0)

points, edges = {}, []

def P(pid, typ, xy, cell=''):
    points[pid] = (typ, cell, xy)

def Ed(a, b):
    (xa, ya), (xb, yb) = points[a][2], points[b][2]
    edges.append((a, b, round(math.hypot(xb - xa, yb - ya) * M, 1)))

def lane_id(v, d, y):
    return f'V{v}{d}-{int(round(y * M))}'

# 세로 통로 지점: 각 줄의 y-3, y, y+3
YS = sorted({ry + k * SLOT for ry in ROWS.values() for k in (-1, 0, 1)})
for v, (sx, nx) in V_LANES.items():
    if sx is not None:
        for y in YS:
            P(lane_id(v, 'S', y), 'LANE', (sx, y))
        for a, b in zip(YS[::-1], YS[::-1][1:]):
            Ed(lane_id(v, 'S', a), lane_id(v, 'S', b))
    if nx is not None:
        for y in YS:
            P(lane_id(v, 'N', y), 'LANE', (nx, y))
        for a, b in zip(YS, YS[1:]):
            Ed(lane_id(v, 'N', a), lane_id(v, 'N', b))
    if sx is not None and nx is not None:          # 양 끝에서 차로를 바꿔 되돌아간다
        Ed(lane_id(v, 'N', YS[-1]), lane_id(v, 'S', YS[-1]))
        Ed(lane_id(v, 'S', YS[0]), lane_id(v, 'N', YS[0]))
# 교차로 성격의 지점(차로가 셀 출구·대기 칸과 만나는 곳)은 LANE으로 둔다.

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

# 입고 -> V0, V5 -> 출고 -> 복귀로 -> 충전 갈림길 -> 입고
P('INBOUND', 'INBOUND', INB)
Ed('INBOUND', lane_id(0, 'N', YS[0]))
P('OUTBOUND', 'OUTBOUND', OUTB)
P('V5S-END', 'LANE', (V_LANES[5][0], OUTB[1]))
Ed(lane_id(5, 'S', YS[0]), 'V5S-END')
Ed('V5S-END', 'OUTBOUND')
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
with open(os.path.join(here, 'points.csv'), 'w', newline='', encoding='utf-8') as f:
    w = csv.writer(f, lineterminator='\n'); w.writerow(['id', 'type', 'cellId', 'x', 'y'])
    for pid, (typ, cell, (x, y)) in sorted(points.items(), key=lambda kv: (kv[1][0] != 'CELL', kv[0])):
        w.writerow([pid, typ, cell, round((x - INB[0]) * M, 1), round((y - INB[1]) * M, 1)])
with open(os.path.join(here, 'edges.csv'), 'w', newline='', encoding='utf-8') as f:
    w = csv.writer(f, lineterminator='\n'); w.writerow(['from', 'to', 'distance'])
    for e in edges:
        w.writerow(e)
print(len(points), 'points', len(edges), 'edges')
