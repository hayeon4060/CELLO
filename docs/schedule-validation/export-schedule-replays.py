from pathlib import Path
import json
import shutil
root=Path(__file__).resolve().parents[2] / 'UNREAL/Saved/ScheduleValidation'
summary=json.loads((root/'summary.json').read_text(encoding='utf8'))
out=root/'replay'
shutil.copytree(root/'map_grid5',out/'map_grid5',dirs_exist_ok=True)
count=0
for scenario,result in summary.items():
    seen=set()
    for role,item in result['roles'].items():
        if item is None or item['id'] in seen: continue
        seen.add(item['id'])
        src=root/scenario
        dst=out/f'{scenario}-{role}'
        dst.mkdir(exist_ok=True)
        run=json.loads((src/f'{role}.json').read_text(encoding='utf8'))
        shutil.copyfile(src/'layout.json',dst/'layout.json')
        (dst/'workorder.json').write_text(json.dumps(run['order']),encoding='utf8')
        (dst/'events.json').write_text(json.dumps({'events':run['events']}),encoding='utf8')
        count+=1
print('Replay inputs:',count)
