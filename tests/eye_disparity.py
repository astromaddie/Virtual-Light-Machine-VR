"""Measure stereo disparity in eye captures. Requires NumPy."""
import argparse
from pathlib import Path
import re

import numpy as np


def pair(path):
    with path.open("rb") as f:
        if f.readline().strip() != b"P6":
            raise ValueError("Expected a binary RGB PPM")
        width, height = map(int, f.readline().split())
        if width != height * 2 or f.readline().strip() != b"255":
            raise ValueError("Expected two square 8-bit RGB views")
        pixels = np.fromfile(f, np.uint8).reshape(height, width, 3)
    return np.split(pixels, 2, axis=1)


def fov(log, eye):
    match = re.search(rf"eye {eye} fov ([.0-9 -]+)", log)
    if not match:
        raise ValueError(f"Missing eye {eye} FOV in session log")
    return np.tan([float(x) for x in match[1].split()])


def shifts(left, right, log):
    # Compare high-contrast features in the central view. Account for the
    # unequal projections first. This assumes parallel, unrectified views
    # like the Frame captures. It isn't a distance or comfort measurement.
    if log:
        fl, fr, ft, fb = fov(log, 0)
        gl, gr, gt, gb = fov(log, 1)
        cols, rows = range(600, 1520, 23), range(230, 1100, 23)
        reach, radius = 60, 7
    else:
        # Neon --capture uses identical FOVs in a 900 px viewport.
        fl, fr, ft, fb = gl, gr, gt, gb = (-1., 1., 1., -1.)
        cols = rows = range(330, 571, 24)
        reach, radius = 29, 12
    size = left.shape[0]
    if size != (2160 if log else 900):
        raise ValueError("Expected 2160 px Frame eyes with a log or 900 px offline eyes")
    luma, other = (eye.mean(2, dtype=np.float32) for eye in (left, right))
    dy, dx = np.mgrid[-radius:radius+1, -radius:radius+1]
    for y in rows:
        for x in cols:
            # Where would the patch land in the other eye at infinity?
            x0 = (fl-gl + x*(fr-fl)/size)*size/(gr-gl)
            y0 = (gt-ft + y*(ft-fb)/size)*size/(gt-gb)
            xs = round(x0) - np.arange(-2, reach)
            ys = round(y0) + np.arange(-3, 4)
            patch = luma[y+dy, x+dx]
            contrast = patch.std()
            if contrast < 6:
                continue
            tiles = other[ys[:, None, None, None]+dy, xs[None, :, None, None]+dx]
            errors = np.abs(tiles-patch).mean((2, 3))
            i, j = np.unravel_index(errors.argmin(), errors.shape)
            best = errors[i, j]
            if best > .52*contrast:
                continue
            # Reject repetitive patterns with a second equally good match.
            errors[:, max(0, j-3):j+4] = np.inf
            if errors.min()-best >= .13*contrast:
                yield x0-xs[j], ys[i]-y0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--log", type=Path, help="Revolution session log for the same run")
    parser.add_argument("--identity", action="store_true", help="Require identical eyes")
    parser.add_argument("--min-spread", type=float, default=0, help="Minimum p95 minus p05 in pixels")
    args = parser.parse_args()
    left, right = pair(args.capture)
    if args.identity and not np.array_equal(left, right):
        raise SystemExit("Identity eyes differ")
    log = args.log.read_text(errors="replace") if args.log else None
    samples = np.array(list(shifts(left, right, log)))
    if len(samples) < 30:
        raise SystemExit("Too few distinct matches")
    low, mid, high = np.percentile(samples[:, 0], [5, 50, 95])
    vertical = np.median(abs(samples[:, 1]))
    print(f"{args.capture.name}  {len(samples)} patches  p05/50/95 {low:.1f}/{mid:.1f}/{high:.1f} px"
          f"  median vertical error {vertical:.2f} px")
    if high-low < args.min_spread or vertical > 1.:
        raise SystemExit("Check the disparity spread and alignment")


if __name__ == "__main__":
    main()
