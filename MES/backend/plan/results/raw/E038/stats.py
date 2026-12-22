import csv,sys,statistics as S,math
rows=[r for f in sys.argv[1:] for r in csv.DictReader(open(f))]
print('n',len(rows)); 
for k in [k for k in rows[0] if k.endswith('_ms') and k!='request_epoch_ms']:
    v=sorted(float(r[k]) for r in rows if r[k]); q=lambda p:v[math.ceil(p*len(v))-1]
    print(f"{k:20} n={len(v)} miss={len(rows)-len(v)} mean={S.mean(v):.0f} med={S.median(v):.0f} p95={q(.95):.0f} max={v[-1]:.0f} min={v[0]:.0f}")
