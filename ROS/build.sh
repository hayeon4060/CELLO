#!/bin/bash
# cello_ros 패키지 빌드. 결과물은 WSL 안(~/cello_ws)에 둔다. Windows 폴더에 두면 느리다.
set -e
source /opt/ros/humble/setup.bash
SRC="$(cd "$(dirname "$0")" && pwd)/src"
mkdir -p ~/cello_ws && cd ~/cello_ws
colcon build --base-paths "$SRC" --build-base ~/cello_ws/build --install-base ~/cello_ws/install
