"""Compare two zero-IPD Neon captures of the same preset and tick. Requires NumPy."""
import argparse
from pathlib import Path

import numpy as np

from eye_disparity import pair


def measure(path):
    left, right = pair(path)
    if left.shape != (900, 900, 3) or not np.array_equal(left, right):
        raise SystemExit(f"{path} needs a matching pair of 900 px eyes with VLM_SAME_EYE=1")
    area = left[200:700, 200:700].astype(np.float32)
    edges = np.array([np.diff(area, axis=axis).std() for axis in (1, 0)])
    print(f"{path.name}  RGB mean {area.mean():.2f}  horizontal {edges[0]:.2f}  vertical {edges[1]:.2f}")
    return area.mean(), edges


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("baseline", type=Path)
    parser.add_argument("candidate", type=Path)
    args = parser.parse_args()
    before, low = measure(args.baseline)
    after, high = measure(args.candidate)
    if min(before, after) < 1 or min(low) < 1:
        raise SystemExit("Too little light or detail to compare")
    # An overall gain increase alone should not count as added detail.
    gain = (high / after) / (low / before)
    print(f"Relative to brightness  {gain[0]:.3f}x horizontal  {gain[1]:.3f}x vertical")
    if np.any(gain <= 1):
        raise SystemExit("Expected more local contrast on both axes")


if __name__ == "__main__":
    main()
