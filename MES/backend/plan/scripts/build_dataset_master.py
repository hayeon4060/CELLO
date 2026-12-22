#!/usr/bin/env python3
"""results/dataset_master.csv를 만든다. 한 행 = 주문 시나리오 하나. 표준 라이브러리만 쓴다.

  python3 scripts/build_dataset_master.py            # 다시 만든다
  python3 scripts/build_dataset_master.py --check    # 저장된 표가 지금 파일·사용 이력과 같은지 본다
  python3 scripts/build_dataset_master.py --summary  # 진단 요약을 출력한다
  --root <폴더>  저장소의 다른 체크아웃을 읽는다(이 브랜치에 없는 common_60은 main 체크아웃이 필요하다)

모든 주문은 합성이다. 열의 뜻은 results/dataset_schema.json에 있다. 시나리오를 새로 만들면 다시 실행한다."""
import argparse, collections, csv, datetime, hashlib, io, json, os, re, sys

PLAN = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REPO = os.path.abspath(os.path.join(PLAN, '..', '..', '..'))
RES = os.path.join(PLAN, 'results')
P = 'MES/backend/plan/'
FOLDERS = ['UNREAL/TestData'] + [P + d for d in ('testdata_unseen', 'testdata_final', 'testdata_v04_unseen', 'testdata_holdout', 'testdata_holdout_v05',
                                                'testdata_opt', 'testdata_capacity', 'testdata_v06/development', 'testdata_v06/validation', 'testdata_v06/stress', 'testdata_v06/holdout')]
COMMON = 'UNREAL/TestData/common_60'
V2 = {'v2_verify3': 101, 'v2_base8': 102, 'v2_mixed8': 103, 'v2_group5': 104, 'v2_group10': 105, 'v2_hev8': 106, 'v2_ev8': 107, 'v2_due': 102}
COLS = ['dataset_id', 'split', 'usage_status', 'path', 'vehicle_count', 'order_count', 'batch_mean', 'batch_max', 'model_count', 'model_mix', 'hev_pct',
        'opt_adas_pct', 'opt_sunroof_pct', 'opt_seat_pct', 'distinct_specs', 'due_values', 'due_first_h', 'due_last_h', 'no_due_vehicles', 'due_pressure',
        'cells', 'mrg_work_h_per_cell', 'bottleneck', 'second_load_ratio', 'generator', 'generation_seed', 'order_group', 'mix_group', 'input_hash', 'used_in', 'note']


def seed_of(name, spec):
    if spec: return spec['seed'], P + 'scripts/make_dataset_v06.py'
    m = re.match(r'([ghk])(\d)_', name)
    if m: return {'g': 400, 'h': 500, 'k': 600}[m[1]] + int(m[2]), P + {'g': 'scripts/make_v04_unseen.py', 'h': 'scripts/make_holdout.py', 'k': 'scripts/make_holdout_v05.py'}[m[1]]
    if name == 'cap_base8_due16h': return 102, 'UNREAL/TestData/v2_base8에 납기만 모두 시작 후 16시간으로 추가'
    if name == 'cap_day100_due50': return '', 'UNREAL/TestData/day100에 v2_due50의 납기 규칙(add_due 0.5, 시드 102) 적용'
    if name == 'common_60': return 102, 'UNREAL/TestData/v2_due50에서 날짜만 +7일'
    for k in sorted(V2, key=len, reverse=True):
        if name.startswith(k):
            return V2[k], (P + 'scripts/make_opt_study.py (앞 N대)' if re.search(r'_n\d+$', name) else 'UNREAL/TestData/v2_tools.py')
    if re.match(r'f\d_', name): return 300 + int(name[1]), 'v2_tools.py 방식(전용 스크립트 없음)'
    if re.match(r'u\d_', name): return '', 'v2_tools.py 방식(전용 스크립트·시드 기록 없음)'
    if name == 'day100' or name.startswith(('sample_', 'compare_')): return '', '초기 100대 샘플(Confluence 3145732에서 폐기)'
    return '', '손으로 만든 시험용'


def read(root, rel):
    d = os.path.join(root, rel)
    w = json.load(open(os.path.join(d, 'workorder.json'), encoding='utf-8'))
    lp = os.path.join(d, 'layout.json')
    L = json.load(open(lp, encoding='utf-8')) if os.path.exists(lp) else None
    h = hashlib.sha256()
    for f in ('workorder.json', 'layout.json'):
        if os.path.exists(os.path.join(d, f)): h.update(open(os.path.join(d, f), 'rb').read().replace(b'\r\n', b'\n'))
    sp = os.path.join(d, 'spec.json')
    return w, L, h.hexdigest()[:16], json.load(open(sp, encoding='utf-8')) if os.path.exists(sp) else None


def row(root, rel, used):
    w, L, h, spec = read(root, rel); name = os.path.basename(rel); V = w['vehicles']; n = len(V)
    start = datetime.datetime.fromisoformat(w['startAt']) if 'startAt' in w else None
    due = [(datetime.datetime.fromisoformat(v['dueAt']) - start).total_seconds() / 3600 if v.get('dueAt') else None for v in V]
    M = (L or {}).get('models'); cells = collections.Counter(c['type'] for c in L['cells']) if L else {}
    def work(v, t):
        if v.get('stdSec'): return v['stdSec'].get(t, 0) / 3600
        return (M[v['model']]['workMin'].get(t, 0) + sum(L.get('optionAddMin', {}).get(o, {}).get(t, 0) for o in v.get('options', []))) / 60
    r = dict.fromkeys(COLS, ''); mod = collections.Counter(v.get('model') for v in V); opts = [tuple(sorted(v.get('options', []))) for v in V]
    r.update(dataset_id=name, path=rel, vehicle_count=n, model_count=len(mod), input_hash=h, cells=len(L['cells']) if L else '',
             model_mix=' '.join(f'{k}{c}' for k, c in sorted(mod.items(), key=str)), distinct_specs=len({(v.get('model'), o) for v, o in zip(V, opts)}),
             **{f'opt_{o.lower()}_pct': round(100 * sum(o in x for x in opts) / n) for o in ('ADAS', 'SUNROOF', 'SEAT')})
    if all(v.get('orderId') for v in V):
        b = collections.Counter(v['orderId'] for v in V); r.update(order_count=len(b), batch_mean=round(n / len(b), 2), batch_max=max(b.values()))
    dv = sorted({d for d in due if d is not None})
    r['no_due_vehicles'] = sum(d is None for d in due)
    if dv: r.update(due_values=len(dv), due_first_h=round(dv[0], 2), due_last_h=round(dv[-1], 2))
    if M:
        r['hev_pct'] = round(100 * sum(M[v['model']]['powertrain'] == 'HEV' for v in V) / n)
        load = {t: sum(work(v, t) for v in V) / c for t, c in cells.items()}
        top = sorted(load, key=load.get, reverse=True)
        r.update(bottleneck=top[0], second_load_ratio=round(load[top[1]] / load[top[0]], 2) if len(top) > 1 and load[top[0]] else '', mrg_work_h_per_cell=round(load.get('MRG', 0), 2))
        if dv and cells.get('MRG'):   # 납기 d까지 끝내야 하는 병목 작업 ÷ 쓸 수 있는 시간(앞뒤 공정 2시간 제외)의 최댓값
            r['due_pressure'] = round(max(sum(work(v, 'MRG') for v, x in zip(V, due) if x is not None and x <= d) / cells['MRG'] / max(d - 2, .01) for d in dv), 2)
    r['generation_seed'], r['generator'] = seed_of(name, spec)
    key = lambda x: hashlib.sha256(repr(x).encode()).hexdigest()[:8]
    r['order_group'] = 'O' + key(sorted((str(v.get('model')), o, d if d is not None else -1) for v, o, d in zip(V, opts, due)))
    r['mix_group'] = 'M' + key(sorted(mod.items(), key=str))
    u = used.get(name, {})
    r['used_in'] = ' '.join(f'{e}:{"/".join(sorted(s))}' for e, s in sorted(u.items()))
    new = re.search(r'testdata_v06/(\w+)/', rel)
    if new: r.update(split=new[1], usage_status='사용함' if u else '미사용')
    elif name[0] in 'hk' and '_' in name and name[1].isdigit(): r.update(split='development', usage_status='최종 검증에 사용해 소진', note='새 holdout으로 쓰지 않는다. 재실행 금지')
    elif n < 10 and not re.search(r'_n\d+$', name) or n == 24 or n == 2: r.update(split='development', usage_status='사용함' if u else '단위 시험용')
    else: r.update(split='development', usage_status='사용함' if u else '실험 표에 없음')
    if re.search(r'_n\d+$', name) and 'testdata_opt' in rel: r['note'] = '원본의 앞 N대. 같은 원본끼리는 서로 포함 관계라 독립이 아니다'
    if rel == COMMON: r['note'] = '팀 공통 60대 주문서. main에만 있다. v2_due50과 납기 간격까지 같다'
    return r


def build(root):
    used = collections.defaultdict(lambda: collections.defaultdict(set))
    for x in csv.DictReader(open(os.path.join(RES, 'experiment_master.csv'), encoding='utf-8')): used[x['scenario_id']][x['experiment_id']].add(x['dataset_split'])
    out = []
    for f in FOLDERS:
        base = os.path.join(root, f)
        for name in sorted(os.listdir(base)) if os.path.isdir(base) else []:
            if os.path.exists(os.path.join(base, name, 'workorder.json')) and f'{f}/{name}' != COMMON: out.append(row(root, f'{f}/{name}', used))
    return out, used


def text(rows):
    b = io.StringIO(); w = csv.DictWriter(b, COLS, lineterminator='\n'); w.writeheader(); w.writerows(rows); return b.getvalue()


def summary(rows):
    old = [r for r in rows if 'testdata_v06' not in r['path']]; big = [r for r in old if r['vehicle_count'] >= 60]
    c = lambda k, rs: len({r[k] for r in rs})
    print(f"기존 {len(old)}개 폴더: 차량 구성이 다른 주문 {c('order_group', old)}개, 차종 구성 {c('mix_group', old)}개")
    print(f"60대 이상 {len(big)}개: 주문 {c('order_group', big)}개, 차종 구성 {c('mix_group', big)}개, 병목 {collections.Counter(r['bottleneck'] for r in big)}")
    for s in ('development', 'validation', 'stress', 'holdout'):
        new = [r for r in rows if f'testdata_v06/{s}/' in r['path']]
        if new: print(f"v0.6 {s} {len(new)}개: 주문 {c('order_group', new)}개, 차종 구성 {c('mix_group', new)}개, 규모 {sorted(collections.Counter(r['vehicle_count'] for r in new).items())}, 병목 {dict(collections.Counter(r['bottleneck'] for r in new))}")


def main():
    a = argparse.ArgumentParser(); a.add_argument('--root', default=REPO); a.add_argument('--main-root', help='common_60을 읽을 main 체크아웃')
    a.add_argument('--check', action='store_true'); a.add_argument('--summary', action='store_true'); a = a.parse_args()
    out = os.path.join(RES, 'dataset_master.csv'); rows, used = build(a.root)
    saved = list(csv.DictReader(open(out, encoding='utf-8'))) if os.path.exists(out) else []
    if a.main_root: rows.append(row(a.main_root, COMMON, used))
    else: rows += [dict(r, vehicle_count=int(r['vehicle_count'])) for r in saved if r['path'] == COMMON]   # 이 브랜치에 파일이 없어 저장된 행을 둔다
    if a.summary: summary(rows)
    elif a.check:
        same = text(rows) == open(out, encoding='utf-8', newline='').read(); print(f'{len(rows)}행', '일치' if same else '다름: 다시 만들어야 한다'); sys.exit(not same)
    else:
        open(out, 'w', encoding='utf-8', newline='').write(text(rows)); print(f'{len(rows)}행 기록')


if __name__ == '__main__':
    main()
