#!/usr/bin/env python3
"""
Signal-integrity estimates behind the stack-up choice (docs/HARDWARE.md 5.1): what the
fast lines do when their impedance is off target, as on JLC's standard stack-up.

  python3 si_check.py            RGMII ringing table and serial-pair eye
  python3 si_check.py --xtalk    also crosstalk between neighbouring RGMII lines (slow: field solves)

Models, all lossless and linear (bounds, not predictions):
- RGMII receive line, the longest (26 mm, ~160 ps): a Thevenin driver (resistance and edge
  swept: the chips' figures are not published; the RGMII spec allows 0.75 ns 20-80 %),
  the line, 4 pF at the MCU pin. Overshoot, ring-back and settling of one rising edge.
- Serial pair, 19 mm (~120 ps, the longest as routed) at 1.25 Gb/s: odd-mode half of a 100 ohm driver and a 100 ohm
  termination (50 ohm each), 0.5 pF at the receiver, PRBS7. Eye height and width.
- Crosstalk: even/odd modes of two 0.18 mm lines from impedance.py; near-end coefficient
  (Ze - Zo) / 2 (Ze + Zo), far-end from the two modes' delay difference over 25 mm.
"""
import sys

import numpy as np


def line(vs, dt, rs, z0, td, rl=None, cl=0.0):
    """Lossless line (method of characteristics) between a source vs behind rs and a load
    of rl (None: open) in parallel with cl. Returns the load voltage."""
    n, k = len(vs), max(1, int(round(td / dt)))
    vf, vb, v2 = np.zeros(n), np.zeros(n), np.zeros(n)
    g, a = (1.0 / rl if rl else 0.0), cl / dt
    for i in range(n):
        vf[i] = z0 / (rs + z0) * vs[i] + (rs - z0) / (rs + z0) * (vb[i - k] if i >= k else 0.0)
        vi = vf[i - k] if i >= k else 0.0
        v2[i] = 0.0 if i == 0 else (2 * vi / z0 + a * v2[i - 1]) / (1 / z0 + g + a)
        vb[i] = v2[i] - vi
    return v2


def rgmii(z0s):
    dt, v = 0.5e-12, 3.3
    t = np.arange(0, 6e-9, dt)
    print("RGMII receive line, 26 mm, 4 pF at the MCU; one rising edge")
    for z0 in z0s:
        for rs in (25, 40, 60):
            cells = []
            for tr in (0.5e-9, 0.75e-9):
                vs = np.clip((t - 0.5e-9) / (tr / 0.6), 0, 1) * v
                w = line(vs, dt, rs, z0, 160e-12, None, 4e-12)
                over = (w.max() - v) / v * 100
                back = (v - w[w.argmax():].min()) / v * 100
                out = np.where(np.abs(w - v) > 0.05 * v)[0]
                cells.append(f"{tr * 1e9:.2f} ns edge: overshoot {over:4.1f} %, ring-back {back:4.1f} %, "
                             f"settled {(t[out[-1]] - 0.5e-9) * 1e9:.2f} ns")
            print(f"  {z0:5.1f} ohm, driver {rs:2d} ohm | " + " | ".join(cells))


def pair(zdiffs):
    dt, ui = 1e-12, 800e-12
    reg, bits = 0x7F, []
    for _ in range(127 * 3):
        b = ((reg >> 6) ^ (reg >> 5)) & 1
        reg = ((reg << 1) | b) & 0x7F
        bits.append(b)
    bits = np.array(bits)
    n = int(len(bits) * ui / dt)
    lvl = np.where(bits[(np.arange(n) * dt / ui).astype(int)] > 0, 0.4, -0.4)
    m = int(ui / dt)
    print("Serial pair, 19 mm at 1.25 Gb/s (PRBS7)")
    for zd in zdiffs:
        cells = []
        for tr in (80e-12, 130e-12):
            k = int(tr / 0.6 / dt)
            vs = np.convolve(lvl, np.ones(k) / k, mode="same")
            w = line(vs, dt, 50.0, zd / 2, 120e-12, 50.0, 0.5e-12)[127 * m:]
            f = w[: (len(w) // m) * m].reshape(-1, m)
            gap = [(c[c > 0].min() - c[c < 0].max()) if (c > 0).any() and (c < 0).any() else -1 for c in f.T]
            cells.append(f"{tr * 1e12:3.0f} ps edges: eye height {max(gap) / 0.4 * 100:5.1f} %, "
                         f"width {sum(g > 0.08 for g in gap) / m * 100:4.1f} % of the bit")
        print(f"  {zd:5.1f} ohm | " + " | ".join(cells))


def xtalk():
    import impedance as imp
    length, tr = 25e-3, 0.5e-9
    print("Two RGMII lines 0.18 mm wide side by side for 25 mm, 0.5 ns edges")
    for name, (h, er) in imp.STACKUPS.items():
        imp.H, imp.ER = h, er
        for pitch in (0.4, 0.6):
            z, e = {}, {}
            for mode, v in (("even", 1.0), ("odd", -1.0)):
                trs = [(-pitch / 2, 0.18, 1.0), (pitch / 2, 0.18, v)]
                c = imp.E0 * imp._energy(trs, imp.ER, imp.MASK_ER, 0.01, 3.0, 1.0) / 2
                ca = imp.E0 * imp._energy(trs, 1.0, 1.0, 0.01, 3.0, 1.0) / 2
                z[mode], e[mode] = 1 / (imp.C0 * np.sqrt(c * ca)), c / ca
            near = (z["even"] - z["odd"]) / (2 * (z["even"] + z["odd"]))
            far = abs(length * (np.sqrt(e["even"]) - np.sqrt(e["odd"])) / imp.C0) / (2 * tr)
            print(f"  {name}, {pitch} mm apart: near-end {near * 100:4.1f} %, far-end {far * 100:4.1f} %")


if __name__ == "__main__":
    rgmii((47.3, 70.5))          # impedance.py: 0.18 mm on JLC04161H-3313 / -7628
    pair((100.0, 138.0, 147.0))  # serial pairs as routed: ~100 ohm on 3313, 138-147 on 7628
    if "--xtalk" in sys.argv:
        xtalk()
