"""rosbridge(9090) + 제어 노드 + 표시 노드. rviz:=true 를 주면 RViz2도 띄운다."""
import os

from ament_index_python.packages import get_package_share_directory
from launch import LaunchDescription
from launch.actions import DeclareLaunchArgument
from launch.conditions import IfCondition
from launch.substitutions import LaunchConfiguration
from launch_ros.actions import Node


def generate_launch_description():
    share = get_package_share_directory('cello_ros')
    return LaunchDescription([
        DeclareLaunchArgument('rviz', default_value='false'),
        Node(package='rosbridge_server', executable='rosbridge_websocket', name='rosbridge_websocket',
             parameters=[{'port': 9090, 'address': '0.0.0.0', 'max_message_size': 10000000}]),
        Node(package='cello_ros', executable='controller', name='cello_controller'),
        Node(package='cello_ros', executable='viz', name='cello_viz'),
        # RViz2의 기준 좌표계(factory)가 있다는 것을 알려 준다
        Node(package='tf2_ros', executable='static_transform_publisher', name='factory_frame',
             arguments=['--frame-id', 'map', '--child-frame-id', 'factory']),
        Node(package='rviz2', executable='rviz2', name='rviz2', arguments=['-d', os.path.join(share, 'rviz', 'cello.rviz')],
             condition=IfCondition(LaunchConfiguration('rviz'))),
    ])
