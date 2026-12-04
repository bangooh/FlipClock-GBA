import sys, datetime as dt
from zoneinfo import ZoneInfo
from astral import LocationInfo
from astral.sun import sun
from astral import moon
TZ = {"HONOLULU":"Pacific/Honolulu","ANCHORAGE":"America/Anchorage","LOS ANGELES":"America/Los_Angeles","DENVER":"America/Denver","MEXICO CITY":"America/Mexico_City","NEW YORK":"America/New_York","RIO DE JANEIRO":"America/Sao_Paulo","REYKJAVIK":"Atlantic/Reykjavik","LONDON":"Europe/London","PARIS":"Europe/Paris","ATHENS":"Europe/Athens","ISTANBUL":"Europe/Istanbul","MOSCOW":"Europe/Moscow","DUBAI":"Asia/Dubai","KARACHI":"Asia/Karachi","MUMBAI":"Asia/Kolkata","DHAKA":"Asia/Dhaka","BANGKOK":"Asia/Bangkok","PORT KLANG":"Asia/Kuala_Lumpur","KUALA LUMPUR":"Asia/Kuala_Lumpur","SINGAPORE":"Asia/Singapore","HONG KONG":"Asia/Hong_Kong","INCHEON":"Asia/Seoul","SEOUL":"Asia/Seoul","BUSAN":"Asia/Seoul","TOKYO":"Asia/Tokyo","SYDNEY":"Australia/Sydney","AUCKLAND":"Pacific/Auckland","SANTO DOMINGO":"America/Santo_Domingo","BUENOS AIRES":"America/Argentina/Buenos_Aires","PRAIA":"Atlantic/Cape_Verde","LAGOS":"Africa/Lagos","JOHANNESBURG":"Africa/Johannesburg","NAIROBI":"Africa/Nairobi","TEHRAN":"Asia/Tehran","KATHMANDU":"Asia/Kathmandu","YANGON":"Asia/Yangon","JAKARTA":"Asia/Jakarta","SHANGHAI":"Asia/Shanghai","MANILA":"Asia/Manila","DARWIN":"Australia/Darwin","ADELAIDE":"Australia/Adelaide","NOUMEA":"Pacific/Noumea"}
import re
src = open("src/astro.c").read()
coords = {m[0]:(float(m[1]),float(m[2])) for m in re.findall(r'\{"([A-Z ]+)",\s*(-?[\d.]+)f,\s*(-?[\d.]+)f', src)}
worst = 0; bad_off = 0
for line in open("build/astro_out.txt"):
    p = line.strip().split("|")
    if p[0] == "MOON":
        d = dt.date.fromisoformat(p[1]); print("moon", p[1], "ours", p[2], "astral", round(moon.phase(d),2)); continue
    if p[0] == "DST":
        name, ts, off = p[1], p[2], int(p[3])
        u = dt.datetime.fromisoformat(ts).replace(tzinfo=dt.timezone.utc)
        ref = int(u.astimezone(ZoneInfo(TZ[name])).utcoffset().total_seconds()//60)
        print("dst", name, ts, off, ref, "OK" if off==ref else "MISMATCH"); continue
    name, date, off, state, rise, sset = p[0], dt.date.fromisoformat(p[1]), int(p[2]), int(p[3]), int(p[4]), int(p[5])
    tz = ZoneInfo(TZ[name])
    ref_off = int(dt.datetime(date.year,date.month,date.day,12,tzinfo=tz).utcoffset().total_seconds()//60)
    if ref_off != off: bad_off += 1; print("OFFSET MISMATCH", name, date, off, ref_off)
    lat, lon = coords[name]
    try:
        s = sun(LocationInfo(name, "", TZ[name], lat, lon).observer, date=date, tzinfo=tz)
        rr = s["sunrise"].hour*60+s["sunrise"].minute+s["sunrise"].second/60
        ss = s["sunset"].hour*60+s["sunset"].minute+s["sunset"].second/60
        e = max(abs(rr-rise), abs(ss-sset)); worst = max(worst, e)
        if e > 3: print("SUN DIFF", name, date, rise, round(rr), sset, round(ss))
    except Exception as ex:
        print("astral exc", name, date, ex, "ours state", state)
print("worst sun diff (min):", round(worst,1), "offset mismatches:", bad_off)
