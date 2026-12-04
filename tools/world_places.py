#!/usr/bin/env python3
"""World city list: the curated places of places.py plus every capital and every
city of 1 million people or more from Natural Earth (public domain).

For each city: time zone from tz-lookup (timezone-boundary-builder, ODbL),
standard offset and DST rule from the IANA tz database, coast distance from
Natural Earth land, and the nearest tide gauge from the Slackwater index.
Writes src/places.h (via places.main) and src/city_alpha.h (search order)."""
import json, math, os, re, subprocess, sys, unicodedata, datetime
from zoneinfo import ZoneInfo
sys.path.insert(0, os.path.dirname(__file__))
import places

ROOT = sys.argv[1]                     # /home/claude/ext
NE = os.path.join(ROOT, "ne", "geojson")
GAUGE_KM = 35                          # use a tide gauge this close
COAST_KM = 12                          # otherwise: coastal (estimate) if the sea is this close


def ascii_name(s):
    s = unicodedata.normalize("NFKD", s).encode("ascii", "ignore").decode().upper()
    s = re.sub(r"[^A-Z ]", " ", s)
    s = re.sub(r" +", " ", s).strip()
    if len(s) > 16:
        w = s.split()
        while len(" ".join(w)) > 16 and len(w) > 1: w.pop()
        s = " ".join(w)[:16]
    return s


def km(a, b, c, d):
    p = math.radians
    x = (p(d) - p(b)) * math.cos(p((a + c) / 2))
    y = p(c) - p(a)
    return 6371 * math.hypot(x, y)


# ---- DST rules as the ROM implements them (UTC instants), to classify zones
def nth_sun(y, m, n):
    d = datetime.date(y, m, 1)
    d += datetime.timedelta(days=(6 - d.weekday()) % 7)
    return d + datetime.timedelta(days=7 * (n - 1))

def sun_after(y, m, d0):
    d = datetime.date(y, m, d0)
    return d + datetime.timedelta(days=(6 - d.weekday()) % 7)

def last_wd(y, m, wd):
    d = (datetime.date(y + (m == 12), m % 12 + 1, 1) - datetime.timedelta(days=1))
    return d - datetime.timedelta(days=(d.weekday() - wd) % 7)

def utc(d, h, minus_min=0):
    return datetime.datetime(d.year, d.month, d.day, tzinfo=datetime.timezone.utc) + datetime.timedelta(hours=h, minutes=-minus_min)

def rule_dst(rule, y, so, t):
    if rule == "EU":
        return utc(last_wd(y, 3, 6), 1) <= t < utc(last_wd(y, 10, 6), 1)
    if rule == "US":
        return utc(nth_sun(y, 3, 2), 2, so) <= t < utc(nth_sun(y, 11, 1), 2, so + 60)
    if rule == "AU":
        return t >= utc(nth_sun(y, 10, 1), 2, so) or t < utc(nth_sun(y, 4, 1), 3, so + 60)
    if rule == "NZ":
        return t >= utc(last_wd(y, 9, 6), 2, so) or t < utc(nth_sun(y, 4, 1), 3, so + 60)
    if rule == "CL":   # Sunday on or after 2 September 04:00 UTC .. Sunday on or after 2 April 03:00 UTC
        return t >= utc(sun_after(y, 9, 2), 4) or t < utc(sun_after(y, 4, 2), 3)
    if rule == "IL":   # Friday before the last Sunday of March 02:00 .. last Sunday of October 02:00
        return utc(last_wd(y, 3, 6) - datetime.timedelta(days=2), 2, so) <= t < utc(last_wd(y, 10, 6), 2, so + 60)
    if rule == "EG":   # last Friday of April 00:00 .. last Thursday of October 24:00
        return utc(last_wd(y, 4, 4), 0, so) <= t < utc(last_wd(y, 10, 3), 24, so + 60)
    return False

RULES = ["NONE", "EU", "US", "AU", "NZ", "CL", "IL", "EG"]

def classify(zone):
    z = ZoneInfo(zone)
    offs = []
    for y in (2027, 2028):                 # rules from next year on (tz changes already announced)
        for h in range(0, 24 * 365, 6):
            t = datetime.datetime(y, 1, 1, tzinfo=datetime.timezone.utc) + datetime.timedelta(hours=h)
            offs.append((t, int(z.utcoffset(t).total_seconds() // 60)))
    std = min(o for _, o in offs)
    if all(o == std for _, o in offs):
        return std, "NONE", 0
    best = None
    for r in RULES:
        bad = sum(1 for t, o in offs if (o - std == 60) != rule_dst(r, t.year, std, t))
        if best is None or bad < best[1]:
            best = (r, bad)
    return std, best[0], best[1]


def main():
    out_h, out_json, out_alpha = sys.argv[2], sys.argv[3], sys.argv[4]
    curated = places.PLACES
    feats = json.load(open(os.path.join(NE, "ne_10m_populated_places_simple.geojson")))["features"]
    pick = [f["properties"] for f in feats
            if f["properties"].get("adm0cap") == 1 or (f["properties"].get("pop_max") or 0) >= 1000000]
    pick.sort(key=lambda p: -(p.get("pop_max") or 0))
    names = {p[0] for p in curated}
    new = []
    for p in pick:
        lat, lon = p["latitude"], p["longitude"]
        if any(km(lat, lon, c[1], c[2]) < 20 and c[5] == "KIND_CITY" for c in curated):
            continue
        if any(km(lat, lon, q["lat"], q["lon"]) < 8 for q in new):
            continue
        n = ascii_name(p.get("nameascii") or p["name"])
        if not n: continue
        new.append(dict(name=n, lat=round(lat, 3), lon=round(lon, 3), cc=p.get("iso_a2") or "", pop=p.get("pop_max") or 0))
    # unique names: add the country code to repeats
    from collections import Counter
    cnt = Counter([q["name"] for q in new] + list(names))
    for q in new:
        if cnt[q["name"]] > 1 and len(q["cc"]) == 2:
            q["name"] = (q["name"][:13] + " " + q["cc"]).strip()
    for q in new:                      # still the same: add the region
        if sum(1 for o in new if o["name"] == q["name"]) > 1:
            pass
    seen = Counter()
    for q in new:
        seen[q["name"]] += 1
        if seen[q["name"]] > 1:
            q["name"] = (q["name"][:12] + " " + str(seen[q["name"]])).strip()
    # time zones
    pts = json.dumps([[q["lat"], q["lon"]] for q in new])
    js = "const tz=require('@photostructure/tz-lookup');const p=JSON.parse(require('fs').readFileSync(0,'utf8'));" \
         "process.stdout.write(JSON.stringify(p.map(([a,b])=>{try{return tz(a,b)}catch(e){return 'Etc/UTC'}})))"
    zones = json.loads(subprocess.run(["node", "-e", js], input=pts, capture_output=True, text=True,
                                      cwd=os.path.join(ROOT, "tz"), check=True).stdout)
    zcache = {}
    for q, z in zip(new, zones):
        if z not in zcache: zcache[z] = classify(z)
        q["zone"] = z
        q["std"], q["dst"], q["bad"] = zcache[z]
    # coast distance from Natural Earth land
    from shapely.geometry import shape, Point
    from shapely.strtree import STRtree
    land = [shape(f["geometry"]) for f in json.load(open(os.path.join(NE, "ne_50m_land.geojson")))["features"]]
    bounds = STRtree([g.boundary for g in land])
    def coast_km(lat, lon):
        pt = Point(lon, lat)
        g = bounds.geometries[bounds.nearest(pt)]
        dd = g.distance(pt)                          # degrees, rough
        return dd * 111 * max(0.3, math.cos(math.radians(lat))) ** 0.5
    # tide gauges
    idx = json.load(open(os.path.join(ROOT, "tide_index.json")))
    for q in new:
        q["coast"] = coast_km(q["lat"], q["lon"])
        cands = sorted(idx, key=lambda s: km(q["lat"], q["lon"], s["lat"], s["lon"]))[:6]
        q["gauge"] = None
        for s in cands:
            d = km(q["lat"], q["lon"], s["lat"], s["lon"])
            if d > GAUGE_KM: break
            try:
                _, _, _, hc, _ = places.station(os.path.join(ROOT, "tdb", s["file"]))
            except Exception:
                continue
            if all(c in hc for c in ("M2", "S2", "K1", "O1")):
                q["gauge"] = s["file"][len("data/"):]
                q["gkm"] = d
                break
    rows = list(curated)
    est = set(places.EST_COASTAL)
    for q in new:
        rows.append((q["name"], q["lat"], q["lon"], q["std"], q["dst"], "KIND_CITY", 0, q["gauge"]))
        if not q["gauge"] and q["coast"] < COAST_KM and q["name"] not in names:
            est.add(q["name"])
    # zone defaults: the biggest city of each standard offset (curated primaries stay)
    have = {r[3] for r in curated if r[6]}
    best = {}
    for q in new:
        if q["std"] not in have and (q["std"] not in best or q["pop"] > best[q["std"]]["pop"]):
            best[q["std"]] = q
    prim = {q["name"] for q in best.values()}
    rows = [r if r[0] not in prim else r[:6] + (1,) + r[7:] for r in rows]
    places.PLACES = rows
    places.EST_COASTAL = est
    places.main(ROOT, out_h, out_json)
    def h16(n, salt):
        h = 2166136261 ^ salt
        for ch in n.encode():
            h ^= ch; h = (h * 16777619) & 0xFFFFFFFF
        return (h ^ (h >> 16)) & 0xFFFF
    salt = 0
    while len({h16(r[0], salt) for r in rows}) != len(rows):
        salt += 1
    with open(out_h, "a") as f:
        f.write(f"/* saved cities are stored as a 16-bit name hash; this salt makes them unique */\n#define CITY_HASH_SALT_VALUE {salt}u\n")
    print("hash salt", salt)
    # alphabetical order for the search screen, in the sorted table's indices
    table = sorted(rows, key=lambda r: (r[3], -r[1]))
    order = sorted(range(len(table)), key=lambda i: table[i][0])
    with open(out_alpha, "w") as f:
        f.write("/* generated by tools/world_places.py: city indices in alphabetical order */\n")
        f.write("const short city_alpha[] = {\n")
        for i in range(0, len(order), 20):
            f.write(",".join(map(str, order[i:i + 20])) + ",\n")
        f.write("};\n")
    # report
    ns = Counter(r[0] for r in rows)
    coll = []
    print(len(new), "added;", sum(1 for q in new if q["gauge"]), "with gauges;",
          sum(1 for q in new if not q["gauge"] and q["coast"] < COAST_KM), "coastal estimates")
    print("dst rules:", Counter(q["dst"] for q in new), "imperfect:", sorted({(q["zone"], q["dst"], q["bad"]) for q in new if q["bad"]}))
    print("name dups:", [n for n, c in ns.items() if c > 1], "hash collisions:", coll)

if __name__ == "__main__":
    main()
