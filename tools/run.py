#!/usr/bin/env python3
"""Start the stock or the modified game from this project's own folders.

Nothing is written into the installed port: its exe is only read, and the disc files are
copied once to run/disc because the game writes small files beside them.
Settings, memory card, save states, logs and captures all live under run/<profile>.

    python tools/run.py play                    # the modified build, in a window, your own memory card
    python tools/run.py play --exe stock        # the untouched build, same folders
    python tools/run.py vr                      # the modified build in the headset (OpenXR), same memory card as play
    python tools/run.py vr --fake               # the same eye loop with no headset at all (tests; eye pictures to run/vr/dumps)
    python tools/run.py route --exe stock --label stock-1     # hidden scripted run with captures
    python tools/run.py route --exe build/out/probe/game.exe --label probe-1

The launch recipe is the launcher's own (desktop/model.py: game_environment and launch):
    game.exe <disc>/SCUS_974.72, working folder = the player folder, plus the variables below.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[1]
def find_port():
    """The installed port's folder: SOTC_PORT, else the line in port-path.txt (install.cmd writes it)."""
    env = os.environ.get("SOTC_PORT", "").strip()
    if env:
        return Path(env)
    cfg = ROOT / "port-path.txt"
    if cfg.exists():
        line = cfg.read_text(encoding="utf-8-sig").strip().strip('"')
        if line:
            return Path(line)
    return Path("port-folder-not-set")


PORT = find_port()
BUILD_ID = "a498a90c857ae6361d0d8e92"
STOCK = PORT / "data/builds" / BUILD_ID / "gamecore/game.exe"
STOCK_SHA256 = "f4cead7730f3cb8ceefeec19751c056d48cfc2a674de48d2c48ee2c7253fe856"

# New game from an empty memory card, timed in guest VBlanks so every run passes the same moments:
# the port's own "new game" route (tools/gameplay_fps.sh, tools/linux/capture_gameplay.py) with its
# seconds turned into VBlanks. START twice (logos, title), CROSS through the card prompts and
# New Game, START skips the opening, then Wander walks away from the altar, turns, jumps,
# swings the sword and walks back (the port's route walks straight into the altar and stays there).
ROUTE = (["2100v:START:19v", "2700v:START:19v"]
         + [f"{v}v:CROSS:19v" for v in range(3360, 5401, 120)]
         + ["6600v:START:19v", "7500v:LS_DOWN:600v", "8160v:LS_LEFT:300v", "8520v:TRIANGLE:24v",
            "8700v:SQUARE:24v", "8880v:LS_UP:360v"])
ROUTE_STOP_VBLANK = 9300

# The port's benchmark settings (tools/desktop_render_benchmark.py), with the counter overlay off.
ROUTE_SETTINGS = ("fullscreen=0", "screen=0", "window_resolution=4", "vsync=0", "frame_generation=0",
                  "upscale_fsr=0", "fxaa=0", "cap30=0", "volume=0", "quality_preset=1",
                  "texture_filter=1", "render_scale=1", "show_fps=0", "language=2", "campaign_language=1")
PLAY_SETTINGS = ("fullscreen=0", "screen=3", "window_resolution=6", "vsync=1", "show_fps=1",
                 "language=2", "campaign_language=1")
# In the headset: the picture stays 4:3 (the cutscene screen expects it), and nothing ties the game to the monitor
# (PLAN.md section 6: vsync, frame generation and widescreen off).
VR_SETTINGS = ("fullscreen=0", "screen=0", "window_resolution=4", "vsync=0", "frame_generation=0", "cap30=0",
               "show_fps=1", "language=2", "campaign_language=1")
# Detail for the headset's big eye pictures (the port's own options, F10 in the game changes them):
# texture_filter=6: 16x anisotropic. The default takes the blur level the PS2 picked by distance for a 512 x 448 picture,
#   which leaves far ground and cliffs smeared at 2112 x 2304 an eye.
# model_detail=2: every model at its finest level of detail, however far it is.
VR_DETAIL = ("texture_filter=6", "model_detail=2")


def sha256(path):
    with open(path, "rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def boot_file():
    """Our own copy of the imported disc folder (run/disc, about 2.5 GB, made on first use).

    The game writes three small symbol lists (*.XFF;1.cmd) beside the disc files on every start,
    so pointing it at the port's folder would change the port.
    """
    launcher = json.loads((PORT / "data/launcher.json").read_text(encoding="utf-8"))
    source = PORT / "data" / launcher["disc"]
    if not source.is_file():
        sys.exit(f"Disc boot file not found: {source}")
    copy = ROOT / "run/disc"
    boot = copy / source.name
    if not boot.is_file():
        import shutil
        print(f"Copying the disc folder to {copy} (once) ...", flush=True)
        partial = ROOT / "run/disc.partial"
        if partial.exists():
            shutil.rmtree(partial)
        shutil.copytree(source.parent, partial, ignore=shutil.ignore_patterns("*.cmd", "mc0", "mc1"))
        partial.rename(copy)
    return boot


def environment(profile):
    """The launcher's variables for the USA disc, with every path pointed at our own folder."""
    env = {k: v for k, v in os.environ.items() if not k.startswith(("SOTC_", "PS2X_"))}
    env.update(
        SOTC_NATIVE="1", SOTC_NATIVE_GL="1", SOTC_GRAPHICS_API="opengl",
        PS2X_AUDIO_STREAM_GUEST_CLOCK="1", SOTC_BUTTON_PROMPTS="auto",
        SOTC_INFINITE_HEALTH="0", SOTC_INFINITE_GRIP="0",
        PS2X_GS_THREADS="2", PS2X_STATS="1", LP_NUM_THREADS="2",
        PS2X_MEMCARD_DIR=str(profile / "memcards"),
        PS2X_STATE_DIR=str(profile / "savestates"),
        PS2X_DESKTOP_INPUT=str(profile / "controllers/keyboard-mouse.cfg"),
        SOTC_SHADER="", SOTC_SHADER_STATUS=str(profile / "shader-status.txt"),
        SOTC_TEXTURE_MOD_DIR="", SOTC_TEXTURE_MOD_MAP="", SOTC_TEXTURE_MOD_ALPHA="",
        SOTC_TEXTURE_EXPORT_DIR="",
    )
    database = PORT / "desktop/assets/gamecontrollerdb.txt"
    if database.is_file():
        env["PS2X_GAMEPAD_DATABASE"] = str(database)
    env["PATH"] = str(PORT / "compiler/toolchain/bin") + os.pathsep + env.get("PATH", "")
    return env


def resolve_exe(name):
    if name == "stock":
        # (linked on each PC: checked against the port's own record of the build, not one PC's hash)
        record = STOCK.parents[1] / "complete.json"
        made = json.loads(record.read_text(encoding="utf-8")).get("sha256") if record.exists() else STOCK_SHA256
        if sha256(STOCK) != made:
            sys.exit("The installed game.exe is not the one the port 1.2.38 built. Open the port once to rebuild it.")
        return STOCK
    exe = Path(name)
    exe = exe if exe.is_absolute() else ROOT / exe
    if not exe.is_file():
        sys.exit(f"Not found: {exe}  (run build/build.py first)")
    return exe


def prepare(profile, settings, fresh):
    if fresh and profile.exists():
        import shutil
        shutil.rmtree(profile)
    for name in ("memcards", "savestates", "controllers"):
        (profile / name).mkdir(parents=True, exist_ok=True)
    cfg = profile / "celosia_settings.cfg"
    if fresh or not cfg.exists():
        cfg.write_text("\n".join(settings) + "\n", encoding="ascii")
    else:
        # settings added to the list since the file was made (the player's own changes are kept)
        lines = cfg.read_text(encoding="ascii", errors="replace").split("\n")
        have = {line.partition("=")[0] for line in lines}
        missing = [s for s in settings if s.partition("=")[0] not in have]
        if missing:
            cfg.write_text("\n".join([line for line in lines if line] + missing) + "\n", encoding="ascii")


def need_port():
    if not (PORT / "compiler").is_dir() or not (PORT / "data").is_dir():
        sys.exit(f"The Shadow of the Colossus PC port (1.2.38) was not found at '{PORT}'. Run install.cmd, "
                 "or put the port's folder (the one holding ShadowOfTheColossusPC.exe) on one line in port-path.txt.")


# Runs the notes compare with: their pictures stay.
KEEP_RUNS = {"stock-a", "stock-b", "vr", "flat-2", "yaw22-game", "yaw22-head", "p-md0", "p-md0-old"}


def prune_routes(routes, limit_gb=5.0, young_hours=2.0, dry=False):
    """Hold the test runs' pictures and blank memory cards under limit_gb, the oldest runs' first (they grew to 260 GB by
    2026-12-25). Only <run>/dumps/*.ppm, <run>/shots/*.png and <run>/memcards/*.ps2: logs, run.json and all else stay.
    A run of the last young_hours, one not finished and those in KEEP_RUNS are never touched. SOTC_ROUTES_GB sets the
    limit, 0 for none. Returns (runs, bytes) cleaned."""
    if limit_gb <= 0 or not routes.is_dir():
        return 0, 0
    runs, total = [], 0
    for folder in routes.iterdir():
        meta = folder / "run.json"
        try:
            files = [(f, f.stat().st_size) for sub, kind in (("dumps", "*.ppm"), ("shots", "*.png"), ("memcards", "*.ps2"))
                     for f in (folder / sub).glob(kind)] if meta.is_file() else []
            if not files:
                continue
            size = sum(n for _, n in files)
            total += size
            when = meta.stat().st_mtime
            if folder.name not in KEEP_RUNS and time.time() - when > young_hours * 3600 and "exit_code" in json.loads(meta.read_text(encoding="utf-8")):
                runs.append((when, size, files))
        except (OSError, ValueError):
            continue  # (another run is at work there)
    cleaned = freed = 0
    for _, size, files in sorted(runs, key=lambda run: run[0]):
        if total <= limit_gb * 2**30:
            break
        for f, _ in files:
            try:
                if not dry:
                    f.unlink()
            except OSError:
                pass
        total, freed, cleaned = total - size, freed + size, cleaned + 1
    return cleaned, freed


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("mode", choices=("play", "vr", "route"))
    parser.add_argument("--exe", default="build/out/vr/game.exe", help='"stock" or a path to a built exe')
    parser.add_argument("--label", help="route: name of the run folder under run/routes")
    parser.add_argument("--every", type=int, default=60, help="route: one capture every N game frames")
    parser.add_argument("--stop-vblank", type=int, default=ROUTE_STOP_VBLANK)
    parser.add_argument("--timeout", type=float, default=420)
    parser.add_argument("--visible", action="store_true", help="route: show the window")
    parser.add_argument("--frame-log", action="store_true", help="log every frame's timing (slower; not for comparisons)")
    parser.add_argument("--set", action="append", default=[], metavar="NAME=VALUE", help="extra environment variable")
    parser.add_argument("--cfg", action="append", default=[], metavar="KEY=VALUE", help="route: a line of the settings file, over the list's")
    parser.add_argument("--as-vr", action="store_true", help="route: with play-vr.cmd's settings file, not the benchmark's")
    parser.add_argument("--fake", action="store_true",
                        help="vr or route: the eye loop without any headset (scripted head, pictures to <folder>/dumps)")
    parser.add_argument("--dump-every", type=int, default=0, help="with --fake: eye pictures every N eye frames")
    args = parser.parse_args()
    need_port()

    exe = resolve_exe(args.exe)
    boot = boot_file()
    if args.mode == "play":
        profile = ROOT / "run/play"
        prepare(profile, PLAY_SETTINGS, fresh=False)
        env = environment(profile)
    elif args.mode == "vr":
        profile = ROOT / "run/vr"
        prepare(profile, VR_SETTINGS + VR_DETAIL, fresh=False)
        (ROOT / "run/play/memcards").mkdir(parents=True, exist_ok=True)
        env = environment(profile)
        env.update(SOTC_VR="1", PS2X_MEMCARD_DIR=str(ROOT / "run/play/memcards"))
    else:
        if not args.label:
            parser.error("route needs --label")
        profile = ROOT / "run/routes" / args.label
        base = VR_SETTINGS + VR_DETAIL + ("volume=0", "show_fps=0") if args.as_vr else ROUTE_SETTINGS
        merged = {s.partition("=")[0]: s for s in base + tuple(args.cfg)}  # the last one of a key wins
        prepare(profile, tuple(merged.values()), fresh=True)
        shots = profile / "shots"
        shots.mkdir()
        env = environment(profile)
        env.update(
            PS2X_INPUT_CLOCK="frames", PS2X_INPUT_SCRIPT=";".join(ROUTE),
            PS2X_SNAPSHOT_DIR=str(shots), PS2X_SNAPSHOT_FRAMES=str(args.every),
            PS2X_SNAPSHOT_SECONDS="100000",
            SOTC_BENCHMARK_TRACE=str(profile / "presentation.csv"),
            SOTC_BENCHMARK_STOP_VBLANK=str(args.stop_vblank),
            PS2X_AUDIO_PULL="1",
        )
        if not args.visible:
            env.update(PS2X_HIDDEN_WINDOW="1", PS2X_BACKGROUND_WINDOW="1")
    if args.frame_log:
        env.update(SOTC_FRAME_LOG="1", SOTC_FRAME_LOG_ALL="1")
    if args.fake:
        env.update(SOTC_VR="1", SOTC_VR_FAKE="1", SOTC_VR_FORCE_RENDER="1")
        if args.dump_every:
            env.update(SOTC_VR_DUMP_EVERY=str(args.dump_every), SOTC_VR_DUMP_DIR=str(profile / "dumps"))
    for item in args.set:
        name, _, value = item.partition("=")
        env[name] = value

    log_path = profile / "last-game.log"
    meta = {"exe": str(exe), "exe_sha256": sha256(exe), "boot": str(boot), "mode": args.mode,
            "started": time.strftime("%Y-%m-%d %H:%M:%S"),
            "variables": {k: v for k, v in sorted(env.items()) if k.startswith(("SOTC_", "PS2X_"))}}
    (profile / "run.json").write_text(json.dumps(meta, indent=2) + "\n", encoding="utf-8")
    print(f"{args.mode}: {exe}\n  folder: {profile}", flush=True)
    started = time.monotonic()
    with log_path.open("wb") as log:
        log.write(f"[run.py] exe={exe} sha256={meta['exe_sha256']}\n".encode())
        log.flush()
        flags = subprocess.CREATE_NO_WINDOW if args.mode == "route" else 0
        process = subprocess.Popen([str(exe), str(boot)], cwd=profile, env=env, stdout=log,
                                   stderr=subprocess.STDOUT, creationflags=flags)
        try:
            code = process.wait(timeout=args.timeout if args.mode == "route" else None)
        except subprocess.TimeoutExpired:
            process.kill()
            code = process.wait()
            print("  TIMED OUT and was stopped", flush=True)
        except KeyboardInterrupt:
            process.kill()
            code = process.wait()
    meta.update(exit_code=code, seconds=round(time.monotonic() - started, 1))
    (profile / "run.json").write_text(json.dumps(meta, indent=2) + "\n", encoding="utf-8")
    print(f"  exit code {code} after {meta['seconds']} s, log: {log_path}", flush=True)
    if args.mode == "route":
        cleaned, freed = prune_routes(ROOT / "run/routes", float(os.environ.get("SOTC_ROUTES_GB") or 5))
        if cleaned:
            print(f"  old pictures of {cleaned} runs removed ({freed / 2**30:.1f} GB); their logs stay", flush=True)
    return 0 if code == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
