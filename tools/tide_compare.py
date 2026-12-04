import json, subprocess, sys, datetime as dt, math
sys.path.insert(0, "tools")
import tide_ref
g = json.load(open("build/places_gauges.json"))
pick = sys.argv[1:] or ["NEW YORK", "SAINT MALO", "PORT KLANG", "JAKARTA", "ANCHORAGE", "TOKYO", "AUCKLAND", "HONOLULU", "SINGAPORE", "DARWIN"]
J2000 = dt.datetime(2000, 1, 1, 12, tzinfo=dt.timezone.utc)
for gg in g:
    if gg["place"] not in pick: continue
    out = subprocess.run(["node", "/home/claude/ext/tz/neaps_ref.mjs", gg["path"], "2026-12-03T00:00:00Z", "72",
                          ",".join(tide_ref.CONST)], capture_output=True, text=True, cwd="/home/claude/ext/tz")
    tl = json.loads(out.stdout)
    hc = {k: tuple(v) for k, v in gg["hc"].items()}
    errs = []
    for t, lvl in tl:
        tt = dt.datetime.fromisoformat(t.replace("Z", "+00:00"))
        ours = tide_ref.height(hc, (tt - J2000).total_seconds() / 86400)
        errs.append(ours - lvl)
    rng = max(l for _, l in tl) - min(l for _, l in tl)
    rms = math.sqrt(sum(e * e for e in errs) / len(errs))
    print(f"{gg['place']:14s} range {rng:5.2f} m  rms diff {rms*100:5.1f} cm  max {max(abs(e) for e in errs)*100:5.1f} cm")
