"""v0.5 최적성 실험용 소규모 시나리오: v2_due50·v2_mixed8·v2_group10의 앞 N대(6~30)만 남긴다. 배치(layout)는 원본 그대로.
납기는 원본 값이라 소규모에서는 대부분 여유가 크다(지연 목적 실험에는 맞지 않음).
사용: python -I scripts/make_opt_study.py [출력 폴더(기본 testdata_opt)]"""
import json
import os
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PLAN = os.path.dirname(HERE)
SRC = os.path.join(PLAN, '..', '..', '..', 'UNREAL', 'TestData')
out = os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else os.path.join(PLAN, 'testdata_opt')
for base in ('v2_due50', 'v2_mixed8', 'v2_group10'):
    w = json.load(open(os.path.join(SRC, base, 'workorder.json'), encoding='utf-8'))
    for n in (6, 8, 10, 12, 16, 20, 30):
        d = os.path.join(out, f'{base}_n{n}')
        os.makedirs(d, exist_ok=True)
        shutil.copy(os.path.join(SRC, base, 'layout.json'), d)
        w2 = dict(w)
        w2['vehicles'] = w['vehicles'][:n]
        with open(os.path.join(d, 'workorder.json'), 'w', encoding='utf-8') as f:
            json.dump(w2, f, ensure_ascii=False)
print('만든 폴더:', out)
