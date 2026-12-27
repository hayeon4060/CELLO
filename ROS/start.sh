#!/bin/bash
# rosbridge(9090) + 제어 노드 + 표시 노드. RViz2도 띄우려면: ./start.sh rviz:=true
source /opt/ros/humble/setup.bash
source ~/cello_ws/install/setup.bash
exec ros2 launch cello_ros cello.launch.py "$@"
