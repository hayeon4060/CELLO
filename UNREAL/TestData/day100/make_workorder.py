"""샘플 발주서(orders.json)에서 작업지시(workorder.json)를 만든다.
백엔드(MES)가 하는 일을 가장 단순하게 흉내 낸 것으로, 주문 순서대로 한 대씩 투입한다(FIFO).
사용: python -I make_workorder.py [시나리오 폴더]   (생략하면 이 폴더)
"""
import json
import os
import sys
from datetime import datetime, timedelta, timezone

here = os.path.dirname(os.path.abspath(__file__))
out = sys.argv[1] if len(sys.argv) > 1 else here
orders = json.load(open(os.path.join(out, 'orders.json'), encoding='utf-8'))
base = json.load(open(os.path.join(here, '..', 'mixmap', 'workorder.json'), encoding='utf-8'))
start = datetime.fromisoformat(orders['startAt'])
interval = orders['releaseIntervalSec']

vehicles = []
for order in orders['orders']:
    due = (datetime.fromisoformat(orders['startAt']) + timedelta(seconds=order['dueAfterSec'])).isoformat()
    for _ in range(order['quantity']):
        i = len(vehicles)
        vehicles.append({
            'vehicleId': f'V-{i + 1:04d}',
            'orderId': order['orderId'],
            'model': order['model'],
            'options': order['options'],
            'dueAt': due,
            'releaseSeq': i + 1,
            'releaseAt': interval * i,
        })

work = {
    'runId': 'R-' + os.path.basename(out).upper() + '-001',
    'scheduleId': 'S-' + os.path.basename(out).upper() + '-FIFO',
    'startAt': orders['startAt'],
    'seed': base['seed'],
    'stepSec': base['stepSec'],
    'vehicles': vehicles,
    'cellRules': base['cellRules'],
    'agvCount': orders['agvCount'],
    'bufferSize': orders['bufferSize'],
    'variation': {'workTimePct': 0},
}
json.dump(work, open(os.path.join(out, 'workorder.json'), 'w', encoding='utf-8', newline='\n'), ensure_ascii=False, indent='\t')
open(os.path.join(out, 'workorder.json'), 'a', encoding='utf-8', newline='\n').write('\n')
print(f"주문 {len(orders['orders'])}건 -> 차 {len(vehicles)}대")
