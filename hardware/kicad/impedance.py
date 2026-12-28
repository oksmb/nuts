#!/usr/bin/env python3
"""
Quasi-static field solver for the board's fast traces (outer-layer microstrip over the
adjacent plane), so their impedances do not rest on closed-form estimates alone. Rev C is
built on JLC's standard 4-layer stack-up, JLC04161H-7628 (JLC's Economic assembly takes no
other); `--stackup 3313` gives the thin-prepreg JLC04161H-3313 the widths were first sized
for, for comparison.

Finite-volume Laplace solve on a uniform grid of the cross-section: ground plane, the
prepreg, the trace(s) with their copper thickness, conformal solder mask, air above; the
box walls are grounded far away. Capacitance from the field energy with the dielectrics
and in air; Z0 = 1 / (c * sqrt(C * C_air)). Two traces driven +1 / -1 give the odd mode;
Zdiff = 2 * Zodd.

  python3 impedance.py            the board's traces as routed, and a width sweep
  python3 impedance.py --check    a convergence check (grid halved)
  python3 impedance.py --stackup 3313   the same on JLC04161H-3313

Needs numpy and scipy (pip install numpy scipy).
"""
import sys

import numpy as np
import scipy.sparse as sp
import scipy.sparse.linalg as spl

E0, C0 = 8.8541878128e-12, 299792458.0

# stack-up (gen_pcb.py STACKUP; mask: JLC LPI, conformal)
STACKUPS = {"7628": (0.2104, 4.4),   # JLC04161H-7628, JLC's standard 1.6 mm 4-layer (gen_pcb.STACKUP)
            "3313": (0.0994, 4.1)}   # JLC04161H-3313
H, ER = STACKUPS["7628"]            # prepreg between the outer layer and its plane (mm), its er
T = 0.035           # outer copper, 1 oz
MASK_T, MASK_ER = 0.015, 3.8


def _energy(traces, er, mask_er, dx, width, top):
    """traces: [(x centre, width, volts)]. Returns sum(eps_r * |grad phi|^2) * area / dx^2-free."""
    nx, ny = int(round(width / dx)) + 1, int(round(top / dx)) + 1
    x = np.linspace(-width / 2, width / 2, nx)
    y = np.linspace(0, top, ny)
    xc, yc = (x[:-1] + x[1:]) / 2, (y[:-1] + y[1:]) / 2
    X, Y = np.meshgrid(xc, yc, indexing="ij")
    eps = np.ones_like(X)
    eps[Y < H] = er
    copper = np.zeros_like(X, bool)
    mask = (Y >= H) & (Y < H + MASK_T)
    for xc0, w, _v in traces:
        copper |= (np.abs(X - xc0) < w / 2) & (Y > H) & (Y < H + T)
        mask |= (np.abs(X - xc0) < w / 2 + MASK_T) & (Y >= H) & (Y < H + T + MASK_T)
    eps[mask & ~copper] = mask_er
    # node potentials: fixed on the walls, the plane (y = 0) and the conductors
    NX, NY = np.meshgrid(x, y, indexing="ij")
    fixed = np.zeros((nx, ny), bool)
    phi = np.zeros((nx, ny))
    fixed[0, :] = fixed[-1, :] = fixed[:, 0] = fixed[:, -1] = True
    tol = dx * 1e-6
    for xc0, w, v in traces:
        on = (np.abs(NX - xc0) <= w / 2 + tol) & (NY >= H - tol) & (NY <= H + T + tol)
        fixed |= on
        phi[on] = v
    # edge coefficients: mean permittivity of the two cells beside each grid edge
    epad = np.pad(eps, 1, mode="edge")
    ax = (epad[1:-1, :-1] + epad[1:-1, 1:])[:, :] / 2          # edge (i,j)-(i+1,j): cells (i,j-1),(i,j)
    ay = (epad[:-1, 1:-1] + epad[1:, 1:-1]) / 2                # edge (i,j)-(i,j+1): cells (i-1,j),(i,j)
    idx = -np.ones((nx, ny), int)
    free = ~fixed
    idx[free] = np.arange(free.sum())
    rows, cols, vals = [], [], []
    rhs = np.zeros(free.sum())
    diag = np.zeros(free.sum())
    for di, dj, coef in ((1, 0, lambda i, j: ax[i, j]), (-1, 0, lambda i, j: ax[i - 1, j]),
                         (0, 1, lambda i, j: ay[i, j]), (0, -1, lambda i, j: ay[i, j - 1])):
        I, J = np.nonzero(free)
        a = coef(I, J)
        k = idx[I, J]
        n_i, n_j = I + di, J + dj
        diag_add = a
        nb_free = free[n_i, n_j]
        rows.append(k[nb_free])
        cols.append(idx[n_i, n_j][nb_free])
        vals.append(-a[nb_free])
        np.add.at(rhs, k[~nb_free], a[~nb_free] * phi[n_i, n_j][~nb_free])
        np.add.at(diag, k, diag_add)
    n = free.sum()
    A = sp.csr_matrix((np.concatenate(vals + [diag]),
                       (np.concatenate(rows + [np.arange(n)]), np.concatenate(cols + [np.arange(n)]))), shape=(n, n))
    phi[free] = spl.spsolve(A, rhs)
    gx = ((phi[1:, :-1] + phi[1:, 1:]) - (phi[:-1, :-1] + phi[:-1, 1:])) / (2 * dx)
    gy = ((phi[:-1, 1:] + phi[1:, 1:]) - (phi[:-1, :-1] + phi[1:, :-1])) / (2 * dx)
    return float(np.sum(eps * (gx ** 2 + gy ** 2)) * dx * dx)


def z_single(w, dx=0.005, width=3.0, top=1.0):
    tr = [(0.0, w, 1.0)]
    c = E0 * _energy(tr, ER, MASK_ER, dx, width, top)
    ca = E0 * _energy(tr, 1.0, 1.0, dx, width, top)
    return 1 / (C0 * np.sqrt(c * ca))


def z_diff(w, s, dx=0.005, width=3.0, top=1.0):
    off = (w + s) / 2
    tr = [(-off, w, 1.0), (off, w, -1.0)]
    c = E0 * _energy(tr, ER, MASK_ER, dx, width, top) / 2
    ca = E0 * _energy(tr, 1.0, 1.0, dx, width, top) / 2
    return 2 / (C0 * np.sqrt(c * ca))


def main():
    global H, ER
    if "--stackup" in sys.argv:
        H, ER = STACKUPS[sys.argv[sys.argv.index("--stackup") + 1]]
    if "--check" in sys.argv:
        for dx in (0.005, 0.0025):
            print(f"dx {dx}: single 0.18 -> {z_single(0.18, dx):.1f} ohm, "
                  f"diff 0.15/0.15 -> {z_diff(0.15, 0.15, dx):.1f} ohm")
        return
    print(f"stack-up: {H} mm prepreg er {ER}, {T * 1000:.0f} um copper, {MASK_T * 1000:.0f} um mask er {MASK_ER}")
    print("as routed:")
    print(f"  RGMII 0.18 mm:                         {z_single(0.18):5.1f} ohm (50 nominal)")
    for s in (0.35, 0.65):
        print(f"  serial pair 0.15 mm, {s:.2f} mm gap:      {z_diff(0.15, s):5.1f} ohm differential (100 nominal)")
    print(f"  USB D+/D- 0.15 mm, apart (2 x single):  {2 * z_single(0.15):5.1f} ohm differential (90 nominal)")
    print("single-ended width sweep:")
    for w in (0.14, 0.18, 0.25, 0.30, 0.35, 0.40):
        print(f"  w {w:.2f}: {z_single(w):5.1f} ohm")


if __name__ == "__main__":
    main()
