"""Compares the same eye picture of two fake-session runs, one with head culling and one with SOTC_VR_CULL=game.

    python tools/eye_diff.py run/routes/<head run> run/routes/<game run> 8700 [--out sheet.png]

With culling off the game only draws what its own camera sees, so the two pictures can only agree where the game's own
view lands in the eye: a box around the eye's straight-ahead point (the fake session's eye angles, the game camera's
50.7 x 41.3 degrees, turned by --yaw), taken 20 % smaller because the eye does not sit exactly at the game camera.
Inside it the head-culling picture has to be the same picture (it reaches the eye through the widening's inverse).
"""
import argparse
import sys
from pathlib import Path

import numpy as np
from PIL import Image


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("head", type=Path)
    parser.add_argument("game", type=Path)
    parser.add_argument("frame", type=int)
    parser.add_argument("--yaw", type=float, default=0.0, help="the head's turn to the left in the pictures, degrees")
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    for eye in (0, 1):
        a = np.asarray(Image.open(args.head / f"dumps/vr-eye{eye}-{args.frame:06d}.ppm").convert("RGB"), dtype=np.int16)
        b = np.asarray(Image.open(args.game / f"dumps/vr-eye{eye}-{args.frame:06d}.ppm").convert("RGB"), dtype=np.int16)
        diff = np.abs(a - b).max(axis=2)
        h, w = diff.shape
        # the fake session's eyes: 54 degrees outward, 40 inward, 44 up, 55 down
        left, right = (0.942, 0.698) if eye == 0 else (0.698, 0.942)
        px = w / (np.tan(left) + np.tan(right))
        py = h / (np.tan(0.768) + np.tan(0.960))
        cx, cy = np.tan(left) * px, np.tan(0.768) * py
        yaw = np.radians(args.yaw)  # the head is turned left by this, so the game's view sits to the right in the eye
        half_w, half_h = np.radians(50.7 / 2) * 0.8, np.radians(41.3 / 2) * 0.8
        x0, x1 = int(cx + np.tan(yaw - half_w) * px), int(cx + np.tan(yaw + half_w) * px)
        y0, y1 = int(cy - np.tan(half_h) * py), int(cy + np.tan(half_h) * py)
        x0, x1, y0, y1 = max(0, x0), min(w, x1), max(0, y0), min(h, y1)
        inner = diff[y0:y1, x0:x1]
        outer = np.ones_like(diff, dtype=bool)
        outer[y0:y1, x0:x1] = False
        print(f"eye {eye}: the compared box is x {x0}..{x1} of {w}, y {y0}..{y1} of {h}; inside it "
              f"{100 * (inner > 8).mean():.3f} % of pixels differ by more than 8 of 255 ({100 * (inner > 32).mean():.3f} % by more than 32), "
              f"mean difference {inner.mean():.2f}; outside it {100 * (diff[outer] > 8).mean():.1f} % differ")
        if args.out and eye == 0:
            sheet = Image.new("RGB", (3 * w + 12, h), (60, 60, 60))
            sheet.paste(Image.fromarray(a.astype(np.uint8)), (0, 0))
            sheet.paste(Image.fromarray(b.astype(np.uint8)), (w + 6, 0))
            sheet.paste(Image.fromarray(np.clip(diff * 4, 0, 255).astype(np.uint8)).convert("RGB"), (2 * w + 12, 0))
            sheet.resize((sheet.width // 4, sheet.height // 4)).save(args.out)


if __name__ == "__main__":
    sys.exit(main())
