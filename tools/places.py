#!/usr/bin/env python3
"""Master list of places (cities, surf spots, fishing spots) and the tide
gauge each one uses. Generates src/places.h: the City table (sorted by zone,
then north->south) and harmonic constants for each gauge.

Tide constants: NOAA CO-OPS (public domain); TICON-4 (Hart-Davis, Dettmering,
Seitz 2025, SEANOE, doi:10.17882/109129, CC BY 4.0; NazareTG is CC BY-NC 4.0);
LINZ (CC BY 4.0); JMA. Collected by the Slackwater tide database."""
import json, sys, os

# name, lat, lon, std offset (min), dst rule, kind, primary, gauge file (None = no data)
C, S, F = "KIND_CITY", "KIND_SURF", "KIND_FISH"
PLACES = [
    ("HONOLULU",        21.31, -157.86, -600, "NONE", C, 1, "noaa/1612340.json"),
    ("PIPELINE OAHU",   21.665,-158.053,-600, "NONE", S, 0, "ticon:Haleiwa"),
    ("KONA",            19.64, -155.99, -600, "NONE", F, 0, "noaa:Kawaihae"),
    ("TEAHUPOO",       -17.85, -149.27, -600, "NONE", S, 0, "ticon:Vairao"),
    ("ANCHORAGE",       61.22, -149.90, -540, "US",   C, 1, "noaa:ANCHORAGE, Knik Arm"),
    ("MAVERICKS",       37.495,-122.497,-480, "US",   S, 0, "noaa:Pillar Point"),
    ("LOS ANGELES",     34.05, -118.24, -480, "US",   C, 1, "noaa:LOS ANGELES (Outer"),
    ("HUNTINGTON BCH",  33.655,-118.003,-480, "US",   S, 0, "noaa:Newport Bay Entrance"),
    ("DENVER",          39.74, -104.99, -420, "US",   C, 1, None),
    ("CABO SAN LUCAS",  22.88, -109.91, -420, "NONE", F, 0, "ticon:Cabo_San_Lucas"),
    ("MEXICO CITY",     19.43,  -99.13, -360, "NONE", C, 1, None),
    ("PUERTO ESCONDIDO",15.86,  -97.07, -360, "NONE", S, 0, "ticon:Puerto_Angel"),
    ("MONTAUK",         41.07,  -71.86, -300, "US",   S, 0, "noaa:Montauk, Fort Pond Bay"),
    ("NEW YORK",        40.71,  -74.01, -300, "US",   C, 1, "noaa/8518750.json"),
    ("CAPE HATTERAS",   35.22,  -75.64, -300, "US",   F, 0, "noaa:CAPE HATTERAS FISHING PIER"),
    ("FLORIDA KEYS",    24.71,  -81.09, -300, "US",   F, 0, "noaa:VACA KEY"),
    ("PUNTA ROCAS",    -12.48,  -76.80, -300, "NONE", S, 0, "ticon/callao-093-per-uhslc_fd.json"),
    ("SANTO DOMINGO",   18.47,  -69.89, -240, "NONE", C, 1, None),
    ("RIO DE JANEIRO", -22.91,  -43.17, -180, "NONE", C, 0, "ticon:Ilha_Fiscal_RJ"),
    ("BUENOS AIRES",   -34.60,  -58.38, -180, "NONE", C, 1, "ticon:Buenos_Aires"),
    ("PRAIA",           14.93,  -23.51,  -60, "NONE", C, 1, "ticon:Praia_Cape_Verde"),
    ("REYKJAVIK",       64.15,  -21.94,    0, "NONE", C, 0, "ticon:Reykjavik"),
    ("LONDON",          51.51,   -0.13,    0, "EU",   C, 1, None),
    ("FISTRAL NEWQUAY", 50.42,   -5.10,    0, "EU",   S, 0, "ticon:Port_Isaac"),
    ("NAZARE",          39.60,   -9.07,    0, "EU",   S, 0, "ticon:NazareTG"),
    ("ERICEIRA",        38.96,   -9.42,    0, "EU",   S, 0, "ticon:Cascais"),
    ("SAINT MALO",      48.64,   -2.03,   60, "EU",   F, 0, "ticon:Saint_Malo"),
    ("PARIS",           48.86,    2.35,   60, "EU",   C, 0, None),
    ("HOSSEGOR",        43.66,   -1.44,   60, "EU",   S, 0, "ticon:Bayonne_Boucau"),
    ("LAGOS",            6.52,    3.38,   60, "NONE", C, 1, "ticon:Lagos"),
    ("ATHENS",          37.98,   23.73,  120, "EU",   C, 0, None),
    ("JOHANNESBURG",   -26.20,   28.05,  120, "NONE", C, 1, None),
    ("JEFFREYS BAY",   -34.05,   24.93,  120, "NONE", S, 0, "ticon:Port_Elizabeth"),
    ("MOSCOW",          55.76,   37.62,  180, "NONE", C, 0, None),
    ("ISTANBUL",        41.01,   28.98,  180, "NONE", C, 1, None),
    ("NAIROBI",         -1.29,   36.82,  180, "NONE", C, 0, None),
    ("TEHRAN",          35.69,   51.39,  210, "NONE", C, 1, None),
    ("DUBAI",           25.20,   55.27,  240, "NONE", C, 1, None),
    ("KARACHI",         24.86,   67.01,  300, "NONE", C, 1, "ticon:Karachi"),
    ("MUMBAI",          19.08,   72.88,  330, "NONE", C, 1, None),
    ("KATHMANDU",       27.72,   85.32,  345, "NONE", C, 1, None),
    ("DHAKA",           23.81,   90.41,  360, "NONE", C, 1, None),
    ("YANGON",          16.84,   96.17,  390, "NONE", C, 1, None),
    ("BANGKOK",         13.76,  100.50,  420, "NONE", C, 0, None),
    ("PHUKET",           7.89,   98.30,  420, "NONE", F, 0, "ticon:Ko_Taphao_Noi"),
    ("JAKARTA",         -6.21,  106.85,  420, "NONE", C, 1, "ticon:Jakarta"),
    ("SHANGHAI",        31.23,  121.47,  480, "NONE", C, 1, None),
    ("HONG KONG",       22.32,  114.17,  480, "NONE", C, 0, "ticon:Hong_Kong"),
    ("MANILA",          14.60,  120.98,  480, "NONE", C, 0, "ticon:Manila"),
    ("LANGKAWI",         6.35,   99.80,  480, "NONE", F, 0, "ticon:Langkawi"),
    ("KOTA KINABALU",    5.98,  116.07,  480, "NONE", F, 0, "ticon:Kota_Kinabalu"),
    ("PENANG",           5.41,  100.33,  480, "NONE", C, 0, "ticon:Penang"),
    ("CHERATING",        4.13,  103.39,  480, "NONE", S, 0, "ticon:Kuantan"),
    ("KUALA LUMPUR",     3.14,  101.69,  480, "NONE", C, 0, None),
    ("PORT KLANG",       3.00,  101.39,  480, "NONE", C, 0, "ticon:Kelang"),
    ("TIOMAN",           2.80,  104.16,  480, "NONE", F, 0, "ticon:Tioman"),
    ("PORT DICKSON",     2.52,  101.80,  480, "NONE", F, 0, "ticon:Keling"),
    ("SINGAPORE",        1.35,  103.82,  480, "NONE", C, 0, "ticon:Victoria_Dock"),
    ("ULUWATU BALI",    -8.815, 115.088, 480, "NONE", S, 0, "ticon:Benoa"),
    ("YANGYANG",        38.03,  128.71,  540, "NONE", S, 0, None),
    ("SEOUL",           37.57,  126.98,  540, "NONE", C, 0, None),
    ("WONJU",           37.34,  127.92,  540, "NONE", C, 0, None),
    ("INCHEON",         37.46,  126.71,  540, "NONE", C, 0, None),
    ("TOKYO",           35.68,  139.69,  540, "NONE", C, 1, "jma:Tokyo"),
    ("ICHINOMIYA",      35.37,  140.40,  540, "NONE", S, 0, "ticon:Katsuura"),
    ("BUSAN",           35.18,  129.08,  540, "NONE", C, 0, None),
    ("DARWIN",         -12.46,  130.84,  570, "NONE", C, 0, "ticon:Darwin"),
    ("ADELAIDE",       -34.93,  138.60,  570, "AU",   C, 1, "ticon:Port_Adelaide_Inner"),
    ("CAIRNS REEF",    -16.92,  145.78,  600, "NONE", F, 0, "ticon:Cairns"),
    ("SNAPPER ROCKS",  -28.16,  153.55,  600, "NONE", S, 0, "ticon:Gold_Coast_Southport"),
    ("SYDNEY",         -33.87,  151.21,  600, "AU",   C, 1, "ticon:Fort_Denison"),
    ("BELLS BEACH",    -38.37,  144.28,  600, "AU",   S, 0, "ticon:Point_Lonsdale"),
    ("NOUMEA",         -22.27,  166.46,  660, "NONE", C, 1, "ticon:Chaleix_Noumea"),
    ("RAGLAN",         -37.80,  174.87,  720, "NZ",   S, 0, "linz:Raglan"),
    ("AUCKLAND",       -36.85,  174.76,  720, "NZ",   C, 1, "linz:Auckland"),
]
# cities that sit on open sea but have no gauge in range use the rough estimate
EST_COASTAL = {"SANTO DOMINGO", "LONDON", "ATHENS", "ISTANBUL", "DUBAI", "MUMBAI", "YANGON",
               "BANGKOK", "SHANGHAI", "INCHEON", "BUSAN", "YANGYANG"}

CONST = ["M2", "S2", "N2", "K2", "2N2", "MU2", "NU2", "L2", "T2", "K1", "O1", "P1", "Q1",
         "J1", "M4", "MS4", "MN4", "M6", "SA", "SSA"]
ALIAS = {"LAMBDA2": "LAM2", "RHO1": "RHO"}

def load_index(root):
    idx = json.load(open(os.path.join(root, "tide_index.json")))
    return idx

def resolve(ref, root, idx, lat, lon):
    src, key = (ref.split(":", 1) if ":" in ref else (None, ref))
    if src is None:
        return os.path.join(root, "tdb", "data", ref)
    cands = [s for s in idx if s["src"] == src and s["name"].upper().startswith(key.upper())]
    if not cands:
        raise SystemExit(f"no station {ref}")
    import math
    def d(s): return (s["lat"] - lat) ** 2 + ((s["lon"] - lon) * math.cos(math.radians(lat))) ** 2
    cands.sort(key=lambda s: (not s["acc"], d(s)))
    return os.path.join(root, "tdb", cands[0]["file"])

def station(path):
    d = json.load(open(path))
    hc = {}
    for h in d["harmonic_constituents"]:
        n = h["name"].upper()
        n = ALIAS.get(n, n)
        hc[n] = (h["amplitude"], h["phase"] % 360)
    dat = d.get("datums") or {}
    cd = d.get("chart_datum")
    msl = dat.get("MSL")
    z0 = None
    if msl is not None and cd in dat:
        z0 = msl - dat[cd]
    if z0 is None or z0 <= 0:
        z0 = sum(hc.get(n, (0, 0))[0] for n in ("M2", "S2", "N2", "K2", "K1", "O1", "P1", "Q1"))
    return d["name"], d["source"]["name"], d["license"]["type"], hc, z0

def main(root, out_h, out_json):
    idx = load_index(root)
    rows, gauges = [], []
    for (name, lat, lon, off, dst, kind, prim, ref) in PLACES:
        g = -1
        if ref:
            path = resolve(ref, root, idx, lat, lon)
            sname, ssrc, lic, hc, z0 = station(path)
            missing = [c for c in ("M2", "S2", "K1", "O1") if c not in hc]
            if missing:
                raise SystemExit(f"{name}: {sname} lacks {missing}")
            g = len(gauges)
            gauges.append(dict(place=name, station=sname, source=ssrc, license=lic, z0=z0,
                               hc={c: hc[c] for c in CONST if c in hc}, path=path))
        coastal = 1 if (g >= 0 or name in EST_COASTAL) else 0
        rows.append((name, lat, lon, off, dst, kind, prim, coastal, g))
    # zone order is already west->east; keep north->south inside zones
    rows.sort(key=lambda r: (r[3], -r[1]))
    with open(out_h, "w") as f:
        f.write("/* generated by tools/places.py - do not edit */\n")
        f.write(f"#define NUM_TIDE_CONST {len(CONST)}\n")
        f.write("const City cities[] = {\n")
        for (name, lat, lon, off, dst, kind, prim, coastal, g) in rows:
            f.write(f'    {{"{name}", {lat}f, {lon}f, {off}, DST_{dst}, {coastal}, {prim}, {kind}, {g}}},\n')
        f.write("};\n")
        f.write("/* per gauge: z0 (mm above chart datum for MSL), then amplitude mm / phase 0.1 deg */\n")
        f.write("const TideGauge gauges[] = {\n")
        for gg in gauges:
            amps = [int(round(gg["hc"].get(c, (0, 0))[0] * 1000)) for c in CONST]
            phs = [int(round(gg["hc"].get(c, (0, 0))[1] * 10)) % 3600 for c in CONST]
            f.write(f'    /* {gg["place"]}: {gg["station"]} ({gg["source"]}, {gg["license"]}) */\n')
            sn = gg["station"].upper().replace("_", " ").split(",")[0]
            SHORT = {"PILLAR POINT HARBOR": "PILLAR POINT", "LOS ANGELES (OUTER HARBOR)": "LOS ANGELES",
                     "NEWPORT BAY ENTRANCE": "NEWPORT BAY", "NEW YORK (THE BATTERY)": "THE BATTERY",
                     "CAPE HATTERAS FISHING PIER": "HATTERAS PIER", "NAZARETG": "NAZARE",
                     "PORT ADELAIDE INNER HARBOR": "PORT ADELAIDE", "GOLD COAST SOUTHPORT": "SOUTHPORT",
                     "PRAIA CAPE VERDE": "PRAIA", "ILHA FISCAL RJ": "ILHA FISCAL", "CHALEIX NOUMEA": "NOUMEA"}
            sn = SHORT.get(sn.strip(), sn)
            sn = "".join(ch for ch in sn if ch.isalnum() or ch in " .-()")[:16].strip()
            f.write(f'    {{"{sn}", {int(round(gg["z0"] * 1000))}, {{{",".join(map(str, amps))}}}, {{{",".join(map(str, phs))}}}}},\n')
        f.write("};\n")
    import math
    with open(os.path.join(os.path.dirname(out_h), "cos_table.h"), "w") as f:
        f.write("/* generated by tools/places.py: cos, 1024 steps per turn, Q14 */\nstatic const short cos1024[1024] = {\n")
        vals = [int(round(math.cos(2 * math.pi * i / 1024) * 16384)) for i in range(1024)]
        for i in range(0, 1024, 32):
            f.write(",".join(map(str, vals[i:i + 32])) + ",\n")
        f.write("};\n")
    json.dump(gauges, open(out_json, "w"), indent=1)
    print(len(rows), "places,", len(gauges), "gauges")
    for gg in gauges:
        print(f'  {gg["place"]:17s} <- {gg["station"][:28]:28s} {gg["source"][:6]:6s} M2={gg["hc"]["M2"][0]:.2f}m z0={gg["z0"]:.2f}')

if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2], sys.argv[3])
