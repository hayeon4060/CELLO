from pathlib import Path
import collections as c
import copy
import datetime as dt
import json
import random
import shutil
import statistics
import subprocess

root = Path(__file__).resolve().parents[2]
data = root / 'UNREAL/TestData'
out = root / 'UNREAL/Saved/ScheduleValidation'
out.mkdir(parents=True, exist_ok=True)
classes = out / 'classes'
classes.mkdir(exist_ok=True)
subprocess.run(['javac', '-encoding', 'UTF-8', '-d', str(classes),
                *map(str, (root / 'MES/backend/plan/src/cello/plan').glob('*.java'))], check=True)

def read(path):
    return json.loads(path.read_text(encoding='utf-8-sig'))

def write(path, obj):
    path.write_text(json.dumps(obj, ensure_ascii=False, indent=2), encoding='utf-8')

def simulate(folder, order):
    write(folder / 'workorder.json', order)
    result = folder / 'events.json'
    subprocess.run(['java', '-cp', str(classes), 'cello.plan.Main', str(folder), str(result)], check=True, stdout=subprocess.DEVNULL)
    return read(result)['events']

def cv(values):
    return statistics.pstdev(values) / statistics.mean(values) if statistics.mean(values) else 0

def metrics(events, order, layout):
    vehicles = {v['vehicleId']: v for v in order['vehicles']}
    start = dt.datetime.fromisoformat(order['startAt'])
    due = {k:(dt.datetime.fromisoformat(v['dueAt'])-start).total_seconds() for k,v in vehicles.items()}
    completed = {e['vehicleId']:e['t'] for e in events if e['kind']=='vehicle.completed'}
    if completed.keys() != vehicles.keys():
        raise ValueError('Incomplete run')
    end = max(completed.values())
    margins = [due[k]-t for k,t in completed.items()]
    orders = c.defaultdict(list)
    for k,t in completed.items():
        orders[vehicles[k]['orderId']].append(t <= due[k])
    cells = {v['cellId']:0 for v in layout['cells']}
    agvs = {f'AGV-{i:02}':0 for i in range(1,order['agvCount']+1)}
    groups = c.defaultdict(list)
    for v in layout['cells']:
        groups[v['type']].append(v['cellId'])
    opened = {}
    spans = []
    setup = 0
    count = 0
    distance = empty = 0
    lead = []
    for e in events:
        kind,t = e['kind'],e['t']
        v,cell,agv = (e.get(k) for k in ('vehicleId','cellId','agvId'))
        if kind in ('vehicle.cellIn','vehicle.blockStart','vehicle.queueIn','vehicle.released'):
            opened[kind,v,cell] = t
            if kind == 'vehicle.released':
                opened['agv',agv,None] = t
        if kind == 'vehicle.setup':
            duration = e['durationSec']
            cells[cell] += duration
            setup += duration
            count += 1
            spans.append((cell,'setup',v,t,t+duration))
        if kind in ('vehicle.cellOut','vehicle.blockEnd'):
            source = 'vehicle.cellIn' if kind.endswith('cellOut') else 'vehicle.blockStart'
            begin = opened.pop((source,v,cell),t)
            cells[cell] += t-begin
            spans.append((cell,source,v,begin,t))
        if kind in ('vehicle.setup','vehicle.cellIn') and ('vehicle.queueIn',v,cell) in opened:
            spans.append((cell,'queue',v,opened.pop(('vehicle.queueIn',v,cell)),t))
        if kind == 'vehicle.completed':
            lead.append(t-opened['vehicle.released',v,None])
        if kind in ('agv.depart','agv.returnStart'):
            length = e.get('distanceCm',0)
            distance += length
            if kind == 'agv.returnStart':
                empty += length
        if kind == 'agv.returnEnd':
            begin = opened.pop(('agv',agv,None))
            agvs[agv] += max(0,min(end,t)-begin)
            spans.append((agv,'assigned',None,begin,t))
    return dict(end=end,uph=len(vehicles)*3600/end,otd=sum(map(all,orders.values()))/len(orders),
                vehicle_otd=sum(m>=0 for m in margins)/len(margins),slack=min(margins),
                mean_slack=statistics.mean(margins),setup=setup,setup_count=count,
                cell_cv=max(cv([cells[k] for k in keys]) for keys in groups.values()),
                agv_cv=cv(list(agvs.values())),max_cell=max(cells.values())/end,max_agv=max(agvs.values())/end,
                cell_rates={k:v/end for k,v in cells.items()},agv_rates={k:v/end for k,v in agvs.items()},
                queue=sum(b-a for _,kind,_,a,b in spans if kind=='queue'),
                block=sum(b-a for _,kind,_,a,b in spans if kind=='vehicle.blockStart'),
                mean_lead=statistics.mean(lead),mean_wip=sum(lead)/end,empty_ratio=empty/distance if distance else None),spans

base = read(data / 'v2_due50/workorder.json')
tight = read(data / 'v2_due70/workorder.json')
def identity(order):
    return [(v['vehicleId'],v['orderId'],v['model'],v.get('options')) for v in order['vehicles']]
assert identity(base)==identity(tight)
hev = read(data / 'v2_hev8/workorder.json')
def groups(order):
    grouped = c.defaultdict(list)
    for v in order['vehicles']:
        grouped[v['orderId']].append(v)
    return list(grouped.values())
source = groups(base)
target = groups(hev)
due_slots = sorted(v['dueAt'] for v in base['vehicles'])
offset = 0
for group in target:
    due = due_slots[offset+(len(group)-1)//2]
    for vehicle in group:
        vehicle['dueAt'] = due
    offset += len(group)
assert offset == len(due_slots)
reduced = copy.deepcopy(base)
reduced['agvCount'] = 12
shutil.copytree(data/'map_grid5',out/'map_grid5',dirs_exist_ok=True)
layout = read(data/'v2_due50/layout.json')
rules = [
    base['cellRules'],
    ['shortestWait','noSetup','nearest'],
    ['dedicated','shortestWait','nearest'],
]
objectives = {
    'makespan':lambda m:(m['end'],-m['slack'],m['setup']),
    'slack':lambda m:(-m['slack'],m['end'],m['setup']),
    'setup':lambda m:(m['setup'],m['setup_count'],m['end']),
    'balance':lambda m:(max(m['cell_cv'],m['agv_cv']),m['max_cell'],m['end']),
}
import sys
extra = '--extra' in sys.argv
summary = read(out/'summary.json') if extra else {}
complex_order = copy.deepcopy(tight)
complex_order['agvCount'] = 12
cases = [('S4',base),('S6',complex_order),('S5-cell',base)] if extra else [('S1',base),('S2',hev),('S3',tight),('S5',reduced)]
base_layout = layout
for name,original in cases:
    layout = copy.deepcopy(base_layout)
    if name == 'S4':
        layout['setupRules']['MRG']['otherPowertrain'] = 15
    if name == 'S5-cell':
        layout['cells'] = [cell for cell in layout['cells'] if cell['cellId'] != 'MRG-02']
    folder = out/name
    folder.mkdir(exist_ok=True)
    write(folder/'layout.json',layout)
    write(folder/'input.json',original)
    ordered = sorted(original['vehicles'],key=lambda v:v['releaseSeq'])
    seeds = [ordered,sorted(ordered,key=lambda v:v['dueAt']),
             sorted(ordered,key=lambda v:v['model']),sorted(ordered,key=lambda v:(v['dueAt'],v['model']))]
    randomizer = random.Random(42)
    permutations = list(seeds)
    for index in range(24):
        candidate = list(seeds[index%len(seeds)])
        for _ in range(1+index%6):
            a,b = randomizer.sample(range(len(candidate)),2)
            candidate[a],candidate[b] = candidate[b],candidate[a]
        permutations.append(candidate)
    tried = {}
    for index,permutation in enumerate(permutations):
        for rule in (rules if index<12 else rules[:1]):
            signature = (tuple(v['vehicleId'] for v in permutation),tuple(rule))
            if signature in tried:
                continue
            order = copy.deepcopy(original)
            order['cellRules'] = rule
            order['vehicles'] = [dict(v,releaseSeq=i+1,releaseAt=ordered[i]['releaseAt']) for i,v in enumerate(permutation)]
            events = simulate(folder,order)
            score,spans = metrics(events,order,layout)
            tried[signature] = (score,order,events,spans)
    entries = list(tried.values())
    feasible = [i for i,e in enumerate(entries) if e[0]['slack']>=0]
    roles = {'fifo':0}
    for key,score in objectives.items():
        roles[key] = min(feasible,key=lambda i:(score(entries[i][0]),i)) if feasible else None
    if not feasible:
        roles['least_late'] = min(range(len(entries)),key=lambda i:(-entries[i][0]['otd'],-entries[i][0]['slack'],entries[i][0]['end']))
    def vector(m):
        return (m['end'],-m['slack'],m['setup'],m['cell_cv'],m['agv_cv'],m['max_cell'],m['max_agv'])
    vectors = {i:vector(entries[i][0]) for i in feasible}
    front = [i for i in feasible if not any(all(a<=b for a,b in zip(v,vectors[i])) and v!=vectors[i] for v in vectors.values())]
    for role,index in roles.items():
        if index is None:
            continue
        score,order,events,spans = entries[index]
        write(folder/f'{role}.json',dict(id=index,kpi=score,order=order,events=events,spans=spans))
    for index in front:
        score,order,events,spans = entries[index]
        write(folder/f'front-{index}.json',dict(id=index,kpi=score,order=order,events=events,spans=spans))
    summary[name] = dict(count=len(entries),feasible=len(feasible),front=front,roles={r:None if i is None else dict(id=i,**{k:v for k,v in entries[i][0].items() if not isinstance(v,dict)}) for r,i in roles.items()})
    write(folder/'candidates.json',[dict(id=i,kpi=e[0],order=e[1]) for i,e in enumerate(entries)])
    write(out/'summary.json',summary)
    print(name,len(entries),len(feasible),roles,flush=True)
