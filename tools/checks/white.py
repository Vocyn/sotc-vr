# counts near-white pixels in each dumped eye picture (scaled to 1/8 by ffmpeg first), to find stretched white skin
import subprocess, sys, glob, os
ff = os.environ.get("FFMPEG", "ffmpeg")  # (set FFMPEG to the program's path if it is not on PATH)
W, H = 258, 274
out = []
for f in sorted(glob.glob(os.path.join(sys.argv[1], "vr-eye0-*.ppm"))):
    raw = subprocess.run([ff, "-loglevel", "error", "-i", f, "-vf", f"scale={W}:{H}:flags=area", "-f", "rawvideo", "-pix_fmt", "rgb24", "-"], capture_output=True).stdout
    n = 0
    # (the lower 70 % of the picture only: the sky at the top is bright)
    for y in range(int(H * 0.30), H):
        row = raw[y * W * 3:(y + 1) * W * 3]
        n += sum(1 for x in range(0, len(row), 3) if row[x] > 235 and row[x + 1] > 235 and row[x + 2] > 235)
    out.append((os.path.basename(f), n))
big = [o for o in out if o[1] > 150]
print(f"{len(out)} pictures; near-white pixels in the lower 70 %: {sum(n for _, n in out)} in all, {len(big)} pictures with more than 150 (0.3 % of it); the worst: " + ", ".join(f"{a[8:-4]}={n}" for a, n in sorted(out, key=lambda o: -o[1])[:6]))
