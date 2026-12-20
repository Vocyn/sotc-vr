#!/usr/bin/env python3
"""Compare two route runs made by tools/run.py (needs Pillow).

    python tools/compare.py run/routes/stock-a run/routes/vr [--sheet out.png]

Pictures are paired by game frame (shots/index.txt).
The measure is the port's own (tools/framediff.py): a pixel counts as changed when no pixel of the
other picture within one pixel of it is within 24 levels in every channel, so sub-pixel sway is
not counted while wrong colours, textures or missing geometry are. A picture with more than 1.5 %
changed pixels is flagged.
"""
import argparse
import csv
from pathlib import Path
import re
import statistics
import sys

from PIL import Image, ImageChops

THRESHOLD, FLAG_PERCENT = 24, 1.5


def channel_max(image):
    r, g, b = image.split()
    return ImageChops.lighter(ImageChops.lighter(r, g), b)


def min_neighbour_diff(a, b):
    best = None
    for dy in (-1, 0, 1):
        for dx in (-1, 0, 1):
            d = channel_max(ImageChops.difference(a, ImageChops.offset(b, dx, dy)))
            best = d if best is None else ImageChops.darker(best, d)
    return best


def changed_percent(a, b):
    d = ImageChops.lighter(min_neighbour_diff(a, b), min_neighbour_diff(b, a))
    mask = d.point(lambda v: 255 if v > THRESHOLD else 0)
    return 100.0 * mask.histogram()[255] / (a.size[0] * a.size[1]), mask


def index(run):
    return {int(n): int(f) for n, f in (line.split() for line in (run / "shots/index.txt").read_text().split("\n") if line)}


def timing(run):
    """New pictures per second and the gaps between them over the gameplay part (after the skip)."""
    rows = list(csv.DictReader((run / "presentation.csv").open(newline="", encoding="ascii")))
    rows = [{k: int(v) for k, v in row.items() if k != "renderer"} for row in rows]
    out = {}
    for name, begin, end in (("opening", 3600, 6500), ("gameplay", 7000, 9300)):
        part = [r for r in rows if begin <= r["vblank"] < end]
        if len(part) < 3:
            continue
        seconds = (part[-1]["time_us"] - part[0]["time_us"]) / 1e6
        real = [b["time_us"] for a, b in zip(part, part[1:]) if b["real"] > a["real"]]
        gaps = sorted((b - a) / 1000 for a, b in zip(real, real[1:]))
        pick = lambda q: gaps[min(len(gaps) - 1, int(q * len(gaps)))]
        out[name] = {
            "game_frames_per_s": (part[-1]["submissions"] - part[0]["submissions"]) / seconds,
            "new_pictures_per_s": (part[-1]["real"] - part[0]["real"]) / seconds,
            "vblanks_per_s": (part[-1]["vblank"] - part[0]["vblank"]) / seconds,
            "gap_ms_p50": pick(0.50), "gap_ms_p95": pick(0.95), "gap_ms_p99": pick(0.99), "gap_ms_max": gaps[-1],
            "repeated": part[-1]["repeated"] - part[0]["repeated"], "generated": part[-1]["generated"] - part[0]["generated"],
        }
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("before", type=Path)
    parser.add_argument("after", type=Path)
    parser.add_argument("--sheet", type=Path, help="write a side-by-side picture of the most different captures")
    parser.add_argument("--until-vblank", type=int, help="only captures before this guest VBlank (by presentation.csv)")
    parser.add_argument("--by-vblank", action="store_true",
                        help="pair captures by the guest VBlank their game frame fell on, not by game frame number: for a run "
                             "that started a known number of VBlanks late (the game's clock is the VBlank count)")
    args = parser.parse_args()
    a_index, b_index = index(args.before), index(args.after)
    if args.by_vblank:
        # Replace each capture's game frame by the VBlank that frame was submitted at; the pairing below then
        # matches captures at most 2 VBlanks apart.
        def frame_vblanks(run):
            first = {}
            for r in csv.DictReader((run / "presentation.csv").open(newline="", encoding="ascii")):
                first.setdefault(int(r["submissions"]), int(r["vblank"]))
            return first
        fa, fb = frame_vblanks(args.before), frame_vblanks(args.after)
        a_index = {n: fa[f] for n, f in a_index.items() if f in fa}
        b_index = {n: fb[f] for n, f in b_index.items() if f in fb}
    if args.until_vblank:
        # game frame -> VBlank, from the presentation trace (submissions counts game frames)
        rows = list(csv.DictReader((args.before / "presentation.csv").open(newline="", encoding="ascii")))
        limit = next((int(r["submissions"]) for r in rows if int(r["vblank"]) >= args.until_vblank), None)
        if args.by_vblank:
            limit = args.until_vblank
        if limit is not None:
            a_index = {n: f for n, f in a_index.items() if f < limit}
    # Pair by game frame, not by capture number: a run can miss one capture, and the capture is
    # the first picture shown from frame n on, so it can be a frame late.
    by_frame = sorted((f, n) for n, f in b_index.items())
    pairs, misaligned = [], 0
    for n, frame in sorted(a_index.items()):
        other_frame, other = min(by_frame, key=lambda item: abs(item[0] - frame))
        if abs(other_frame - frame) > 2:
            continue
        misaligned += other_frame != frame
        pairs.append((n, other))
    common = [n for n, _ in pairs]
    results = []
    for n, other in pairs:
        a = Image.open(args.before / f"shots/frame_{n}.png").convert("RGB")
        b = Image.open(args.after / f"shots/frame_{other}.png").convert("RGB")
        if a.size != b.size:
            results.append((n, 100.0, None, other))
            continue
        percent, mask = changed_percent(a, b)
        results.append((n, percent, mask, other))
    flagged = [(n, p) for n, p, _, _ in results if p > FLAG_PERCENT]
    identical = sum(1 for _, p, _, _ in results if p == 0.0)
    values = [p for _, p, _, _ in results]
    print(f"{args.before.name} vs {args.after.name}: {len(common)} captures "
          f"paired by {'VBlank' if args.by_vblank else 'game frame'} (of {len(a_index)} and {len(b_index)}), {misaligned} one or two {'VBlanks' if args.by_vblank else 'frames'} apart")
    print(f"  changed pixels: mean {statistics.mean(values):.3f} %, median {statistics.median(values):.3f} %, "
          f"worst {max(values):.2f} % (capture {max(results, key=lambda r: r[1])[0]}); "
          f"{identical} with no changed pixel; {len(flagged)} over {FLAG_PERCENT} %")
    same = [p for n, p, _, other in results if a_index[n] == b_index[other]]
    if same:
        print(f"  same {'VBlank' if args.by_vblank else 'game frame'} only ({len(same)} captures): mean {statistics.mean(same):.3f} %, "
              f"worst {max(same):.2f} %, {sum(1 for p in same if p > FLAG_PERCENT)} over {FLAG_PERCENT} %")
    if flagged:
        print("  flagged: " + ", ".join(f"{n} (frame {a_index[n]}): {p:.1f} %" for n, p in flagged[:20]))
    for label, run in ((args.before.name, args.before), (args.after.name, args.after)):
        for part, t in timing(run).items():
            print(f"  {label:10} {part:8} {t['game_frames_per_s']:.2f} game frames/s, {t['new_pictures_per_s']:.2f} new pictures/s, "
                  f"gap p50 {t['gap_ms_p50']:.1f} p95 {t['gap_ms_p95']:.1f} p99 {t['gap_ms_p99']:.1f} max {t['gap_ms_max']:.1f} ms, "
                  f"{t['repeated']} repeated, {t['generated']} generated")
        log = (run / "last-game.log").read_text(encoding="utf-8", errors="replace")
        probe = re.findall(r"^\[vr-probe\].*$", log, re.M)
        applied = re.findall(r"applied (\d+) matching override", log)
        print(f"  {label:10} overrides applied: {applied[0] if applied else '?'}, [vr-probe] lines: {len(probe)}")
    if args.sheet:
        worst = sorted(results, key=lambda r: -r[1])[:4]
        tiles = []
        for n, percent, mask, other in worst:
            a = Image.open(args.before / f"shots/frame_{n}.png").convert("RGB")
            b = Image.open(args.after / f"shots/frame_{other}.png").convert("RGB")
            red = Image.new("RGB", a.size, (255, 0, 0))
            marked = Image.composite(red, b.point(lambda v: v // 2), mask) if mask else b
            tiles.append((a, b, marked))
        w, h = tiles[0][0].size
        sheet = Image.new("RGB", (3 * w, len(tiles) * h))
        for row, images in enumerate(tiles):
            for column, image in enumerate(images):
                sheet.paste(image, (column * w, row * h))
        sheet.save(args.sheet)
        print(f"  sheet (before | after | changed pixels in red) of captures {[n for n, _, _, _ in worst]}: {args.sheet}")
    return 1 if flagged else 0


if __name__ == "__main__":
    sys.exit(main())
