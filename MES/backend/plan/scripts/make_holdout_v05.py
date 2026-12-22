"""v0.5 최종 독립 검증용 시나리오(k1~k8) 생성. h1~h8(v0.4 최종 검증, 2026-12-22 소진)과 같은 생성기·같은 공장 배치·같은 구성에
새 시드(601~608)를 쓴다. v0.5 규칙을 하나라도 바꾸기 전에 만들어 고정했다. 규칙 개발·파라미터 탐색·정합 시험·디버깅에는 쓰지 않는다. 채택할 전략 버전과 파라미터가 정해지고
(v0.4라면 Unreal 정합까지 끝난 뒤) 팀이 최종 확인으로 실행하기로 정했을 때만 한 번 실행한다. 탐색 도구(Tune, TuneV04)와
정합 도구(ExportPlans, Unreal CELLO.Sim.Strategy)는 이 폴더를 찾지 않는다.

사용: python -I scripts/make_holdout_v05.py [출력 폴더(기본 testdata_holdout_v05)]"""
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
    'k1_group3': (v2.SHARE8, 3, 601, 60, 0.5),
    'k2_verify3': (v2.SHARE3, 3, 602, 60, 0.25),
    'k3_group2_tight': (v2.SHARE8, 2, 603, 60, 0.7),
    'k4_mixed': (v2.SHARE8, 1, 604, 60, 0.4),
    'k5_hev': (SHARE_HEV, 3, 605, 60, 0.5),
    'k6_vol80': (v2.SHARE8, 3, 606, 80, 0.5),
    'k7_group5_tight': (v2.SHARE8, 5, 607, 60, 0.6),
    'k8_ev_vol70': (SHARE_EV, 2, 608, 70, 0.45),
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
    out = os.path.abspath(args[0]) if args else os.path.join(PLAN, 'testdata_holdout_v05')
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
