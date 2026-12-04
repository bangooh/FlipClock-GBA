#!/usr/bin/env python3
"""Extra data for the Earth view (src/globe_fx.h):
  globe_cloud  : two climatological cloud maps (A low nibble, B high), 480x240
  globe_snow   : seasonal snow / sea-ice rank 0..15 per texel (0 = never)
  sky_mw       : Milky Way brightness in RA/Dec, 240x120 (1.5 deg), 0..15
  sky_stars    : bright stars (ephem catalogue) as Q14 unit vectors + magnitude
Clouds and snow are modelled, not observed: cloud cover follows the
climatological bands (ITCZ, storm tracks, subtropical highs); snow follows a
seasonal snowline that is lower inland and on high plateaus."""
import math, sys
import numpy as np
import ephem, ephem.stars

sys.path.insert(0, "tools")
import gen_globe

TW, TH = 480, 240


def value_noise3(p, freq, seed):
    rng = np.random.RandomState(seed)
    lat = rng.rand(64, 64, 64)
    q = (p * freq) % 64
    i = np.floor(q).astype(int); f = q - i
    f = f * f * (3 - 2 * f)
    c = 0
    for dx in (0, 1):
        for dy in (0, 1):
            for dz in (0, 1):
                w = (f[..., 0] if dx else 1 - f[..., 0]) * (f[..., 1] if dy else 1 - f[..., 1]) * (f[..., 2] if dz else 1 - f[..., 2])
                c = c + w * lat[(i[..., 0] + dx) % 64, (i[..., 1] + dy) % 64, (i[..., 2] + dz) % 64]
    return c


def grid():
    la = np.radians(90 - (np.arange(TH) + 0.5) * 0.75)[:, None]
    lo = np.radians(-180 + (np.arange(TW) + 0.5) * 0.75)[None, :]
    return la, lo


def clouds(seed):
    la, lo = grid()
    p = np.stack(np.broadcast_arrays(np.cos(la) * np.cos(lo), np.cos(la) * np.sin(lo), np.sin(la) * 1.8), -1) + 3
    n, amp = 0, 1
    for o, fr in enumerate([3.0, 6.7, 14.1, 29.0, 57.0]):
        n = n + amp * value_noise3(p, fr, seed + o); amp *= 0.6
    n = (n - n.mean()) / n.std()
    latd = np.degrees(la)
    clim = (0.30 + 0.38 * np.exp(-((latd - 6) / 7) ** 2)
            + 0.42 * np.exp(-((np.abs(latd) - 55) / 11) ** 2)
            - 0.22 * np.exp(-((np.abs(latd) - 24) / 7) ** 2))
    c = np.clip((0.9 * clim + 0.32 * n - 0.42) * 2.4, 0, 1)
    return np.clip(np.round(c * 15), 0, 15).astype(int)


def dist_from(mask, steps):
    """texel steps from the nearest True cell (wraps east-west), capped"""
    d = np.full(mask.shape, steps, dtype=float)
    cur = mask.copy()
    d[cur] = 0
    for s in range(1, steps):
        nb = cur.copy()
        nb[1:, :] |= cur[:-1, :]; nb[:-1, :] |= cur[1:, :]
        nb |= np.roll(cur, 1, 1) | np.roll(cur, -1, 1)
        d[nb & ~cur] = s
        cur = nb
    return d


def snow_rank(day_idx):
    la, lo = grid()
    lat = np.degrees(la) * np.ones((1, TW))
    lon = np.degrees(lo) * np.ones((TH, 1))
    ocean = day_idx >= 12
    land = ~ocean
    ice_sheet = (day_idx == 0) & ((lat > 59) & (lon > -75) & (lon < -10) | (lat < -60))
    cont = np.clip(dist_from(ocean, 24) / 24, 0, 1)            # 0 coast .. 1 deep interior
    landfrac = np.clip(1 - dist_from(land, 12) / 12, 0, 1)      # 1 near land (enclosed seas)
    p = np.stack(np.broadcast_arrays(np.cos(la) * np.cos(lo), np.cos(la) * np.sin(lo), np.sin(la)), -1) + 5
    noise = (value_noise3(p, 9.0, 3) - 0.5) * 0.25
    ridges = value_noise3(p, 38.0, 17) * 0.6 + value_noise3(p, 75.0, 19) * 0.4

    # effective latitude: high plateaus / ranges behave like higher latitudes
    eff = np.abs(lat).copy()
    def box(la0, la1, lo0, lo1, add):
        # tapered edges so ranges blend in instead of showing as rectangles
        lc, oc = (la0 + la1) / 2, (lo0 + lo1) / 2
        hl, hw = (la1 - la0) / 2 + 3, (lo1 - lo0) / 2 + 3
        w = np.clip((1 - ((lat - lc) / hl) ** 2 - ((lon - oc) / hw) ** 2) * 1.8 + noise * 2, 0, 1)
        w = w * np.clip((ridges - 0.42) * 5, 0, 1)        # snow on ridges, not the whole plateau
        w = w * w * (3 - 2 * w)
        eff[:] = eff + add * w * land
    box(27, 40, 74, 104, 26)      # Tibet / Himalaya
    box(35, 62, -125, -104, 9)    # Rockies
    box(43, 48.5, 5, 17, 13)      # Alps
    box(36, 44, 40, 50, 10)       # Caucasus / Armenian highlands
    box(-56, -30, -75, -68, 14)   # southern Andes
    box(-46, -40, 168, 174, 12)   # NZ Southern Alps

    north = lat >= 0
    # season level s (0 summer .. 1 peak winter) at which snow reaches this texel
    s_land = np.where(north, (70 - eff) / (22 + 9 * cont), (60 - eff) / 20) + noise
    s_ice_n = (82 - lat - 9 * landfrac) / 22 + noise
    s_ice_s = (-lat - 60) / 12
    s_ice_s = (1 - s_ice_s) + noise                      # edge -72 in summer, -60 in winter
    s = np.where(land, s_land, np.where(north, s_ice_n, s_ice_s))
    rank = np.where(s <= 0, 1, np.ceil(s * 15)).astype(int)
    rank = np.where(s > 1, 0, rank)
    rank = np.where(ice_sheet, 0, rank)                 # permanent ice: texture is already white
    rank = np.where((~north) & land & (eff < 38), 0, rank)
    return np.clip(rank, 0, 15)


def milky_way():
    W, H = 240, 120
    ra = np.radians((np.arange(W) + 0.5) * 1.5)[None, :]
    dec = np.radians(90 - (np.arange(H) + 0.5) * 1.5)[:, None]
    ra_gp, dec_gp, l_ncp = math.radians(192.85948), math.radians(27.12825), math.radians(122.93192)
    sinb = np.sin(dec) * math.sin(dec_gp) + np.cos(dec) * math.cos(dec_gp) * np.cos(ra - ra_gp)
    b = np.degrees(np.arcsin(np.clip(sinb, -1, 1)))
    y = np.cos(dec) * np.sin(ra - ra_gp)
    x = np.sin(dec) * math.cos(dec_gp) - np.cos(dec) * math.sin(dec_gp) * np.cos(ra - ra_gp)
    l = (np.degrees(l_ncp - np.arctan2(y, x)) + 360) % 360
    lw = np.where(l > 180, l - 360, l)                   # -180..180, 0 = galactic centre
    bulge = np.exp(-(lw / 35) ** 2)
    disk = np.exp(-(b / (6 + 6 * bulge)) ** 2) * (0.42 + 0.58 * np.cos(np.radians(lw / 2)) ** 2)
    halo = 0.18 * np.exp(-(b / 18) ** 2)
    v = disk + halo + 0.55 * bulge * np.exp(-(b / 9) ** 2)
    # dust lanes (Great Rift) along the plane towards the centre
    rift = np.exp(-((b - 1.0) / 1.8) ** 2) * np.exp(-(lw / 70) ** 2)
    v = v * (1 - 0.7 * rift)
    p = np.stack(np.broadcast_arrays(np.cos(dec) * np.cos(ra), np.cos(dec) * np.sin(ra), np.sin(dec)), -1) + 7
    mott = value_noise3(p, 16, 41) * 0.6 + value_noise3(p, 34, 43) * 0.4
    v = v * (0.55 + 0.9 * mott)
    v = np.clip(v / np.percentile(v, 99.7), 0, 1) ** 0.8
    return np.clip(np.round(v * 15), 0, 15).astype(int)


def stars():
    out = []
    for line in ephem.stars.db.strip().split("\n"):
        st = ephem.readdb(line)
        st.compute("2026/12/3")
        ra, dec = float(st.a_ra), float(st.a_dec)
        out.append((int(round(math.cos(dec) * math.cos(ra) * 16384)), int(round(math.cos(dec) * math.sin(ra) * 16384)),
                    int(round(math.sin(dec) * 16384)), max(0, int(round((st.mag + 1.5) * 10)))))
    out.sort(key=lambda s: s[3])
    return out


def main(out_h):
    day_idx, _, _ = gen_globe.day_texture("data/ne2_day.png")
    day_idx = np.array(day_idx).reshape(TH, TW)
    ca, cb, cc, cd = clouds(7), clouds(101), clouds(211), clouds(307)
    sn = snow_rank(day_idx)
    mw = milky_way()
    st = stars()
    from PIL import Image
    Image.fromarray((ca * 17).astype(np.uint8)).save(out_h.replace(".h", "_cloudA.png"))
    Image.fromarray((sn * 17).astype(np.uint8)).save(out_h.replace(".h", "_snow.png"))
    Image.fromarray((mw * 17).astype(np.uint8)).resize((480, 240)).save(out_h.replace(".h", "_mw.png"))
    with open(out_h, "w") as f:
        f.write("/* generated by tools/gen_sky.py - modelled clouds/snow, Milky Way, bright stars */\n")
        f.write("#ifndef GLOBE_FX_H\n#define GLOBE_FX_H\n")
        # four cloud variations: [0] = A|B<<4, [1] = C|D<<4
        for nm, lo, hi in (("globe_cloud", ca, cb), ("globe_cloud2", cc, cd)):
            cl = (lo | (hi << 4)).astype(int).ravel()
            f.write(f"static const unsigned char {nm}[{cl.size}] = {{\n")
            for i in range(0, cl.size, 60): f.write(",".join(map(str, cl[i:i + 60])) + ",\n")
            f.write("};\n")
        s2 = sn.ravel()
        packed = s2[0::2] | (s2[1::2] << 4)
        f.write(f"static const unsigned char globe_snow[{packed.size}] = {{\n")
        for i in range(0, packed.size, 60): f.write(",".join(map(str, packed[i:i + 60])) + ",\n")
        f.write("};\n")
        m2 = mw.ravel()
        packed = m2[0::2] | (m2[1::2] << 4)
        f.write(f"#define SKY_W 240\n#define SKY_H 120\nstatic const unsigned char sky_mw[{packed.size}] = {{\n")
        for i in range(0, packed.size, 60): f.write(",".join(map(str, packed[i:i + 60])) + ",\n")
        f.write("};\n")
        # climatological zonal wind near cloud level (~700 hPa), m/s, by texture row;
        # typical reanalysis zonal means: trades ~6 m/s westward, westerlies
        # ~13 m/s (NH, 45N) and ~16 m/s (SH, 50S), weak polar easterly-free flow
        lat = 90 - (np.arange(TH) + 0.5) * 0.75
        trade = -6.0 * np.exp(-((lat - 5) / 13) ** 2)
        nh = 13.0 * np.exp(-((lat - 45) / 12) ** 2)
        sh = 16.0 * np.exp(-((lat + 50) / 12) ** 2)
        pol = 3.0 * np.exp(-((np.abs(lat) - 75) / 8) ** 2)
        degday = 86400.0 / (111320.0 * np.maximum(np.cos(np.radians(lat)), 0.25))
        for nm, arr in (("wind_trade", trade), ("wind_nh", nh), ("wind_sh", sh), ("wind_polar", pol), ("wind_degday", degday)):
            f.write(f"static const float {nm}[{TH}] = {{" + ",".join("%.4ff" % x for x in arr) + "};\n")
        # atmosphere rim geometry (same rule the ROM used to compute at start-up)
        GX, GY, GR, W = 76, 80, 68, 240
        def isq(v): return int(math.isqrt(v))
        offs, lvs = [], []
        for y in range(GY - GR - 5, GY + GR + 6):
            for x in range(GX - GR - 5, GX + GR + 6):
                dx, dy = x - GX, y - GY
                r2 = dx * dx + dy * dy
                inside = r2 <= GR * GR
                if (r2 <= (GR - 2) ** 2) if inside else (r2 > (GR + 4) ** 2):
                    continue
                r4 = isq(r2 * 16)
                lv = 6 + (r4 - (GR - 2) * 4) // 2 if inside else 12 - ((r4 - GR * 4) * 3) // 4
                if lv <= 0:
                    continue
                offs.append(y * W + x)
                lvs.append(min(lv, 15) | (0x80 if inside else 0))
        f.write(f"#define RIM_N {len(offs)}\nstatic const unsigned short rim_off_c[{len(offs)}] = {{" + ",".join(map(str, offs)) + "};\n")
        f.write(f"static const unsigned char rim_lv_c[{len(lvs)}] = {{" + ",".join(map(str, lvs)) + "};\n")
        # faint background stars: fixed random directions (Q14 unit vectors)
        rng = np.random.RandomState(777)
        fs = []
        while len(fs) < 400:
            v = rng.uniform(-1, 1, 3); m = np.linalg.norm(v)
            if 0.1 < m <= 1: fs.append(tuple(int(round(c / m * 16384)) for c in v))
        f.write(f"#define FAINT 400\nstatic const short faint_c[400][3] = {{" + ",".join("{%d,%d,%d}" % t for t in fs) + "};\n")
        f.write(f"#define NUM_STARS {len(st)}\nstatic const short sky_stars[{len(st)}][4] = {{")
        f.write(",".join("{%d,%d,%d,%d}" % s for s in st) + "};\n")
        f.write("#endif\n")
    print("clouds mean", ca.mean() / 15, "snow ranks", np.bincount(sn.ravel(), minlength=16), "stars", len(st))


if __name__ == "__main__":
    main(sys.argv[1])
