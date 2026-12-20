"""One line per [vr-perf] window of one or more route logs, side by side by window number.

    python tools/perf_table.py run/routes/a/last-game.log run/routes/b/last-game.log
"""
import re
import sys

FIELDS = (("eye/s", r"eye frames ([\d.]+)/s"), ("miss", r"missed (\d+)"), ("game/s", r"new game frames ([\d.]+)/s"),
          ("busy", r"renderer busy ([\d.]+) ms"), ("gpu", r"gpu ([\d.]+) ms"), ("drawn", r"draws per eye pass (\d+)"),
          ("out", r"left out (\d+)"), ("again", r"pictures sent again (\d+)"), ("eyes", r"eyes ([\d.]+) finish"),
          ("finish", r"finish ([\d.]+) ms"))


def rows(path):
    out = []
    for line in open(path, encoding="utf-8", errors="replace"):
        if "[vr-perf]" in line:
            out.append([(re.search(rx, line) or [None, "-"])[1] for _, rx in FIELDS])
    return out


def main():
    tables = [rows(p) for p in sys.argv[1:]]
    head = "  ".join(f"{name:>6}" for name, _ in FIELDS)
    print(" win | " + " | ".join(head for _ in tables))
    for i in range(max(len(t) for t in tables)):
        cells = ["  ".join(f"{v:>6}" for v in t[i]) if i < len(t) else " " * len(head) for t in tables]
        print(f"{i:4d} | " + " | ".join(cells))


if __name__ == "__main__":
    main()
