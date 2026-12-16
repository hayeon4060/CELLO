from pathlib import Path
import html
import json

root = Path(__file__).resolve().parents[2] / 'UNREAL/Saved/ScheduleValidation'
summary = json.loads((root/'summary.json').read_text(encoding='utf-8'))
labels = dict(fifo='FIFO',makespan='Completion',slack='Slack',setup='Setup',balance='Balance',least_late='Fallback')
keys = ['end','uph','otd','vehicle_otd','slack','mean_slack','setup','setup_count','cell_cv','agv_cv','max_cell','max_agv','queue','block','mean_lead','mean_wip','empty_ratio']
units = dict(end='(s)',slack='(s)',mean_slack='(s)',setup='(s)',queue='(s)',block='(s)',mean_lead='(s)',uph='(units/h)')
parts = ['<!doctype html><meta charset=utf-8><title>CELLO Schedule Validation</title><style>body{font:15px system-ui;margin:32px;color:#172638}table{border-collapse:collapse}td,th{padding:7px 13px;border:1px solid #dde5ef;text-align:right}th{background:#eff5fc}details{margin:12px 0}summary{cursor:pointer;font-weight:bold}.row{display:grid;grid-template-columns:95px 1fr;align-items:center;font-size:12px}.track{position:relative;background:#eff3f7;height:17px;margin:2px}.bar{position:absolute;height:100%}.axis{display:flex;justify-content:space-between;margin-left:95px;color:#52647a}</style><h1>CELLO Schedule Validation</h1><p>Java simulation. Feasible candidates meet all vehicle due dates. Lower CV means more even utilization. Gantt colors: blue work, orange setup, red blocking, purple AGV assignment including return. Queue intervals are retained in JSON.</p>']
for scenario,result in summary.items():
    cols = list(result['roles'])
    parts.append(f"<h2>{scenario}</h2><p>{result['feasible']} / {result['count']} feasible. Nondominated candidate IDs: {result['front']}</p><table><tr><th>KPI</th>"+''.join(f'<th>{labels[r]}</th>' for r in cols)+'</tr>')
    parts.append('<tr><th>Candidate ID</th>'+''.join(f"<td>{result['roles'][r]['id'] if result['roles'][r] else '-'}</td>" for r in cols)+'</tr>')
    for key in keys:
        parts.append(f"<tr><th>{key} {units.get(key, str())}</th>"+''.join(f"<td>{value[key]:.3f}</td>" if (value:=result['roles'][r]) and value[key] is not None else '<td>-</td>' for r in cols)+'</tr>')
    parts.append('</table>')
    runs = {role:json.loads((root/scenario/f'{role}.json').read_text(encoding='utf-8')) for role in cols if result['roles'][role]}
    horizon = max(span[4] for run in runs.values() for span in run['spans'])
    for role,run in runs.items():
        parts.append(f"<details><summary>{labels[role]} production schedule</summary><div class=axis><span>0 h</span><span>{horizon/7200:.1f} h</span><span>{horizon/3600:.1f} h</span></div>")
        for resource in sorted({span[0] for span in run['spans']}):
            parts.append(f'<div class=row><span>{html.escape(resource)}</span><div class=track>')
            for name,kind,vehicle,a,b in run['spans']:
                colors = {'setup':'#e58a24','vehicle.cellIn':'#377add','vehicle.blockStart':'#d94752','assigned':'#8557bf'}
                if name==resource and kind in colors and b>a:
                    title = html.escape(f'{kind} {vehicle or ""} {a/3600:.2f}-{b/3600:.2f} h',quote=True)
                    parts.append(f'<span class=bar title="{title}" style="left:{100*a/horizon:.4f}%;width:{100*(b-a)/horizon:.4f}%;background:{colors[kind]}"></span>')
            parts.append('</div></div>')
        parts.append('</details>')
(root/'report.html').write_text(''.join(parts),encoding='utf-8')
