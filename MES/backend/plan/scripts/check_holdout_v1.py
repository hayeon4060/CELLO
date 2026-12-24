"""독립 Holdout의 데이터 품질 확인. 생성 직후, 평가 대상 알고리즘을 돌리기 전에 한 번 쓴다.

  python3 scripts/check_holdout_v1.py <Holdout 폴더> <컴파일한 엔진과 OrdersProbe 폴더> [소진된 Holdout 폴더]

합격선은 results/orders-v1/protocol.md의 것을 그대로 쓴다. 실행하는 전략은 FIFO와 v0.5의 다섯 전략뿐이고, 주문서별 성능 값은 출력하지 않는다.
불합격이어도 다른 SHA로 다시 만들지 않는다. 결과를 그대로 적고 사용자에게 보고한다."""
import collections
import glob
import itertools
import json
import os
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import check_orders_v1 as c   # noqa: E402

gen, old = c.gen, c.old


def main():
    root, classes, spent = sys.argv[1], sys.argv[2], sys.argv[3] if len(sys.argv) > 3 else None
    layout = old.load(gen.base.LAYOUT)
    dirs = sorted(glob.glob(os.path.join(root, 'holdout', '*')))
    name = os.path.basename
    spec = {name(d): old.load(os.path.join(d, 'spec.json')) for d in dirs}
    work = {name(d): old.load(os.path.join(d, 'workorder.json')) for d in dirs}
    ords = {k: c.orders_of(w) for k, w in work.items()}
    size = {k: len(w['vehicles']) for k, w in work.items()}
    factor = [k for k in spec if spec[k]['levels']['mix'] != 'external']
    bad = []

    def check(item, value, limit, ok):
        bad.extend([] if ok else [item])
        print('합격' if ok else '미달', item, value, f'(합격선 {limit})', sep=' | ')

    with tempfile.TemporaryDirectory() as tmp:
        events = os.path.join(tmp, 'events')
        os.makedirs(events)
        res = c.probe(classes, dirs, c.ALL, events, tmp, 'h')
        inst = c.export(classes, dirs, tmp)
        wrong = 0
        for k in spec:
            for s in ('FIFO', 'MAKESPAN'):
                v = c.verify(inst[k], old.load(os.path.join(events, f'{k}.{s}.json'))['events'])
                wrong += bool(v['errors']) or abs(v['makespan'] - res[k, s]['makespanSec']) > .5
    check('주문서 수', len(spec), '60', len(spec) == 60)
    errors = sum(bool(old.input_errors(work[k], layout)) for k in spec)
    check('입력 오류', errors, '0', errors == 0)
    n = sum(r['violations'] > 0 or not r['finished'] or r['completed'] != r['vehicles'] for (_, s), r in res.items() if s in ('FIFO', 'MAKESPAN'))
    check('제약 위반이나 미완료', n, '0', n == 0)
    check('독립 시간 검사기 오류', wrong, '0', wrong == 0)
    few, big = min(map(len, ords.values())), max(max(o['qty'] for o in ords[k]) / size[k] for k in spec)
    check('가장 적은 주문 건수', few, '10 이상', few >= 10)
    check('가장 큰 주문 비중', round(big, 4), '0.1 이하', big <= .1)
    lv = [spec[k]['levels'] for k in factor]
    need, pc = gen.feasible_pairs(), gen.pair_counts(lv)
    done = sum(pc[p] >= 1 for p in need)
    check('두 조건 조합', f'{done}/{len(need)}', '전부', done == len(need) and all(map(gen.allowed, lv)))
    for f in gen.FACTORS:
        if f != 'size':
            cnt = collections.Counter(x[f] for x in lv)
            lim = 2 if f in ('relation', 'batch') else 1.5
            check(f'{f} 수준별 수의 차이', round(max(cnt.values()) / min(cnt.values()), 2), f'{lim} 이하', max(cnt.values()) <= lim * min(cnt.values()))
    linked = [k for k in factor if spec[k]['levels']['relation'] == 'associated']
    free = [k for k in factor if k not in linked]
    seen = sum(gen.association(ords[k], 1000, 7)[1] < .05 for k in linked)
    check('연관 주문서 중 우연과 구별됨', f'{seen}/{len(linked)}', '전부', seen == len(linked))
    false = sum(gen.association(ords[k], 1000, 7)[1] < .05 for k in free)
    check('독립 주문서 중 우연 확률 5% 미만', false, '4 이하', false <= 4)
    proven = sum(c.due_impossible(ords[k], layout) for k in spec)
    check('준수 불가가 증명된 주문서', proven, '0', proven == 0)
    calm = [k for k in spec if spec[k]['levels']['due'] == 'loose']
    ok = sum(any(res[k, s]['lateCount'] == 0 for s in c.ALL.split(',')) for k in calm)
    check('여유 납기 중 준수 가능', f'{ok}/{len(calm)}', '80% 이상', ok >= .8 * len(calm))
    idle = sum(res[k, 'FIFO']['lateCount'] == 0 for k in calm)
    check('여유 납기 중 FIFO로도 늦지 않음', idle, '절반 이하', idle <= len(calm) // 2)
    roots = [os.path.join(gen.PLAN, 'testdata*')] + ([spent] if spent else [])
    before = [old.load(p) for p in itertools.chain(*(glob.glob(os.path.join(r, '**', 'workorder.json'), recursive=True) for r in roots))
              if not os.path.abspath(p).startswith(os.path.abspath(root))]
    sig = {k: old.signature(work[k]) for k in spec}
    seen_sig = {old.signature(w) for w in before}
    same = len(sig) - len(set(sig.values())) + sum(v in seen_sig for v in sig.values())
    check(f'서로 또는 기존 {len(before)}개와 같은 주문서', same, '0', same == 0)
    pool = [old.shares(w) for w in before if len(w['vehicles']) >= 30]
    mine = {k: old.shares(work[k]) for k in spec if size[k] >= 30}
    worst = max(old.overlap(v, x) for k, v in mine.items() for x in pool + [y for j, y in mine.items() if j != k])
    check('구성 유사도 최댓값', round(worst, 4), '0.9 이하', worst <= .9)
    print('불합격' if bad else '합격', *bad)
    sys.exit(bool(bad))


if __name__ == '__main__':
    main()
