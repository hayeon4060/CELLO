"""AGV 통행 관리: 경로를 따라가며 앞차를 기다리고, 서로 막힌 것을 푼다.

Unreal(공장 재생기)은 AGV마다 "어디를 거쳐 어디까지 가라"(통로 지점 목록)만 준다.
한 걸음(1/60초)마다 AGV 하나를 어떻게 움직일지는 여기서 정한다.

  1. 다음 지점까지 방향과 거리를 잰다
  2. 방향이 다르면 제자리에서 돈다
  3. 조금 앞으로 간 자리에서 다른 AGV와 가까우면 서서 기다린다
  4. 아니면 가속해 나아가고, 서야 할 지점이 가까우면 감속한다
  5. 둘이 서로 막고 오래 서 있으면 번호가 큰 쪽이 물러나고, 그래도 안 풀리면 번호가 작은 쪽이 지나간다

좌표와 길이는 Unreal 공장 좌표(cm, 도)를 그대로 쓴다. ROS 2 표준 단위(m)로 바꾸는 것은
명령을 내보낼 때(controller.py) 한다. rclpy를 쓰지 않으므로 이 파일만 따로 시험할 수 있다.
"""
import math

NONE = -1


class Rules:
    """통행 규칙. 길이는 cm, 시간은 초."""

    def __init__(self, look_ahead=120.0, clearance=270.0, turn_short=60.0, half_core=115.0, deadlock_slack=15.0,
                 back_after=20.0, back=200.0, ghost_after=180.0):
        self.look_ahead = look_ahead      # 이만큼 앞에서 다른 AGV와 닿는지 본다
        self.clearance = clearance        # 몸(가운데 선) 사이가 이보다 가까우면 선다
        self.turn_short = turn_short      # 맞은편 대기 칸에 차가 있을 때 꺾는 지점을 이만큼 앞당긴다
        self.half_core = half_core        # AGV 몸 가운데 선의 절반 길이
        self.deadlock_slack = deadlock_slack  # 서로 막고 섰을 때만 줄여 주는 간격
        self.back_after = back_after      # 서로 막고 이만큼 서 있으면 한쪽이 물러난다
        self.back = back                  # 물러나는 거리
        self.ghost_after = ghost_after    # 그래도 안 풀리면 한쪽이 그대로 지나간다


class Agv:
    __slots__ = ('x', 'y', 'yaw', 'v', 'w', 'vmax', 'dx', 'dy', 'moving', 'blocked_by', 'pass_through',
                 'mutual_since', 'backed_off', 'in_slot', 'path')

    def __init__(self):
        self.x = self.y = self.yaw = 0.0
        self.v = self.w = self.vmax = 0.0     # 속도(cm/s), 도는 속도(도/s), 속도 상한
        self.dx = self.dy = 0.0               # 마지막으로 나아간 방향
        self.moving = False
        self.blocked_by = NONE                # 나를 막은 AGV 번호
        self.pass_through = NONE              # 무시하고 지나가기로 한 AGV 번호
        self.mutual_since = -1.0              # 서로 막기 시작한 시각
        self.backed_off = False
        self.in_slot = False                  # 셀 앞 대기 칸에 선 차인가
        self.path = []                        # 남은 지점 [[x, y, yaw], ...]


def delta_angle(a, b):
    """a에서 b까지 도는 각(도)."""
    d = b - a
    if d > 180.0:
        d -= 360.0
    elif d < -180.0:
        d += 360.0
    return d


def _point_to_segment(px, py, ax, ay, bx, by):
    vx, vy = bx - ax, by - ay
    size = vx * vx + vy * vy
    u = 0.0 if size < 1e-12 else max(0.0, min(1.0, ((px - ax) * vx + (py - ay) * vy) / size))
    return math.hypot(px - ax - u * vx, py - ay - u * vy)


def segment_distance(ax, ay, bx, by, cx, cy, dx, dy):
    """선분 AB와 선분 CD 사이의 가장 가까운 거리. 서로 엇갈리면 0이다."""
    def side(px, py, qx, qy, rx, ry):
        return (qx - px) * (ry - py) - (qy - py) * (rx - px)
    if (side(ax, ay, bx, by, cx, cy) * side(ax, ay, bx, by, dx, dy) < 0.0
            and side(cx, cy, dx, dy, ax, ay) * side(cx, cy, dx, dy, bx, by) < 0.0):
        return 0.0
    return min(_point_to_segment(ax, ay, cx, cy, dx, dy), _point_to_segment(bx, by, cx, cy, dx, dy),
               _point_to_segment(cx, cy, ax, ay, bx, by), _point_to_segment(dx, dy, ax, ay, bx, by))


def _ends(x, y, yaw, half):
    rad = math.radians(yaw)
    ox, oy = math.cos(rad) * half, math.sin(rad) * half
    return x - ox, y - oy, x + ox, y + oy


def is_blocked(agvs, index, dir_x, dir_y, ahead, rules):
    """조금 앞으로 간 자리에서 다른 AGV와 몸이 닿는가. (막힘 여부, 막은 AGV 번호)

    뒤나 옆에 있는 AGV는 보지 않는다. 서려는 자리 너머도 보지 않는다.
    """
    me = agvs[index]
    reach = min(ahead, rules.look_ahead)
    c = _ends(me.x + dir_x * reach, me.y + dir_y * reach, me.yaw, rules.half_core)
    far = (rules.clearance + 2.0 * rules.half_core + rules.look_ahead) ** 2
    for other, them in enumerate(agvs):
        ddx, ddy = them.x - me.x, them.y - me.y
        if other == index or other == me.pass_through or ddx * ddx + ddy * ddy > far or ddx * dir_x + ddy * dir_y <= 0.0:
            continue
        a = _ends(them.x, them.y, them.yaw, rules.half_core)
        after = segment_distance(*a, *c)
        if after >= rules.clearance:
            continue
        # 마주 오는 둘은 번호가 작은 쪽이 먼저 간다.
        if them.moving and them.dx * ddx + them.dy * ddy < 0.0 and index < other:
            continue
        # 서로를 앞차로 보고 둘 다 선 경우에는 나아가도 상대와 더 가까워지지 않는 쪽이 먼저 간다.
        if them.blocked_by == index and not them.moving:
            if after >= segment_distance(*a, *_ends(me.x, me.y, me.yaw, rules.half_core)) - 1.0:
                continue
            # 둘 다 가까워지는 방향이면 번호가 작은 쪽이 조금씩 나아간다. 이때만 간격 기준을 조금 줄인다.
            inch = min(ahead, 10.0)
            near = segment_distance(*a, *_ends(me.x + dir_x * inch, me.y + dir_y * inch, me.yaw, rules.half_core))
            if index < other and near >= rules.clearance - rules.deadlock_slack:
                continue
        return True, other
    return False, NONE


def remaining_to_stop(agv):
    """방향을 바꾸지 않고 갈 수 있는 남은 거리. 여기에 맞춰 감속한다."""
    distance = 0.0
    fx, fy, fyaw = agv.x, agv.y, agv.yaw
    ux = uy = 0.0
    for tx, ty, tyaw in agv.path:
        ddx, ddy = tx - fx, ty - fy
        length = math.hypot(ddx, ddy)
        if length < 0.1 or abs(delta_angle(fyaw, tyaw)) > 0.1:
            break
        if distance > 0.0 and ux * ddx / length + uy * ddy / length < 0.85:
            break
        ux, uy = ddx / length, ddy / length
        distance += length
        fx, fy, fyaw = tx, ty, tyaw
    return distance


def move(agvs, index, rules, accel, turn_max, dt, now, log=None):
    """AGV 하나를 dt초만큼 움직인다."""
    agv = agvs[index]
    agv.moving = False
    agv.blocked_by = NONE
    while dt > 0.0 and agv.path:
        step = min(dt, 0.05)
        dt -= step
        tx, ty, tyaw = agv.path[0]
        turn = delta_angle(agv.yaw, tyaw)
        length = math.hypot(tx - agv.x, ty - agv.y)
        if abs(turn) >= 0.1:
            # 제자리 회전
            agv.v = 0.0
            turn_accel = turn_max * 1.2
            agv.w = min(agv.w + turn_accel * step, turn_max, math.sqrt(2.0 * turn_accel * abs(turn)) + 1.0)
            agv.yaw += max(-agv.w * step, min(agv.w * step, turn))
            continue
        agv.w = 0.0
        agv.yaw = tyaw
        if length < 0.01:
            agv.path.pop(0)
            continue
        ux, uy = (tx - agv.x) / length, (ty - agv.y) / length
        # 이 지점에서 서거나 꺾으면 그 너머는 보지 않는다.
        stops_here = True
        if len(agv.path) > 1:
            nx, ny, nyaw = agv.path[1]
            nlen = math.hypot(nx - tx, ny - ty)
            straight = ((nx - tx) * ux + (ny - ty) * uy) / nlen if nlen > 1e-4 else 0.0
            stops_here = abs(delta_angle(tyaw, nyaw)) >= 0.1 or straight < 0.99
        blocked, who = is_blocked(agvs, index, ux, uy, length if stops_here else rules.look_ahead, rules)
        if blocked:
            agv.blocked_by = who
            # 꺾을 지점 맞은편 대기 칸에 차가 서 있으면 꺾는 지점을 조금 앞당겨 거기서 돌아 나간다.
            short = length - rules.turn_short
            if (stops_here and 0.0 < short <= rules.look_ahead and agvs[who].in_slot and not agvs[who].moving
                    and not is_blocked(agvs, index, ux, uy, short, rules)[0]):
                sx, sy = tx - ux * rules.turn_short, ty - uy * rules.turn_short
                # 같은 자리에서 방향만 바꾸는 다음 지점도 함께 옮긴다.
                if len(agv.path) > 1 and abs(agv.path[1][0] - tx) <= 0.01 and abs(agv.path[1][1] - ty) <= 0.01:
                    agv.path[1][0], agv.path[1][1] = sx, sy
                agv.path[0][0], agv.path[0][1] = sx, sy
                agv.blocked_by = NONE
                continue
            agv.v = 0.0
            break
        limit = min(agv.vmax, math.sqrt(2.0 * accel * remaining_to_stop(agv)) + 2.0)
        agv.v = min(agv.v + accel * step, limit)
        agv.dx, agv.dy = ux, uy
        agv.moving = True
        travel = agv.v * step
        if travel >= length:
            agv.x, agv.y = tx, ty
            agv.path.pop(0)
        else:
            agv.x += ux * travel
            agv.y += uy * travel
    if not agv.path:
        agv.v = 0.0

    # 서로 막고 오래 서 있으면 번호가 큰 쪽이 온 길로 조금 물러나 길을 터 준다.
    # 그래도 안 풀리면 번호가 작은 쪽이 상대를 무시하고 지나간다(영영 멈추는 것보다 낫다).
    count = len(agvs)
    if 0 <= agv.pass_through < count:
        passed = agvs[agv.pass_through]
        if math.hypot(passed.x - agv.x, passed.y - agv.y) > rules.clearance + 2.0 * rules.half_core + rules.look_ahead:
            agv.pass_through = NONE
    mutual = not agv.moving and 0 <= agv.blocked_by < count and agvs[agv.blocked_by].blocked_by == index and bool(agv.path)
    if not mutual:
        agv.mutual_since = -1.0
    elif agv.mutual_since < 0.0:
        agv.mutual_since = now
    elif now - agv.mutual_since > rules.ghost_after and index < agv.blocked_by:
        if log:
            log.warn(f'{now:.0f}초: AGV {index + 1}와 {agv.blocked_by + 1}가 서로 막고 풀리지 않아 AGV {index + 1}가 그대로 지나갑니다')
        agv.pass_through = agv.blocked_by
        agv.mutual_since = -1.0
    elif now - agv.mutual_since > rules.back_after and index > agv.blocked_by and not agv.backed_off:
        tx, ty, tyaw = agv.path[0]
        ddx, ddy = tx - agv.x, ty - agv.y
        size = math.hypot(ddx, ddy)
        if size > 1.0 and abs(delta_angle(agv.yaw, tyaw)) < 0.1 and not is_blocked(agvs, index, -ddx / size, -ddy / size, rules.back, rules)[0]:
            agv.path.insert(0, [agv.x - ddx / size * rules.back, agv.y - ddy / size * rules.back, agv.yaw])
            agv.backed_off = True
            if log:
                log.info(f'{now:.0f}초: AGV {index + 1}와 {agv.blocked_by + 1}가 서로 막아 AGV {index + 1}가 물러납니다')
    if not agv.path:
        agv.backed_off = False


def advance(agvs, rules, accel, turn_max, dt, steps, now, log=None):
    """모든 AGV를 steps걸음 움직인다. now는 마지막 걸음의 시각이다."""
    for step in range(1, steps + 1):
        at = now - (steps - step) * dt
        for index, agv in enumerate(agvs):
            if agv.path:
                move(agvs, index, rules, accel, turn_max, dt, at, log)
