"""샘플 발주서(orders.json)에서 작업지시(workorder.json)를 만든다.
백엔드(MES)가 하는 일을 가장 단순하게 흉내 낸 것으로, 주문 순서대로 한 대씩 투입한다(FIFO).
사용: python -I make_workorder.py   (이 폴더에서 실행)
"""
import json
from datetime import datetime, timedelta, timezone

orders = json.load(open('orders.json', encoding='utf-8'))
base = json.load(open('../mixmap/workorder.json', encoding='utf-8'))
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
    'runId': 'R-DAY100-001',
    'scheduleId': 'S-DAY100-FIFO',
    'startAt': orders['startAt'],
    'seed': base['seed'],
    'stepSec': base['stepSec'],
    'vehicles': vehicles,
    'cellRules': base['cellRules'],
    'agvCount': orders['agvCount'],
    'bufferSize': orders['bufferSize'],
    'variation': {'workTimePct': 0},
}
json.dump(work, open('workorder.json', 'w', encoding='utf-8', newline='\n'), ensure_ascii=False, indent='\t')
open('workorder.json', 'a', encoding='utf-8', newline='\n').write('\n')
print(f"주문 {len(orders['orders'])}건 -> 차 {len(vehicles)}대")
