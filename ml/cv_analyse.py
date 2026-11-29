import sys, os, numpy as np, collections
CV = sys.argv[1] if len(sys.argv) > 1 else "cv_out"   # folder with windows.npz and oof_s*.npz
FALL = ("FALL", "THROW", "BIKETIP"); INDOOR = ("CHAIR-DROP", "LIE-DOWN", "SIT", "SIT-STAND")
d = np.load(os.path.join(CV, "windows.npz"), allow_pickle=False)
y, fidx, start = d["y"].astype(int), d["file_idx"], d["start"]
acts = list(d["activities"]); nf = len(acts)
isfall = np.array([a.startswith(FALL) for a in acts]); indoor = np.array([a in INDOOR for a in acts])
order = {f: np.argsort(start[fidx == f]) for f in range(nf)}
widx = {f: np.where(fidx == f)[0][order[f]] for f in range(nf)}
seeds = [0, 1, 2]
oofs = {s: np.load(os.path.join(CV, f"oof_s{s}.npz")) for s in seeds}
cfgs = [k for k in oofs[0].files if k != "fold"]
THS = [round(t, 2) for t in np.arange(0.3, 0.96, 0.05)]

def alerts(p, f, th, k):
    ix = widx[f]; ev = 0; run = 0; prev = None
    for j in ix:
        hit = p[j] >= th
        if hit and prev is not None and prev[1] and start[j] - prev[0] == 100: run += 1
        else: run = 1 if hit else 0
        if run == k: ev += 1
        prev = (start[j], hit)
    return ev

def evaluate(cfg, th, k):
    rows = []
    for s in seeds:
        p = oofs[s][cfg]
        caught = tot = 0; fa_s = fa_a = 0; win_s = win_a = 0
        tp = fp = fn = 0
        for f in range(nf):
            ev = alerts(p, f, th, k); n = len(widx[f])
            if isfall[f]:
                tot += 1; caught += int(ev > 0)
            else:
                fa_a += ev; win_a += n
                if not indoor[f]: fa_s += ev; win_s += n
        rows.append((caught / tot, fa_s / (win_s / 3600), fa_a / (win_a / 3600)))
    r = np.array(rows)
    return r.mean(0), r.std(0)

print("baseline recipe (all, cap 20, th 0.5, k=1):")
(m, sd) = evaluate("all_20", 0.5, 1)
print(f"  recall {m[0]:.3f}  FA/h scope {m[1]:.0f}  FA/h all {m[2]:.0f}")
results = []
for cfg in cfgs:
    for th in THS:
        for k in (1, 2):
            m, sd = evaluate(cfg, th, k)
            results.append((cfg, th, k, m[0], m[1], m[2], sd[0], sd[1]))
import pickle; pickle.dump(results, open(os.path.join(CV, "results.pkl"), "wb"))
for floor in (0.80, 0.85, 0.90):
    c = [r for r in results if r[3] >= floor]
    c.sort(key=lambda r: r[4])
    print(f"\nlowest scope false alarms with recall >= {floor:.0%}:")
    for r in c[:6]:
        print(f"  {r[0]:10s} th {r[1]:.2f} k {r[2]}  recall {r[3]:.3f} (sd {r[6]:.3f})  FA/h scope {r[4]:.0f} (sd {r[7]:.0f})  FA/h all {r[5]:.0f}")
