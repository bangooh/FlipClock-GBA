#!/usr/bin/env python3
"""PC mock-ups of possible Earth-view effects, rendered like the ROM:
240x160, same globe geometry/textures, sun from ephemeris, 15-bit colour,
blends done with a 4x4 ordered dither the way the GBA would."""
import math, sys, datetime as dt
import numpy as np
from PIL import Image, ImageDraw, ImageFont
import ephem
import ephem.stars

sys.path.insert(0, "tools")
import gen_globe

W, H = 240, 160
GX, GY, GR = 76, 80, 68
BAYER = np.array([0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5]).reshape(4, 4) / 16.0
BY = np.tile(BAYER, (H // 4, W // 4))

print("building textures...")
DAY_IDX, DAY_PAL, _ = gen_globe.day_texture("data/ne2_day.png")
LIGHTS = gen_globe.lights_texture("/home/claude/ext/ne/geojson/ne_10m_urban_areas.geojson",
                                  "/home/claude/ext/ne/geojson/ne_10m_populated_places_simple.geojson")
DAY_IDX = np.array(DAY_IDX).reshape(240, 480)
LIGHTS = np.array(LIGHTS).reshape(240, 480)
DAY_PAL = np.array(DAY_PAL, dtype=float)
OCEAN = DAY_IDX >= 12


def sun_vec(when):
    s = ephem.Sun(); s.compute(when)
    obs = ephem.Observer(); obs.date = when
    gmst = float(obs.sidereal_time()) - float(obs.lon)  # lon=0 -> GMST
    lon = (float(s.ra) - gmst)
    lat = float(s.dec)
    return np.array([math.cos(lat) * math.cos(lon), math.cos(lat) * math.sin(lon), math.sin(lat)]), gmst


def basis(lat, lon):
    la, lo = math.radians(lat), math.radians(lon)
    ec = np.array([math.cos(la) * math.cos(lo), math.cos(la) * math.sin(lo), math.sin(la)])
    ee = np.array([-math.sin(lo), math.cos(lo), 0.0])
    en = np.array([-math.sin(la) * math.cos(lo), -math.sin(la) * math.sin(lo), math.cos(la)])
    return ec, ee, en


def geometry(lat, lon):
    ec, ee, en = basis(lat, lon)
    yy, xx = np.mgrid[0:H, 0:W]
    x = (xx - GX) / GR
    y = (GY - yy) / GR
    r2 = x * x + y * y
    disk = r2 <= 1.0
    z = np.sqrt(np.clip(1 - r2, 0, 1))
    P = z[..., None] * ec + x[..., None] * ee + y[..., None] * en
    plat = np.degrees(np.arcsin(np.clip(P[..., 2], -1, 1)))
    plon = np.degrees(np.arctan2(P[..., 1], P[..., 0]))
    row = np.clip(((90 - plat) / 180 * 240).astype(int), 0, 239)
    col = np.clip(((plon + 180) / 360 * 480).astype(int), 0, 479)
    return dict(P=P, disk=disk, row=row, col=col, lat=plat, lon=plon, r2=r2, x=x, y=y,
                ec=ec, ee=ee, en=en)


def night_rgb(row, col):
    l = LIGHTS[row, col]
    day = DAY_IDX[row, col]
    out = np.zeros(l.shape + (3,))
    sea = day >= 12
    out[...] = np.where(sea[..., None], [10, 14, 28], np.where((day <= 4)[..., None], [46, 50, 58], [30, 35, 42]))
    lit = l >= 2
    t = np.clip((l - 2) / 13.0, 0, 1) ** 2
    lc = np.stack([70 + 185 * t, 62 + 146 * t, 48 + 74 * t], -1)
    return np.where(lit[..., None], lc, out)


def dmix(a, b, alpha):
    """ordered-dither blend: per pixel choose a or b like the GBA would"""
    alpha = np.where(alpha < 0.1, 0, alpha)     # no lone dither dots for faint effects
    pick = (alpha > BY)[..., None]
    return np.where(pick, b, a)


def render(lat, lon, when, fx=()):
    g = geometry(lat, lon)
    S, gmst = sun_vec(when)
    d = g["P"] @ S
    row, col = g["row"], g["col"]
    img = np.zeros((H, W, 3))

    # background
    if "sky" in fx:
        img = sky(img, g, gmst, when)
    else:
        rng = np.random.RandomState(12345)
        for _ in range(90):
            sx, sy = rng.randint(0, W), rng.randint(0, H)
            if (sx - GX) ** 2 + (sy - GY) ** 2 > (GR + 8) ** 2:
                v = 60 + rng.randint(0, 90)
                img[sy, sx] = [v, v, v + 8]

    day = DAY_PAL[DAY_IDX[row, col]]
    if "snow" in fx:
        day = add_snow(day, g, when)
    dim = day * np.array([0.62, 0.64, 0.70]) + [0, 0, 6]
    night = night_rgb(row, col)

    # sunlit surface with dithered transitions (same thresholds as the ROM)
    q = d * 16384
    a1 = np.clip((q - 1200) / 2000, 0, 1)
    surf = dmix(dim, day, a1)
    a2 = np.clip((q + 900) / 1500, 0, 1)
    surf = np.where((q > 600)[..., None], surf, dmix(night, dim, a2))

    if "glint" in fx:
        V = g["ec"]
        Hh = (S + V) / np.linalg.norm(S + V)
        spec = np.clip(g["P"] @ Hh, 0, 1) ** 400
        ocean = OCEAN[row, col] & (d > 0.05)
        a = np.where(ocean, np.clip(spec * 1.6, 0, 1), 0)
        surf = dmix(surf, np.array([210, 222, 232]), a)
        surf = dmix(surf, surf * 0.5 + np.array([105, 112, 118]), np.where(ocean, np.clip(spec * 4, 0, 1), 0) * 0.6)

    if "clouds" in fx:
        c = CLOUDS[row, col]
        cdim = np.array([150, 156, 168])
        ccol = np.where((d > 0.12)[..., None], [236, 238, 242], np.where((d > -0.05)[..., None], cdim, [36, 40, 52]))
        thin = np.where((d > 0.12)[..., None], [168, 176, 190], ccol)
        surf = dmix(surf, thin, np.clip(c * 2.2, 0, 1))          # thin edges first
        surf = dmix(surf, ccol, np.clip(c * 1.6 - 0.35, 0, 1))   # bright cores

    if "twilight" in fx:
        w = np.exp(-((d - 0.035) / 0.03) ** 2) * 0.6
        surf = dmix(surf, surf * 0.45 + np.array([255, 120, 50]) * 0.55, w)

    if "aurora" in fx:
        surf = add_aurora(surf, g, d)

    img = np.where(g["disk"][..., None], surf, img)

    # atmosphere rim (sun dependent, like the ROM)
    r = np.sqrt(g["r2"]) * GR
    ring = (r > GR) & (r <= GR + 4)
    u = np.stack([g["x"], g["y"]], -1) / np.maximum(np.sqrt(g["r2"]), 1e-6)[..., None]
    nrm = u[..., 0:1] * g["ee"] + u[..., 1:2] * g["en"]
    dl = nrm @ S
    lit = np.clip((dl + 0.17) / 0.43, 0, 1)
    base = np.clip(12 - (r - GR) * 3, 0, 15) / 15
    lv = base * (0.08 + 0.92 * lit)
    glow = np.stack([8 + 70 * lv, 10 + 130 * lv, 18 + 237 * lv], -1)
    if "twilight" in fx:
        tw = np.exp(-((dl - 0.0) / 0.12) ** 2)[..., None] * lv[..., None]
        glow = glow * (1 - tw) + np.array([255, 130, 60]) * tw
    img = np.where((ring & (lv > 0.02))[..., None], np.maximum(img, glow), img)

    # marker
    img[GY - 1:GY + 2, GX - 1:GX + 2] = [96, 176, 232]
    return (np.clip(img, 0, 255).astype(np.uint8) & 0xF8)


# ---------------------------------------------------------------- clouds
def value_noise3(p, freq, seed):
    rng = np.random.RandomState(seed)
    lat = rng.rand(64, 64, 64)
    q = (p * freq) % 64
    i = np.floor(q).astype(int); f = q - i
    f = f * f * (3 - 2 * f)
    def L(dx, dy, dz):
        return lat[(i[..., 0] + dx) % 64, (i[..., 1] + dy) % 64, (i[..., 2] + dz) % 64]
    c = 0
    for dx in (0, 1):
        for dy in (0, 1):
            for dz in (0, 1):
                w = (f[..., 0] if dx else 1 - f[..., 0]) * (f[..., 1] if dy else 1 - f[..., 1]) * (f[..., 2] if dz else 1 - f[..., 2])
                c = c + w * L(dx, dy, dz)
    return c


def make_clouds():
    la = np.radians(90 - (np.arange(240) + 0.5) * 0.75)[:, None]
    lo = np.radians(-180 + (np.arange(480) + 0.5) * 0.75)[None, :]
    # stretch east-west to get zonal, streaky weather systems
    p = np.stack(np.broadcast_arrays(np.cos(la) * np.cos(lo), np.cos(la) * np.sin(lo), np.sin(la) * 1.8), -1) + 3
    n = 0
    amp = 1
    for o, fr in enumerate([3.0, 6.7, 14.1, 29.0, 57.0]):
        n = n + amp * value_noise3(p, fr, 7 + o); amp *= 0.6
    n = (n - n.mean()) / n.std()
    latd = np.degrees(la)
    clim = (0.30 + 0.38 * np.exp(-((latd - 6) / 7) ** 2)            # ITCZ
            + 0.42 * np.exp(-((np.abs(latd) - 55) / 11) ** 2)        # storm tracks
            - 0.22 * np.exp(-((np.abs(latd) - 24) / 7) ** 2))       # subtropical highs
    dens = 0.9 * clim + 0.32 * n
    c = np.clip((dens - 0.42) * 2.4, 0, 0.92)
    return c


print("building clouds...")
CLOUDS = make_clouds()


# ---------------------------------------------------------------- season
def add_snow(day, g, when):
    latd, lon = g["lat"], g["lon"]
    land = ~OCEAN[g["row"], g["col"]]
    doy = when.timetuple().tm_yday
    winter_n = 0.5 + 0.5 * math.cos(2 * math.pi * (doy - 15) / 365)   # 1 in mid-Jan
    snowline = 62 - 20 * winter_n - 6 * np.cos(np.radians(lon + 100))  # lower in continental interiors
    noise = value_noise3(np.stack([g["P"][..., 0], g["P"][..., 1], g["P"][..., 2]], -1) + 5, 9.0, 3)
    a_land = np.clip((latd - snowline) / 8 + (noise - 0.5) * 0.8, 0, 1) * land
    ice_lat = 72 - 8 * winter_n
    a_sea = np.clip((latd - ice_lat) / 3, 0, 1) * (~land)
    out = dmix(day, np.array([226, 230, 236]), a_land)
    out = dmix(out, np.array([196, 210, 222]), a_sea)
    return out


# ---------------------------------------------------------------- aurora
def add_aurora(surf, g, d):
    # geomagnetic north pole (approx. 2025): 80.8N 72.7W; south 80.8S 107.3E
    out = surf
    for plat, plon in ((80.8, -72.7), (-80.8, 107.3)):
        pole = np.array([math.cos(math.radians(plat)) * math.cos(math.radians(plon)),
                         math.cos(math.radians(plat)) * math.sin(math.radians(plon)),
                         math.sin(math.radians(plat))])
        colat = np.degrees(np.arccos(np.clip(g["P"] @ pole, -1, 1)))
        band = np.exp(-((colat - 20) / 2.2) ** 2)
        night = np.clip((-d - 0.08) / 0.15, 0, 1)
        mott = value_noise3(g["P"] * np.array([1, 1, 3]) + 2, 11, 21)
        a = band * night * (0.5 + 0.8 * mott)
        out = dmix(out, np.array([90, 255, 150]) * 0.8 + out * 0.2, a)
    return out


# ---------------------------------------------------------------- sky
def sky(img, g, gmst, when):
    ec, ee, en = g["ec"], g["ee"], g["en"]
    k = math.tan(math.radians(17)) / GR       # camera ~3.4 Earth radii away
    yy, xx = np.mgrid[0:H, 0:W]
    dirs = -ec + ((xx - GX) * k)[..., None] * ee + ((GY - yy) * k)[..., None] * en
    # NOTE: looking from space towards Earth the sky behind is the antipodal direction
    dirs /= np.linalg.norm(dirs, axis=-1, keepdims=True)
    # Earth-fixed -> celestial: RA = lon + GMST
    ra = np.arctan2(dirs[..., 1], dirs[..., 0]) + gmst
    dec = np.arcsin(dirs[..., 2])
    # galactic latitude for the Milky Way band
    ra_gp, dec_gp, l_ncp = math.radians(192.85948), math.radians(27.12825), math.radians(122.93192)
    sinb = np.sin(dec) * math.sin(dec_gp) + np.cos(dec) * math.cos(dec_gp) * np.cos(ra - ra_gp)
    b = np.degrees(np.arcsin(np.clip(sinb, -1, 1)))
    y = np.cos(dec) * np.sin(ra - ra_gp)
    x = np.sin(dec) * math.cos(dec_gp) - np.cos(dec) * math.sin(dec_gp) * np.cos(ra - ra_gp)
    l = (np.degrees(l_ncp - np.arctan2(y, x)) + 360) % 360
    core = 0.5 + 0.5 * np.cos(np.radians(l))
    mw = np.exp(-(b / (7 + 5 * core)) ** 2) * (0.35 + 0.65 * core)
    mwn = value_noise3(np.stack([dirs[..., 0], dirs[..., 1], dirs[..., 2]], -1) + 9, 14, 11)
    mw = mw * (0.55 + 0.6 * mwn)
    sky_rgb = dmix(np.zeros((H, W, 3)), np.array([34, 34, 46]), np.clip(mw * 1.5, 0, 1))
    sky_rgb = dmix(sky_rgb, np.array([58, 56, 70]), np.clip(mw * 1.5 - 0.6, 0, 1))
    img = sky_rgb
    # faint random stars weighted to the Milky Way
    rng = np.random.RandomState(5)
    for _ in range(260):
        sx, sy = rng.randint(0, W), rng.randint(0, H)
        if rng.rand() < 0.35 + 0.65 * mw[sy, sx]:
            v = 40 + rng.randint(0, 70)
            img[sy, sx] = [v, v, v + 10]
    # bright stars from the catalogue at their true positions
    for line in ephem.stars.db.strip().split("\n"):
        st = ephem.readdb(line); st.compute(when)
        if st.mag > 2.6: continue
        v = np.array([math.cos(st.dec) * math.cos(st.ra - gmst), math.cos(st.dec) * math.sin(st.ra - gmst), math.sin(st.dec)])
        dz = v @ -ec
        if dz <= 0: continue
        px = GX + (v @ ee) / dz / k
        py = GY - (v @ en) / dz / k
        if 0 <= px < W and 0 <= py < H:
            br = int(np.clip(255 - st.mag * 55, 90, 255))
            img[int(py), int(px)] = [br, br, br]
            if st.mag < 0.8:
                for ox, oy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                    if 0 <= px + ox < W and 0 <= py + oy < H:
                        img[int(py + oy), int(px + ox)] = [br * 0.45] * 3
    # the moon at its true position and phase (drawn enlarged)
    m = ephem.Moon(); m.compute(when)
    v = np.array([math.cos(m.dec) * math.cos(m.ra - gmst), math.cos(m.dec) * math.sin(m.ra - gmst), math.sin(m.dec)])
    dz = v @ -ec
    if dz > 0:
        px = GX + (v @ ee) / dz / k; py = GY - (v @ en) / dz / k
        if not (0 <= px < W and 0 <= py < H):
            px, py = np.clip(px, 8, W - 8), np.clip(py, 8, H - 8)
    else:
        px, py = 200, 140
    ph = m.phase / 100
    for oy in range(-5, 6):
        for ox in range(-5, 6):
            if ox * ox + oy * oy <= 25:
                w = math.sqrt(max(0, 25 - oy * oy))
                lit = ox > w * (1 - 2 * ph) if True else False
                c = [230, 225, 205] if lit else [40, 40, 46]
                X, Y = int(px + ox), int(py + oy)
                if 0 <= X < W and 0 <= Y < H: img[Y, X] = c
    return img


# ---------------------------------------------------------------- outputs
def label(arr, title, sub):
    im = Image.fromarray(arr).resize((W * 3, H * 3), Image.NEAREST)
    out = Image.new("RGB", (W * 3, H * 3 + 56), (18, 18, 22))
    out.paste(im, (0, 56))
    d = ImageDraw.Draw(out)
    f1 = ImageFont.truetype("/usr/share/fonts/opentype/noto/NotoSansCJK-Bold.ttc", 22)
    f2 = ImageFont.truetype("/usr/share/fonts/opentype/noto/NotoSansCJK-Bold.ttc", 15)
    d.text((14, 6), title, font=f1, fill=(255, 170, 60))
    d.text((14, 34), sub, font=f2, fill=(170, 170, 180))
    return out


def text_column(arr, lines):
    im = Image.fromarray(arr)
    d = ImageDraw.Draw(im)
    f = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", 9)
    y = 8
    for t, c in lines:
        w = d.textlength(t, font=f)
        d.text((232 - w, y), t, font=f, fill=c)
        y += 13
    return np.array(im)


def main(out_dir):
    import os
    os.makedirs(out_dir, exist_ok=True)
    utc = dt.timezone.utc
    KL = (3.14, 101.69)
    tA = dt.datetime(2026, 12, 3, 8, 40, tzinfo=utc)       # 16:40 in KL: glint + terminator in view
    tC = dt.datetime(2026, 12, 3, 20, 0, tzinfo=utc)       # 13:00 in Calgary: snow in daylight
    tN = dt.datetime(2026, 12, 3, 6, 3, tzinfo=utc)        # 23:03 in Calgary: night, aurora
    CAL = (51.05, -114.07)
    jobs = [
        ("00_current", KL, tA, (), "Current ROM", "Kuala Lumpur, 16:40: the current ROM’s Globe view"),
        ("01_clouds", KL, tA, ("clouds",), "1. Climate-average clouds", "Equatorial cloud bands, mid-latitude storms, and clear subtropics; clouds drift with the wind."),
        ("02_glint", KL, tA, ("glint",), "2. Ocean sun glint", "Sunlight glints off the Indian Ocean."),
        ("03_twilight", KL, tA, ("twilight",), "3. Twilight band", "Sunset warms the day/night boundary and the atmospheric rim."),
        ("04_season", CAL, tC, ("snow",), "4. Seasonal detail (December)", "Calgary, 13:00: snow in Canada and Siberia, with Arctic sea ice."),
        ("05_aurora", CAL, tN, ("aurora",), "5. Aurora", "Calgary, 23:03: a representative auroral oval on the night side."),
        ("06_sky", KL, tA, ("sky",), "6. Stars, Milky Way, and Moon", "Bright stars, the Milky Way, and the Moon at its computed position and phase."),
        ("08_combo", KL, tA, ("clouds", "glint", "twilight", "sky"), "Suggested mix: 1 + 2 + 3 (+6)", "Clouds + sun glint + twilight + sky"),
    ]
    for name, (la, lo), t, fx, title, sub in jobs:
        print("render", name)
        arr = render(la, lo, t, fx)
        loc = "CALGARY" if la > 40 else "KUALA LUMPUR"
        lt = t + dt.timedelta(hours=-7 if la > 40 else 8)
        arr = text_column(arr, [(lt.strftime("%H:%M"), (220, 220, 225)), (lt.strftime("%a %b %-d").upper(), (170, 170, 178)), (loc, (255, 152, 40))])
        label(arr, title, sub).save(f"{out_dir}/{name}.png")

    # 7: rotation animation strip KL -> Seoul (great-circle interpolation of the centre)
    frames = []
    a = np.array(basis(*KL)[0]); b = np.array(basis(37.57, 126.98)[0])
    om = math.acos(np.clip(a @ b, -1, 1))
    for i, s in enumerate(np.linspace(0, 1, 6)):
        e = s * s * (3 - 2 * s)
        v = (math.sin((1 - e) * om) * a + math.sin(e * om) * b) / math.sin(om)
        la, lo = math.degrees(math.asin(v[2])), math.degrees(math.atan2(v[1], v[0]))
        arr = render(la, lo, tA, ())
        frames.append(Image.fromarray(arr).crop((0, 0, 156, 160)).resize((312, 320), Image.NEAREST))
    strip = Image.new("RGB", (312 * 3 + 20, 320 * 2 + 66), (18, 18, 22))
    for i, f in enumerate(frames):
        strip.paste(f, (10 + (i % 3) * 312, 56 + (i // 3) * 324))
    d = ImageDraw.Draw(strip)
    f1 = ImageFont.truetype("/usr/share/fonts/opentype/noto/NotoSansCJK-Bold.ttc", 22)
    f2 = ImageFont.truetype("/usr/share/fonts/opentype/noto/NotoSansCJK-Bold.ttc", 15)
    d.text((14, 6), "7. Globe rotation between cities", font=f1, fill=(255, 170, 60))
    d.text((14, 34), "Kuala Lumpur to Seoul: six preview frames (about 0.5 seconds in motion)", font=f2, fill=(170, 170, 180))
    strip.save(f"{out_dir}/07_rotation.png")
    frames_gif = [fr.resize((312, 320)) for fr in frames] + [frames[-1]] * 4
    frames_gif[0].save(f"{out_dir}/07_rotation.gif", save_all=True, append_images=frames_gif[1:], duration=90, loop=0)


if __name__ == "__main__":
    main(sys.argv[1])
