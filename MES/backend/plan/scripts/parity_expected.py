"""ExportPlans 출력 폴더에서 정합 기대값 표를 만든다. 사례별 KPI와 사건 파일(plan_<tag>.json) SHA-256.
Unreal 쪽은 같은 사례를 돌려 KPI를 맞추고, 자기 환경에서 ExportPlans를 다시 돌렸을 때 해시가 같은지로 Java 입력이 같은 버전인지 확인한다.
사용: python -I scripts/parity_expected.py <ExportPlans 출력 폴더> <사례 JSON> <출력 txt>
"""
import hashlib
import json
import os
import sys

out_dir, cases_file, target = sys.argv[1:4]
cases = json.load(open(cases_file, encoding='utf-8'))['cases']
lines = ['# ' + os.path.basename(cases_file) + ' 기대값. Java ExportPlans 출력에서 만든 값이며 독립된 정답이 아니다.',
         '# 사례|전 차량|완료|완료시간(s)|지연대수|총지연(s)|총셋업(s)|셋업횟수|사건 수|사건 파일 SHA-256']
for c in cases:
    tag = c['tag']
    k = json.load(open(os.path.join(out_dir, tag + '.kpi.json'), encoding='utf-8'))
    raw = open(os.path.join(out_dir, 'plan_' + tag + '.json'), 'rb').read()
    events = json.loads(raw.decode('utf-8'))
    n = len(events['events']) if isinstance(events, dict) and 'events' in events else len(events)
    lines.append('|'.join([tag, str(k['vehicles']), str(k['completed']), '%.0f' % k['makespanSec'], str(k['lateCount']),
                           '%.0f' % k['totalTardinessSec'], '%.0f' % k['setupTotalSec'], str(k['setupCount']), str(n),
                           hashlib.sha256(raw).hexdigest()]))
open(target, 'w', encoding='utf-8', newline='\n').write('\n'.join(lines) + '\n')
print(len(cases), '사례 →', target)
