"""v0.4 미사용 시나리오(g1~g8) 생성. v0.3 미사용(f1~f6, 시드 301~306)과 같은 생성기(UNREAL/TestData/v2_tools.py)·같은 공장 배치에
새 시드(401~408)를 쓴다. v0.4 규칙·파라미터를 정하기 전에 만들고, 확정할 때까지 실행하지 않는다.

사용: python -I scripts/make_v04_unseen.py [출력 폴더(기본 testdata_v04_unseen)] [--check-f1]
  --check-f1 : 같은 방법으로 f1_group3(시드 301)을 다시 만들어 저장된 파일과 내용(JSON)이 같은지(줄바꿈은 git 설정에 따라 다를 수 있어 보지 않는다) 확인한다.
"""
import importlib.util
import json
import os
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PLAN = os.path.dirname(HERE)
TOOLS = os.path.join(PLAN, '..', '..', '..', 'UNREAL', 'TestData', 'v2_tools.py')
spec = importlib.util.spec_from_file_location('v2_tools', TOOLS)
v2 = importlib.util.module_from_spec(spec)
spec.loader.exec_module(v2)

SHARE_HEV = [30, 6, 6, 20, 14, 3, 17, 4]   # v2_hev8과 같은 비중(HEV 약 70%)
SHARE_EV = [8, 25, 22, 5, 3, 15, 5, 17]    # v2_ev8과 같은 비중(EV 약 70%)
RULES = ['noSetup', 'shortestWait', 'nearest']

# 이름: (차종 비중, 주문당 대수, 시드, 총 대수, D1 납기 비율)
G = {
    'g1_group3': (v2.SHARE8, 3, 401, 60, 0.5),
    'g2_verify3': (v2.SHARE3, 3, 402, 60, 0.25),
    'g3_group2_tight': (v2.SHARE8, 2, 403, 60, 0.7),
    'g4_mixed': (v2.SHARE8, 1, 404, 60, 0.4),
    'g5_hev': (SHARE_HEV, 3, 405, 60, 0.5),
    'g6_vol80': (v2.SHARE8, 3, 406, 80, 0.5),
    'g7_group5_tight': (v2.SHARE8, 5, 407, 60, 0.6),
    'g8_ev_vol70': (SHARE_EV, 2, 408, 70, 0.45),
}


def make(name, share, group, seed, total, d1, out_dir):
    d = os.path.join(out_dir, name)
    os.makedirs(d, exist_ok=True)
    shutil.copy(os.path.join(os.path.dirname(TOOLS), 'mixmap', 'layout.json'), d)
    orders = v2.add_due(v2.make_orders(share, group, seed, total), d1, seed)
    v2.dump(os.path.join(d, 'workorder.json'), v2.workorder(name, v2.vehicles_from(orders), RULES, agv=12, buffer=3))
    return d


def main():
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    out = os.path.abspath(args[0]) if args else os.path.join(PLAN, 'testdata_v04_unseen')
    if '--check-f1' in sys.argv:
        tmp = os.path.join(out, '_check')
        d = make('f1_group3', v2.SHARE8, 3, 301, 60, 0.5, tmp)
        same = all(json.load(open(os.path.join(d, f), encoding='utf-8')) == json.load(open(os.path.join(PLAN, 'testdata_final', 'f1_group3', f), encoding='utf-8'))
                   for f in ('workorder.json', 'layout.json'))
        shutil.rmtree(tmp)
        print('f1_group3 재생성 일치:', same)
        if not same:
            sys.exit(1)
        return
    for name, p in G.items():
        make(name, *p, out)
    print('만든 시나리오:', ', '.join(G))


if __name__ == '__main__':
    main()
