# 셀 앞에서 기다렸는데 vehicle.queueIn 사건이 없는 차를 센다.
# Java 계산기(MES/backend/plan)를 돌려서, 도착(agv.arrive)보다 셀을 차지한 때(vehicle.setup 또는
# vehicle.cellIn 중 먼저 나온 것)가 늦은 (차, 셀)마다 그 사이에 vehicle.queueIn이 있는지 본다.
#
#   python docs/schedule-validation/check-queuein.py                  # v2_base8
#   python docs/schedule-validation/check-queuein.py v2_base8 v2_base8_model
#   python docs/schedule-validation/check-queuein.py --list v2_base8  # 빠진 차를 모두 출력
#
# 주문은 UNREAL/TestData/<시나리오>를 쓰고, 조건은 아래 값으로 바꿔서 돌린다(원본 파일은 건드리지 않는다).
from pathlib import Path
import argparse
import json
import shutil
import subprocess

parser = argparse.ArgumentParser()
parser.add_argument('scenarios', nargs='*', default=['v2_base8'])
parser.add_argument('--map', default='map_hong_factoryrun')
parser.add_argument('--agv', type=int, default=12)
parser.add_argument('--buffer', type=int, default=3)
parser.add_argument('--speed', type=float, default=40, help='AGV 속도(cm/s)')
parser.add_argument('--list', action='store_true', help='빠진 차를 모두 출력')
parser.add_argument('--src', help='다른 브랜치의 계산기 소스 폴더(*.java)로 돌릴 때')
args = parser.parse_args()

root = Path(__file__).resolve().parents[2]
data = root / 'UNREAL/TestData'
out = root / 'UNREAL/Saved/QueueInCheck'
classes = out / 'classes'
shutil.rmtree(classes, ignore_errors=True)
classes.mkdir(parents=True)
subprocess.run(['javac', '-encoding', 'UTF-8', '-d', str(classes),
                *map(str, Path(args.src or root / 'MES/backend/plan/src/cello/plan').glob('*.java'))], check=True)
shutil.copytree(data / args.map, out / args.map, dirs_exist_ok=True)

def read(path):
    return json.loads(path.read_text(encoding='utf-8-sig'))

def write(path, obj):
    path.write_text(json.dumps(obj, ensure_ascii=False, indent=2), encoding='utf-8')

def simulate(name):
    folder = out / name
    folder.mkdir(exist_ok=True)
    order = read(data / name / 'workorder.json')
    order['agvCount'] = args.agv
    order['bufferSize'] = {k: args.buffer for k in order['bufferSize']}
    layout = read(data / name / 'layout.json')
    layout['map'] = args.map
    layout['agvSpeedCmPerSec'] = args.speed
    write(folder / 'workorder.json', order)
    write(folder / 'layout.json', layout)
    result = folder / 'events.json'
    subprocess.run(['java', '-cp', str(classes), 'cello.plan.Main', str(folder), str(result)], check=True, stdout=subprocess.DEVNULL)
    return read(result)['events']

print(f'조건: 길 표 {args.map}, AGV {args.agv}대, 버퍼 {args.buffer}칸, {args.speed:g} cm/s')
for name in args.scenarios:
    arrive, queued, missing = {}, set(), []
    started = set()
    waited = 0
    for e in simulate(name):
        key = e.get('vehicleId'), e.get('cellId')
        if e['kind'] == 'agv.arrive':
            arrive[key] = e['t']
        elif e['kind'] == 'vehicle.queueIn':
            queued.add(key)
        elif e['kind'] in ('vehicle.setup', 'vehicle.cellIn') and key not in started:
            # 셋업이 있으면 cellIn은 셋업이 끝난 뒤에 나온다. 셀을 차지한 때는 둘 중 먼저 나온 사건이다.
            started.add(key)
            if e['t'] > arrive[key]:
                waited += 1
                if key not in queued:
                    missing.append((key[1], key[0], arrive[key], e['t']))
    rate = 100 * len(missing) / waited if waited else 0
    print(f'{name}: 기다린 {waited}건 중 queueIn 없음 {len(missing)}건 ({rate:.0f}%)')
    for cell, vehicle, start, end in sorted(missing)[:None if args.list else 5]:
        print(f'  {cell} {vehicle}: 도착 {start:g}초, 셀 차지 {end:g}초, 대기 {end - start:g}초')
    if len(missing) > 5 and not args.list:
        print(f'  ... 나머지 {len(missing) - 5}건은 --list로 본다')
