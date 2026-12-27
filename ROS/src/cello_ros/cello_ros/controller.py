"""AGV·로봇팔 제어 노드.

AGV: 통행 관리를 여기서 한다. Unreal(공장 재생기)은 AGV마다 갈 길(통로 지점 목록)만 정해서
/cello/agv/traffic/request 로 보낸다. 이 노드가 걸음마다 회전, 앞차 대기, 가속·감속, 서로 막힘 풀기를
계산해(traffic.py) /cello/agv/traffic/result 로 돌려주고, Unreal은 그 결과대로만 AGV를 놓는다.
같은 자세를 /cello/agv/cmd (PoseArray, m)로도 내서 RViz2에서 볼 수 있다.

로봇팔: Unreal이 내는 목표(/cello/arm/setpoint)를 받아 구동 명령(/cello/arm/cmd)을 낸다.
지금은 목표를 그대로 따라간다(오차 0).

통행 요청과 결과는 std_msgs/String 안의 JSON이다. 길이는 Unreal 공장 좌표(cm, 도)다.
  요청: {"seq", "steps"(걸음 수), "dt"(걸음 길이, 초), "now"(공장 시각), "accel", "turn", "agvs": [...]}
  결과: {"seq", "estop", "agvs": [...]}
  AGV:  {"p": [x, y, yaw], "v": 속도, "w": 도는 속도, "vmax": 속도 상한, "dir": [x, y], "mv": 움직이는 중,
         "blk": 막은 AGV, "pass": 지나가기로 한 AGV, "mut": 서로 막기 시작한 시각, "back": 물러났는가,
         "slot": 대기 칸에 선 차, "path": [[x, y, yaw], ...]}
이 노드는 요청 사이에 AGV 상태를 들고 있지 않는다. 요청에 든 상태에서 steps걸음을 나아간 상태를 돌려준다.
그래서 노드를 껐다 켜도 AGV가 튀지 않는다.

통행 규칙은 파라미터(m, 초)로 바꿀 수 있다. 예: ros2 param set /cello_controller clearance 3.5
"""
import json
import math

import rclpy
from geometry_msgs.msg import Pose, PoseArray
from rclpy.node import Node
from rclpy.qos import HistoryPolicy, QoSProfile, ReliabilityPolicy
from std_msgs.msg import Bool, String

from cello_ros import traffic

QOS = QoSProfile(depth=50, history=HistoryPolicy.KEEP_LAST, reliability=ReliabilityPolicy.RELIABLE)

# 통행 규칙 파라미터: 이름 → (기본값, traffic.Rules의 이름, 곱할 값). 길이는 m로 받아 cm로 바꾼다.
RULES = {
    'look_ahead': (1.2, 'look_ahead', 100.0),
    'clearance': (2.7, 'clearance', 100.0),
    'turn_short': (0.6, 'turn_short', 100.0),
    'body_half_length': (1.15, 'half_core', 100.0),
    'deadlock_slack': (0.15, 'deadlock_slack', 100.0),
    'deadlock_back_after': (20.0, 'back_after', 1.0),
    'deadlock_back': (2.0, 'back', 100.0),
    'deadlock_ghost_after': (180.0, 'ghost_after', 1.0),
}


def read_agv(item):
    agv = traffic.Agv()
    agv.x, agv.y, agv.yaw = item['p']
    agv.v, agv.w, agv.vmax = item['v'], item['w'], item['vmax']
    agv.dx, agv.dy = item['dir']
    agv.moving = bool(item['mv'])
    agv.blocked_by = item['blk']
    agv.pass_through = item['pass']
    agv.mutual_since = item['mut']
    agv.backed_off = bool(item['back'])
    agv.in_slot = bool(item['slot'])
    agv.path = [list(point) for point in item['path']]
    return agv


def write_agv(agv):
    return {
        'p': [round(agv.x, 6), round(agv.y, 6), round(agv.yaw, 6)], 'v': round(agv.v, 6), 'w': round(agv.w, 6),
        'dir': [round(agv.dx, 9), round(agv.dy, 9)], 'mv': int(agv.moving), 'blk': agv.blocked_by, 'pass': agv.pass_through,
        'mut': round(agv.mutual_since, 6), 'back': int(agv.backed_off),
        'path': [[round(x, 6), round(y, 6), round(yaw, 6)] for x, y, yaw in agv.path],
    }


class Controller(Node):
    def __init__(self):
        super().__init__('cello_controller')
        self.estop = False
        # 시험용 보정(m). 값을 주면 Unreal의 팔 끝이 그만큼 옮겨 가므로 팔이 이 노드의 명령으로 움직인다는 것을
        # 눈으로 확인할 수 있다.  ros2 param set /cello_controller arm_offset_z 0.5
        self.declare_parameter('arm_offset_z', 0.0)
        for name, (default, _, _) in RULES.items():
            self.declare_parameter(name, default)
        self.count = {'agv': 0, 'arm': 0}
        self.last = {'agv': 0, 'arm': 0}
        self.blocked = 0
        self.pub_arm = self.create_publisher(PoseArray, '/cello/arm/cmd', QOS)
        self.pub_agv = self.create_publisher(PoseArray, '/cello/agv/cmd', QOS)
        self.pub_traffic = self.create_publisher(String, '/cello/agv/traffic/result', QOS)
        self.pub_sim = self.create_publisher(String, '/cello/sim/command', QOS)
        self.pub_status = self.create_publisher(String, '/cello/controller/status', 10)
        self.create_subscription(String, '/cello/agv/traffic/request', self.on_traffic, QOS)
        self.create_subscription(PoseArray, '/cello/arm/setpoint', self.on_arm, QOS)
        self.create_subscription(Bool, '/cello/estop', self.on_estop, 10)
        self.create_timer(1.0, self.on_status)
        self.get_logger().info('cello_controller 시작: AGV 통행 관리와 로봇팔 명령을 맡습니다')

    def rules(self):
        rules = traffic.Rules()
        for name, (_, field, scale) in RULES.items():
            setattr(rules, field, self.get_parameter(name).value * scale)
        return rules

    def on_traffic(self, msg):
        try:
            request = json.loads(msg.data)
            agvs = [read_agv(item) for item in request['agvs']]
            steps, dt, now = int(request['steps']), float(request['dt']), float(request['now'])
            accel, turn = float(request['accel']), float(request['turn'])
        except (ValueError, KeyError, TypeError) as error:
            self.get_logger().error(f'통행 요청을 읽지 못했습니다: {error}')
            return
        if not self.estop:
            # 비상 정지 중에는 나아가지 않는다. 받은 자리 그대로 돌려주므로 AGV는 그 자리에 선다
            traffic.advance(agvs, self.rules(), accel, turn, dt, steps, now, self.get_logger())
        self.pub_traffic.publish(String(data=json.dumps(
            {'seq': request['seq'], 'estop': self.estop, 'agvs': [write_agv(agv) for agv in agvs]}, separators=(',', ':'))))
        self.count['agv'] += 1
        self.blocked = sum(1 for agv in agvs if agv.path and not agv.moving and agv.blocked_by != traffic.NONE)

        # RViz2와 다른 노드가 볼 자세(m, 오른손 좌표). Unreal 좌표에서 y와 yaw의 부호가 바뀐다
        poses = PoseArray()
        poses.header.stamp = self.get_clock().now().to_msg()
        poses.header.frame_id = 'factory'
        for agv in agvs:
            pose = Pose()
            pose.position.x, pose.position.y = agv.x * 0.01, -agv.y * 0.01
            half = math.radians(-agv.yaw) * 0.5
            pose.orientation.z, pose.orientation.w = math.sin(half), math.cos(half)
            poses.poses.append(pose)
        self.pub_agv.publish(poses)

    def on_arm(self, msg):
        if self.estop:
            return  # 비상 정지 중에는 명령을 내지 않는다. Unreal의 팔은 마지막 자리에서 선다
        dz = self.get_parameter('arm_offset_z').value
        if dz:
            for pose in msg.poses:
                pose.position.z += dz
        self.pub_arm.publish(msg)
        self.count['arm'] += 1

    def on_estop(self, msg):
        if msg.data == self.estop:
            return
        self.estop = msg.data
        # 공장 시계도 같이 멈춰야 화면과 계획이 어긋나지 않는다
        self.pub_sim.publish(String(data='pause' if self.estop else 'resume'))
        self.get_logger().warn('비상 정지' if self.estop else '비상 정지 해제')

    def on_status(self):
        rate = {k: self.count[k] - self.last[k] for k in self.count}
        self.last = dict(self.count)
        self.pub_status.publish(String(data=json.dumps(
            {'estop': self.estop, 'agv_hz': rate['agv'], 'arm_hz': rate['arm'], 'agv_waiting': self.blocked})))


def main():
    rclpy.init()
    node = Controller()
    try:
        rclpy.spin(node)
    except KeyboardInterrupt:
        pass
    finally:
        node.destroy_node()
        rclpy.try_shutdown()
