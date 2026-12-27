"""RViz2 표시 노드: 공장 바닥, 셀 12개, AGV(cmd), 로봇팔 끝점(cmd)을 MarkerArray로 낸다."""
import rclpy
from geometry_msgs.msg import PoseArray
from rclpy.node import Node
from rclpy.qos import DurabilityPolicy, QoSProfile, ReliabilityPolicy
from visualization_msgs.msg import Marker, MarkerArray

FRAME = 'factory'
# 셀 중심(m). Unreal 좌표(cm, 왼손)를 m로 바꾸고 y 부호를 뒤집은 값이다
COLS = [30.0 + 24.5 * i for i in range(5)]
ROWS = [-12.0, -26.0, -40.0]
CELLS = [('TR1', 0, 0), ('TR2', 0, 1), ('TR3', 0, 2), ('CM1', 1, 0), ('CM2', 1, 2), ('FX1', 2, 0), ('FX2', 2, 1),
         ('FX3', 2, 2), ('FN1', 3, 0), ('FN2', 3, 2), ('IN1', 4, 0), ('IN2', 4, 2)]


def marker(ns, mid, kind, x, y, z, sx, sy, sz, rgba, text=''):
    m = Marker()
    m.header.frame_id = FRAME
    m.ns, m.id, m.type, m.action = ns, mid, kind, Marker.ADD
    m.pose.position.x, m.pose.position.y, m.pose.position.z = x, y, z
    m.pose.orientation.w = 1.0
    m.scale.x, m.scale.y, m.scale.z = sx, sy, sz
    m.color.r, m.color.g, m.color.b, m.color.a = rgba
    m.text = text
    return m


class Viz(Node):
    def __init__(self):
        super().__init__('cello_viz')
        latched = QoSProfile(depth=1, reliability=ReliabilityPolicy.RELIABLE, durability=DurabilityPolicy.TRANSIENT_LOCAL)
        self.pub_static = self.create_publisher(MarkerArray, '/cello/viz/factory', latched)
        self.pub_live = self.create_publisher(MarkerArray, '/cello/viz/robots', 10)
        self.create_subscription(PoseArray, '/cello/agv/cmd', self.on_agv, 10)
        self.create_subscription(PoseArray, '/cello/arm/cmd', self.on_arm, 10)
        self.pub_static.publish(self.factory())

    def factory(self):
        arr = MarkerArray()
        arr.markers.append(marker('floor', 0, Marker.CUBE, 76.0, -32.5, -0.05, 152.0, 65.0, 0.1, (0.55, 0.58, 0.62, 1.0)))
        for i, (name, c, r) in enumerate(CELLS):
            arr.markers.append(marker('cell', i, Marker.CUBE, COLS[c], ROWS[r], 0.02, 12.0, 10.0, 0.04, (0.2, 0.8, 0.45, 0.6)))
            arr.markers.append(marker('cell_name', i, Marker.TEXT_VIEW_FACING, COLS[c], ROWS[r], 6.0, 0.0, 0.0, 2.0, (1.0, 1.0, 1.0, 1.0), name))
        return arr

    def on_agv(self, msg):
        arr = MarkerArray()
        for i, p in enumerate(msg.poses):
            m = marker('agv', i, Marker.CUBE, 0.0, 0.0, 0.0, 3.8, 1.7, 0.4, (0.1, 0.35, 0.95, 1.0))
            m.pose = p
            m.pose.position.z += 0.2
            arr.markers.append(m)
            t = marker('agv_name', i, Marker.TEXT_VIEW_FACING, p.position.x, p.position.y, 1.6, 0.0, 0.0, 1.2, (1.0, 1.0, 1.0, 1.0), f'AGV{i + 1:02d}')
            arr.markers.append(t)
        self.pub_live.publish(arr)

    def on_arm(self, msg):
        arr = MarkerArray()
        for i, p in enumerate(msg.poses):
            m = marker('arm_tip', i, Marker.SPHERE, 0.0, 0.0, 0.0, 0.35, 0.35, 0.35, (1.0, 0.6, 0.1, 1.0))
            m.pose = p
            arr.markers.append(m)
        self.pub_live.publish(arr)


def main():
    rclpy.init()
    node = Viz()
    try:
        rclpy.spin(node)
    except KeyboardInterrupt:
        pass
    finally:
        node.destroy_node()
        rclpy.try_shutdown()
