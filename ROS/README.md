# ROS 2 — AGV 통행 관리와 표시 (선택 구성)

Unreal 공장 재생기(`ACELLOFactoryRun`)를 실행 인자 `-CELLORos=ws://localhost:9090`으로 켰을 때만 쓴다.
인자가 없으면 Unreal이 전부 직접 계산하고, 이 폴더는 필요 없다.

## 하는 일
- **AGV**: Unreal은 AGV마다 갈 길(통로 지점 목록)만 정한다. 걸음마다의 회전, 앞차 대기, 가속·감속,
  서로 막힘 풀기는 제어 노드가 계산해 돌려준다(`cello_ros/traffic.py`, `controller.py`).
- **로봇팔**: Unreal이 낸 목표를 그대로 돌려준다(통과형).
- **표시**: 공장 바닥, 셀 12개, AGV, 팔 끝점을 RViz2에서 볼 수 있다(`viz.py`).

## 준비 (한 번)
WSL2 Ubuntu 22.04에 ROS 2 Humble과 rosbridge를 설치한다.

```
sudo apt install ros-humble-desktop ros-humble-rosbridge-server python3-colcon-common-extensions
```

## 켜는 법
WSL에서 실행한다. `<repo>`는 저장소를 받은 폴더다(예: `/mnt/c/.../CELLO`).

```
bash <repo>/ROS/build.sh              # 패키지를 고친 뒤에도 다시 실행. 결과물은 ~/cello_ws
bash <repo>/ROS/start.sh              # rosbridge(9090) + 제어 노드 + 표시 노드
bash <repo>/ROS/start.sh rviz:=true   # RViz2도 같이 띄움
```

그다음 Unreal을 `-CELLORos=ws://localhost:9090`을 붙여 켠다.

## 한계
- 약 30배속까지만 따라온다. 빨리 감기(`-CELLOFastForward`)와 같이 쓰지 못한다.
- 배속을 올리면 이동이 걸음 묶음 단위로 계산돼, ROS 없이 돌린 것과 셀 투입 순서가 달라질 수 있다.
  전략 비교용 KPI는 ROS 없이 돌린다.
- 제어 노드가 1초 안에 답하지 않으면 그 묶음은 Unreal이 직접 계산하고 이어 간다.

## 토픽
| 토픽 | 형식 | 방향 |
|---|---|---|
| `/cello/agv/traffic/request` | `std_msgs/String`(JSON, cm·도) | Unreal → 제어 노드 |
| `/cello/agv/traffic/result` | `std_msgs/String`(JSON, cm·도) | 제어 노드 → Unreal |
| `/cello/agv/cmd` | `geometry_msgs/PoseArray`(m) | 제어 노드 → RViz2 표시용 |
| `/cello/arm/setpoint`, `/cello/arm/cmd` | `geometry_msgs/PoseArray`(m) | Unreal ↔ 제어 노드 |
| `/cello/estop` | `std_msgs/Bool` | 비상 정지(공장 시계도 같이 멈춤) |
| `/cello/controller/status` | `std_msgs/String`(JSON) | 1초마다 제어 노드 상태 |

통행 규칙은 파라미터(m, 초)로 바꾼다. 예: `ros2 param set /cello_controller clearance 3.5`
