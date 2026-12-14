"""Check an offline NEON_TRACE=1 capture of a moving Blades preset."""
import argparse
from pathlib import Path

import numpy as np


def measure(path):
    n = path.stat().st_size
    frame_bytes = 48 * 80 * 4 * 4
    if n < 90 * frame_bytes or n % frame_bytes:
        raise ValueError("Expected at least 90 whole RGBA float grids")
    trace = np.memmap(path, dtype="<f4", mode="r").reshape(-1, 48, 80, 4)
    if not np.all(trace[..., 3] == 1):
        raise ValueError("Incomplete grid")
    f = trace[..., :3]
    if not np.isfinite(f).all() or f.min() < .109 or f.max() > 2.262:
        raise ValueError("Invalid inverse distance")
    # Relative to the two independently varying layers behind each sample.
    # Allow for rounding when the shader stores a half-precision result.
    gaps = (-np.diff(f, axis=3)).min(axis=(0, 1, 2))
    if (gaps < [.078, .053]).any():
        raise ValueError(f"Layer order or separation lost {gaps}")
    steps = np.abs(np.diff(f, axis=0)).max(axis=(0, 1, 2))
    if (steps > [.044, .026, .0125]).any():
        raise ValueError(f"One-tick parallax jump {steps}")
    latitude = (np.arange(48) - 23.5) / 24
    dx = np.max(np.abs(np.diff(f, axis=2)) / np.cos(latitude)[:, None, None])
    dy = np.max(np.abs(np.diff(f, axis=1)))
    if dx > .112 or dy > .117:
        raise ValueError(f"Sharp spatial step {dx} {dy}")
    active = f[60:]
    # A stationary field or three constant radii must fail this check.
    spread = np.ptp(active, axis=(1, 2)).max(axis=0)
    change = np.ptp(active, axis=0).max(axis=(0, 1))
    if min(spread[:2]) < .12 or change.max() < .10:
        raise ValueError(f"Insufficient relief or movement {spread} {change}")
    print(f"{path.name}  {len(f)} ticks  spread {spread.round(3)}  "
          f"peak step {steps.round(4)}  spatial {dx:.4f} {dy:.4f}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("trace", type=Path, nargs="+")
    for file in parser.parse_args().trace:
        measure(file)
