"""Reference harmonic tide predictor (same equations as src/tide.c).
Astronomical arguments: mean longitudes from Meeus; nodal f/u: Schureman/IHO."""
import math
R = math.radians
CONST = ["M2","S2","N2","K2","2N2","MU2","NU2","L2","T2","K1","O1","P1","Q1","J1","M4","MS4","MN4","M6","SA","SSA"]
# Doodson-style coefficients on (T, s, h, p, N', p1) plus phase offset (deg)
# T = mean solar hour angle + 180; V = a*T + b*s + c*h + d*p + e*p1 + off
V = {
 "M2": (2,-2, 2, 0, 0,   0), "S2": (2, 0, 0, 0, 0,   0), "N2": (2,-3, 2, 1, 0,   0),
 "K2": (2, 0, 2, 0, 0,   0), "2N2":(2,-4, 2, 2, 0,   0), "MU2":(2,-4, 4, 0, 0,   0),
 "NU2":(2,-3, 4,-1, 0,   0), "L2": (2,-1, 2,-1, 0, 180), "T2": (2, 0,-1, 0, 1,   0),
 "K1": (1, 0, 1, 0, 0, -90), "O1": (1,-2, 1, 0, 0,  90), "P1": (1, 0,-1, 0, 0,  90),
 "Q1": (1,-3, 1, 1, 0,  90), "J1": (1, 1, 1,-1, 0, -90),
 "SA": (0, 0, 1, 0, 0,   0), "SSA":(0, 0, 2, 0, 0,   0),
}
COMPOUND = {"M4": {"M2": 2}, "MS4": {"M2": 1, "S2": 1}, "MN4": {"M2": 1, "N2": 1}, "M6": {"M2": 3}}

def astro(t_days):
    """t_days: days since 2000-01-01 12:00 UTC (J2000)"""
    s = 218.3165 + 13.17639648 * t_days
    h = 280.4661 + 0.98564736 * t_days
    p = 83.3535 + 0.11140353 * t_days
    N = 125.0445 - 0.05295377 * t_days
    p1 = 282.9384 + 0.0000470684 * t_days
    hours = ((t_days + 0.5) % 1.0) * 24.0
    T = 15.0 * hours + 180.0
    # T is hour angle of mean sun measured as 15*UT - 180 + ... ; Schureman: T = 180 + 15*UT
    return T, s, h, p, N, p1

def nodal(name, N):
    n = R(N)
    if name in ("M2","N2","2N2","MU2","NU2"):
        return 1.0004 - 0.0373*math.cos(n) + 0.0002*math.cos(2*n), -2.14*math.sin(n)
    if name in ("O1","Q1"):
        return (1.0089 + 0.1871*math.cos(n) - 0.0147*math.cos(2*n) + 0.0014*math.cos(3*n),
                10.80*math.sin(n) - 1.34*math.sin(2*n) + 0.19*math.sin(3*n))
    if name == "K1":
        return (1.0060 + 0.1150*math.cos(n) - 0.0088*math.cos(2*n) + 0.0006*math.cos(3*n),
                -8.86*math.sin(n) + 0.68*math.sin(2*n) - 0.07*math.sin(3*n))
    if name == "K2":
        return (1.0241 + 0.2863*math.cos(n) + 0.0083*math.cos(2*n) - 0.0015*math.cos(3*n),
                -17.74*math.sin(n) + 0.68*math.sin(2*n) - 0.04*math.sin(3*n))
    if name == "J1":
        return (1.1029 + 0.1676*math.cos(n) - 0.0170*math.cos(2*n) + 0.0016*math.cos(3*n),
                -12.94*math.sin(n) + 1.34*math.sin(2*n) - 0.19*math.sin(3*n))
    if name == "L2":
        return 1.0004 - 0.0373*math.cos(n), -2.14*math.sin(n)  # approx: as M2
    return 1.0, 0.0

def arg(name, a):
    T, s, h, p, N, p1 = a
    if name in COMPOUND:
        tot_v = tot_u = 0.0; tot_f = 1.0
        for c, k in COMPOUND[name].items():
            v, f, u = arg(c, a); tot_v += k*v; tot_u += k*u; tot_f *= f**k
        return tot_v, tot_f, tot_u
    c = V[name]
    v = c[0]*T + c[1]*s + c[2]*h + c[3]*p + c[4]*p1 + c[5]
    f, u = nodal(name, N)
    return v, f, u

def height(hc, t_days):
    a = astro(t_days)
    z = 0.0
    for name in CONST:
        if name not in hc: continue
        H, G = hc[name]
        v, f, u = arg(name, a)
        z += f * H * math.cos(R(v + u - G))
    return z
