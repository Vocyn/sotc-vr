#!/usr/bin/env python3
"""Build the modified game next to the installed port, without writing into it.

    python build/build.py            # everything: flag check, then the three exes
    python build/build.py --check    # only rebuild unmodified port files and compare with the port's own objects

Three exes in build/out, each one step further from stock, so a difference can be traced to its cause:

    relink/game.exe   the stock objects and libraries linked again with the launcher's own link line
    probe/game.exe    the same, plus our hook file (src/vr_probe.cpp)
    vr/game.exe       the same, plus the port files this mod changes, rebuilt here from source: the
                      mod's own copy under port/ where there is one (compiled with PS2X_VR), the port's
                      file otherwise; plus the VR module (src/vr)

The mod's changed copies of port files live in port/, at the same path as under the port's
compiler/source. The flag check always compiles the port's untouched originals.

Host files (the port's runtime and its overrides) are compiled the way the port's release was:
g++ 16.2 from the bundled kit, CMake Release settings (tools/windows/CMakeLists.txt,
PS2Recomp/ps2xRuntime/CMakeLists.txt, tools/desktop/release/runtime_refresh.py).
"""
import argparse
import concurrent.futures
import hashlib
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import tarfile
import time

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "build/out"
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
KIT = PORT / "compiler"
TC = KIT / "toolchain"
SRC = KIT / "source"
RT = SRC / "PS2Recomp/ps2xRuntime"
OVERRIDES = SRC / "game/overrides"

# The port build this project is pinned to (PLAN.md section 8: stay on 1.2.38 until milestone 6).
PIN = {
    "build_id": "a498a90c857ae6361d0d8e92",
    # (game.exe is linked on each player's PC: this PC's was f4cead77...; checked against the port's complete.json)
    "lib/libsotc-windows-base.a": "1b06eca499936f234384b198c59c7402b2087dd5cb784d8dd4acceedbccb86f9",
    "lib/libps2_runtime.a": "77b0765bb6af2ae1b31a7812c8634d613e02cd2993c3ad4d889fce6b2c3dc460",
    "lib/libps2_iop.a": "cf9ceb97ae7b966227a0c3b24e5c815f194609f0ab58cd119b8976367f4cf319",
    "lib/libraylib.a": "c252fa9cd1e82e4123ba9d6fca61caa4155c824e587d6d49425614de62ef734f",
}
STAGE = PORT / "data/builds" / PIN["build_id"] / "gamecore"

# Port files rebuilt from source for game-vr.exe: the ones milestones 1-3 change.
# kind "override" = a member of libsotc-windows-base.a, "runtime" = a member of libps2_runtime.a.
# Not yet possible: native_renderer.cpp and ps2_runtime.cpp include the Vulkan backend's headers,
# which need the Khronos Vulkan headers; the kit leaves those out on purpose.
REBUILT = [
    ("override", OVERRIDES / "sotc_widescreen.cpp"),
    ("override", OVERRIDES / "sotc_native.cpp"),
    ("override", OVERRIDES / "decomp_skeleton.cpp"),
    ("runtime", RT / "src/lib/native/native_renderer_gl.cpp"),
    ("runtime", RT / "src/lib/ps2_pad.cpp"),
]
# Port files milestone 1 will change later. They only go through the flag check for now and are
# not linked, so game-vr.exe keeps using the port's own copies until a milestone needs them.
CHECK_ONLY = [
    ("runtime", RT / "src/lib/Kernel/EeScheduler.cpp"),
    ("runtime", RT / "src/lib/Kernel/Stubs/Pad.cpp"),
]
# Our own files, compiled like the port's overrides.
MOD_SOURCES = [ROOT / "src/vr_probe.cpp"]
# The VR module: only in vr/game.exe.
VR_SOURCES = [ROOT / "src/vr/native_vr.cpp", ROOT / "src/vr/vr_game.cpp", ROOT / "src/vr/vr_body.cpp"]
VR_FLAGS = ["-DPS2X_VR=1", "-I" + str(ROOT / "src/vr"), "-I" + str(ROOT / "thirdparty/openxr/include")]
PORT_COPIES = ROOT / "port"


def port_copy(source):
    """The mod's changed copy of a port file, or None."""
    copy = PORT_COPIES / source.relative_to(SRC)
    return copy if copy.is_file() else None


def vr_headers_key():
    digest = hashlib.sha256()
    for header in sorted([*(ROOT / "src/vr").glob("*.h"), *(ROOT / "src/vr").glob("*.inc")]):
        digest.update(header.read_bytes())
    return digest.hexdigest()


def sha256(path):
    with open(path, "rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def need_port():
    if not (PORT / "compiler").is_dir() or not (PORT / "data").is_dir():
        sys.exit(f"The Shadow of the Colossus PC port (1.2.38) was not found at '{PORT}'. Run install.cmd, "
                 "or put the port's folder (the one holding ShadowOfTheColossusPC.exe) on one line in port-path.txt.")


def check_pin():
    if not (STAGE / "game.exe").exists():
        sys.exit("The port has no game built from a disc yet. Open ShadowOfTheColossusPC.exe once, import your own "
                 "Shadow of the Colossus disc (USA, SCUS-97472) and let it finish building, then run this again.")
    manifest = json.loads((KIT / "manifest.json").read_text(encoding="utf-8"))
    problems = []
    if manifest["build_id"] != PIN["build_id"]:
        problems.append(f"compiler kit build_id is {manifest['build_id']}")
    # (the port links game.exe on each player's PC, so its hash is not the same everywhere: it is checked against the
    # port's own record of the build it made, data/builds/<id>/complete.json; the kit's libraries are the same everywhere)
    record = PORT / "data/builds" / PIN["build_id"] / "complete.json"
    made = json.loads(record.read_text(encoding="utf-8")).get("sha256") if record.exists() else None
    if made and sha256(STAGE / "game.exe") != made:
        problems.append("game.exe is not the one the port built (open the port once to rebuild it)")
    for name, expected in PIN.items():
        if name.startswith("lib/") and sha256(KIT / name) != expected:
            problems.append(f"{name} differs")
    if problems:
        sys.exit("The installed port is not the pinned 1.2.38 build: " + "; ".join(problems))


def unpack_archive(library, destination):
    """Unpack a GNU .a archive (the kit has no ar). Returns the member files in archive order."""
    data = library.read_bytes()
    destination.mkdir(parents=True, exist_ok=True)
    position, names, members = 8, b"", []
    while position + 60 <= len(data):
        header = data[position:position + 60]
        name = header[:16].decode().rstrip()
        size = int(header[48:58])
        body = data[position + 60:position + 60 + size]
        if name == "//":
            names = body
        elif name not in ("/", "/SYM64/"):
            name = names[int(name[1:]):].split(b"/\n")[0].decode() if name[0] == "/" else name.rstrip("/")
            target = destination / Path(name).name
            copy = 1
            while target in members:  # e.g. Kernel/Stubs/Deci2.cpp.obj and Kernel/Syscalls/Deci2.cpp.obj
                copy += 1
                target = destination / f"{Path(name).name}~{copy}"
            if not target.exists() or target.read_bytes() != body:
                target.write_bytes(body)
            members.append(target)
        position += 60 + size + (size & 1)
    return members


def coff_sections(path):
    """{section name: [(sha256 of contents, relocation count), ...]} of a COFF object."""
    data = Path(path).read_bytes()
    _machine, count, _stamp, symbols, symbol_count, optional, _flags = struct.unpack_from("<HHIIIHH", data, 0)
    strings = symbols + 18 * symbol_count
    sections = {}
    for index in range(count):
        offset = 20 + optional + 40 * index
        raw_name = data[offset:offset + 8].rstrip(b"\0")
        _vsize, _vaddr, size, pointer, _prel, _plin, relocations, _nlin, flags = struct.unpack_from("<IIIIIIHHI", data, offset + 8)
        if raw_name.startswith(b"/"):
            start = strings + int(raw_name[1:])
            raw_name = data[start:data.index(b"\0", start)]
        body = data[pointer:pointer + size] if pointer else b""
        sections.setdefault(raw_name.decode(), []).append((hashlib.sha256(body).hexdigest(), relocations, size, flags))
    return sections


def compare_objects(ours, theirs):
    """Compare a rebuilt object with the port's archive member, section by section."""
    a, b = coff_sections(ours), coff_sections(theirs)
    code = lambda flags: bool(flags & 0x20)  # IMAGE_SCN_CNT_CODE
    result = {"sections": 0, "identical": 0, "code_bytes": 0, "code_bytes_identical": 0, "only_ours": [], "only_port": [],
              "different": []}
    for name in sorted(set(a) | set(b)):
        if name not in a:
            result["only_port"].append(name)
            continue
        if name not in b:
            result["only_ours"].append(name)
            continue
        for mine, port in zip(sorted(a[name]), sorted(b[name])):
            result["sections"] += 1
            same = mine[:3] == port[:3]
            result["identical"] += same
            if code(port[3]):
                result["code_bytes"] += port[2]
                result["code_bytes_identical"] += port[2] if same else 0
            if not same:
                result["different"].append(name)
        if len(a[name]) != len(b[name]):
            result["different"].append(name + " (count)")
    return result


def run(arguments, **keywords):
    environment = dict(os.environ)
    system = Path(environment.get("SystemRoot", r"C:\Windows"))
    environment["PATH"] = os.pathsep.join(map(str, (TC / "bin", system / "System32", system)))
    process = subprocess.run(list(map(str, arguments)), env=environment, capture_output=True, text=True, **keywords)
    if process.returncode:
        sys.stderr.write(process.stdout + process.stderr)
        sys.exit(f"FAILED: {' '.join(map(str, arguments[:1]))} ... {arguments[-1]}")
    return process


def host_flags(kind, raylib):
    """The release's compile line for a host file, in CMake's order: defines, includes, flags."""
    flags = [TC / "bin/g++.exe", "--sysroot=" + TC.as_posix(), "-B" + (TC / "bin").as_posix() + "/",
             "-B" + (TC / "lib").as_posix() + "/", "-idirafter", TC / "include",
             # ps2_runtime's PUBLIC definitions with the production options
             # (Vulkan ON, runtime logs ON, aggressive logs OFF, IOP RPC trace OFF).
             # PS2X_VULKAN_OPTIONAL_LOADER and VK_NO_PROTOTYPES come with the desktop Vulkan loader
             # (cmake/DesktopVulkanLoader.cmake).
             "-DPS2X_HAVE_VULKAN=1", "-DPS2X_VULKAN_OPTIONAL_LOADER=1", "-DVK_NO_PROTOTYPES",
             "-DPS2_RUNTIME_LOGS=1", "-DPS2X_ENABLE_IOP_RPC_TRACE=0"]
    if kind == "runtime":
        flags += ["-DPS2X_HAS_FFMPEG=1"]
    else:
        flags += ["-DPS2X_VU1_TRUST_FPU=1"]
    flags += ["-I" + str(RT / "include"), "-I" + str(RT / "src/lib/Kernel"), "-I" + str(SRC / "PS2Recomp/ps2xIOP/include"),
              "-I" + str(raylib / "src"), "-I" + str(raylib / "src/external/glfw/include"),
              "-msse4.1", "-O3", "-DNDEBUG", "-std=gnu++20"]
    if kind != "runtime":
        flags += ["-O2", "-fno-strict-aliasing", "-I" + str(OVERRIDES), "-I" + str(RT / "src/lib")]
    return flags


def build_probe():
    """tools/xr_probe.cpp: the standalone OpenXR check (no game code in it)."""
    (OUT / "tools").mkdir(parents=True, exist_ok=True)
    target = OUT / "tools/xr_probe.exe"
    run([TC / "bin/g++.exe", "--sysroot=" + TC.as_posix(), "-B" + (TC / "bin").as_posix() + "/",
         "-B" + (TC / "lib").as_posix() + "/", "-idirafter", TC / "include", "-std=gnu++20", "-O1",
         "-I" + str(ROOT / "thirdparty/openxr/include"), ROOT / "tools/xr_probe.cpp", "-o", target,
         "-lopengl32", "-lgdi32", "-luser32", "-ladvapi32", "-static"])
    print(f"built {target}")
    return target


def compile_host(kind, source, raylib, objects, extra=()):
    target = objects / (source.name + ".obj")
    stamp = target.with_suffix(".key")
    flags = host_flags(kind, raylib) + list(extra)
    key = hashlib.sha256(json.dumps([list(map(str, flags)), sha256(source),
                                     vr_headers_key() if extra else ""]).encode()).hexdigest()
    if kind != "mod" and target.exists() and stamp.exists() and stamp.read_text() == key:
        return target, False  # port sources are pinned; our own files always rebuild (headers may change)
    run([*flags, "-c", source, "-o", target])
    stamp.write_text(key)
    return target, True


def link(name, inputs, workers):
    """The launcher's link line (desktop/pipeline.py, clang driver with lld)."""
    (OUT / name).mkdir(exist_ok=True)
    response = OUT / name / "link.rsp"
    response.write_text("\n".join(f'"{item.as_posix()}"' if isinstance(item, Path) else item for item in inputs),
                        encoding="utf-8")
    # Always called game.exe: the linker writes the file name into the exe (its export table).
    target = OUT / name / "game.exe"
    lld = (TC / "bin/ld.lld.exe").absolute()
    run([TC / "bin/clang++.exe", "--no-default-config", "--target=x86_64-w64-windows-gnu", "-stdlib=libstdc++",
         "--rtlib=libgcc", "--unwindlib=libgcc", "-fuse-ld=lld", "--ld-path=" + lld.as_posix(),
         "--sysroot=" + TC.as_posix(), "-idirafter", TC / "include", "-B" + (TC / "lib").as_posix() + "/",
         f"-Wl,--threads={workers}", "@" + str(response), "-static-libstdc++", "-static-libgcc",
         KIT / "lib/utf8.o", "-Wl,--stack,8388608", "-lwinmm", "-lgdi32", "-lopengl32", "-lshell32", "-lole32",
         "-luuid", "-lws2_32", "-pthread", "-o", target])
    return target


def stamp_free_difference(a, b):
    """Bytes that differ between two exes, not counting the link time stamp and the .buildid section."""
    a, b = Path(a).read_bytes(), Path(b).read_bytes()
    if len(a) != len(b):
        return abs(len(a) - len(b))
    pe = struct.unpack_from("<I", a, 0x3C)[0]
    count, optional = struct.unpack_from("<H", a, pe + 6)[0], struct.unpack_from("<H", a, pe + 20)[0]
    skip = [(pe + 8, pe + 12)]
    for index in range(count):
        offset = pe + 24 + optional + 40 * index
        if a[offset:offset + 8].rstrip(b"\0") == b".buildid":
            size, pointer = struct.unpack_from("<II", a, offset + 16)
            skip.append((pointer, pointer + size))
    a, b = bytearray(a), bytearray(b)
    for start, end in skip:
        a[start:end] = b[start:end] = bytes(end - start)
    if a == b:
        return 0
    return sum(x != y for x, y in zip(a, b))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--check", action="store_true", help="only the flag check")
    parser.add_argument("--vr-out", default="vr", help="folder under build/out for the VR exe (another name while vr/game.exe is running)")
    parser.add_argument("--jobs", type=int, default=min(8, os.cpu_count() or 4))
    parser.add_argument("--probe", action="store_true", help="only build tools/xr_probe.cpp (the OpenXR check)")
    args = parser.parse_args()
    need_port()
    if args.probe:
        build_probe()
        return 0
    started = time.monotonic()
    check_pin()
    OUT.mkdir(parents=True, exist_ok=True)

    raylib = OUT / "raylib"
    if not (raylib / "src/raylib.h").is_file():
        with tarfile.open(KIT / "upstream/raylib.tar.gz") as archive:
            archive.extractall(OUT, filter="data")
    base_members = unpack_archive(KIT / "lib/libsotc-windows-base.a", OUT / "port-base")
    runtime_members = unpack_archive(KIT / "lib/libps2_runtime.a", OUT / "port-runtime")
    port_object = {member.name: member for member in base_members + runtime_members}
    if any("~" in member.name for member in base_members):
        sys.exit("libsotc-windows-base.a has members with the same name; they cannot be linked as loose objects")

    objects = OUT / "obj"
    objects.mkdir(exist_ok=True)
    checked = REBUILT + CHECK_ONLY
    jobs = ([(kind, source) for kind, source in REBUILT] + [("check", source) for _, source in CHECK_ONLY]
            + [("mod", source) for source in MOD_SOURCES])
    # The VR build's own objects: the changed copies of port files and the VR module.
    vr_objects = OUT / "obj-vr"
    vr_objects.mkdir(exist_ok=True)
    copies = [(kind, port_copy(source), source) for kind, source in checked if port_copy(source)]
    vr_jobs = ([(kind, copy, VR_FLAGS + ["-I" + str(original.parent)]) for kind, copy, original in copies]
               + [("mod", source, VR_FLAGS) for source in VR_SOURCES if source.is_file()])
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
        futures = [pool.submit(compile_host, "runtime" if job[0] == "check" else job[0], job[1], raylib, objects)
                   for job in jobs]
        vr_futures = ([] if args.check else
                      [pool.submit(compile_host, job[0], job[1], raylib, vr_objects, job[2]) for job in vr_jobs])
        built = [future.result() for future in futures]
        vr_built = [future.result() for future in vr_futures]
    print(f"compiled {sum(fresh for _, fresh in built)} of {len(built)} files "
          f"({time.monotonic() - started:.0f} s)", flush=True)

    # Flag check: an unmodified port file rebuilt here must come out as the port's own object.
    report, matched = {}, True
    for (kind, source), (obj, _fresh) in zip(checked, built):
        result = compare_objects(obj, port_object[obj.name])
        result["modified"] = False
        report[source.name] = result
        exact = result["identical"] == result["sections"] and not result["only_ours"] and not result["only_port"]
        matched &= exact
        print(f"  {source.name:26} {kind:8} {result['identical']}/{result['sections']} sections identical, "
              f"code {result['code_bytes_identical']}/{result['code_bytes']} bytes"
              + ("" if exact else f"  DIFFERENT: {(result['different'] + result['only_ours'] + result['only_port'])[:6]}"),
              flush=True)
    (OUT / "flag-check.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print("flag check: " + ("every rebuilt file is identical to the port's object" if matched
                            else "DIFFERENCES, see build/out/flag-check.json"), flush=True)
    if args.check:
        return 0 if matched else 1

    stock = [line.strip() for line in (STAGE / "link.rsp").read_text(encoding="utf-8").splitlines() if line.strip()]
    # The port wrote its link list with the folder it was in when it built the game. If the port has been moved or
    # renamed since (or is reached by another path), those paths are rebased onto where the port is now.
    recorded = next((line.strip('"').split("/compiler/lib/")[0] for line in stock
                     if line.startswith('"') and "/compiler/lib/libsotc-windows-base.a" in line), None)
    here = PORT.absolute().as_posix()

    def as_item(line):
        if not line.startswith('"'):
            return line
        path = line.strip('"')
        if recorded and path.lower().startswith(recorded.lower() + "/"):
            path = here + path[len(recorded):]
        return Path(path)

    stock_items = [as_item(line) for line in stock]
    mod_objects = [obj for (kind, _), (obj, _fresh) in zip(jobs, built) if kind == "mod"]
    rebuilt = {obj.name: obj for (kind, _), (obj, _fresh) in zip(jobs, built) if kind not in ("mod", "check")}
    # For vr/game.exe the mod's changed copies replace the port's files, and the VR module is added.
    vr_rebuilt = dict(rebuilt)
    vr_mod_objects = list(mod_objects)
    for (kind, source, _extra), (obj, _fresh) in zip(vr_jobs, vr_built):
        if kind == "mod":
            vr_mod_objects.append(obj)
        else:
            vr_rebuilt[obj.name] = obj
            print(f"  vr build uses the mod's copy of {source.relative_to(PORT_COPIES).as_posix()}")

    # (a) stock inputs, stock link line
    relink = link("relink", stock_items, args.jobs)
    # (b) plus our hook file, after the port's own objects so the port's overrides register first
    probe = link("probe", stock_items + mod_objects, args.jobs)
    # (c) the base library as loose objects in archive order (the same as --whole-archive), with the
    #     rebuilt ones swapped in; rebuilt runtime objects go before the libraries so the linker
    #     never pulls the archive's copy.
    base_library = KIT / "lib/libsotc-windows-base.a"
    items = []
    for item in stock_items:
        if item in ("-Wl,--whole-archive", "-Wl,--no-whole-archive"):
            continue
        if item == base_library:
            items += [vr_rebuilt.get(member.name, member) for member in base_members]
            items += vr_mod_objects
            items += [obj for name, obj in vr_rebuilt.items() if name in {m.name for m in runtime_members}]
            continue
        items.append(item)
    if base_library not in stock_items:
        sys.exit("The stock link line no longer names libsotc-windows-base.a")
    vr = link(args.vr_out, items, args.jobs)

    summary = {"port_build_id": PIN["build_id"], "flag_check_identical": matched}
    for exe in (relink, probe, vr):
        summary[exe.parent.name] = {"sha256": sha256(exe), "bytes": exe.stat().st_size}
    summary["stock"] = {"sha256": sha256(STAGE / "game.exe"), "bytes": (STAGE / "game.exe").stat().st_size}
    differing = stamp_free_difference(STAGE / "game.exe", relink)
    summary["relink_bytes_differing_from_stock_outside_stamps"] = differing
    (OUT / "build.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    for name in ("stock", "relink", "probe", args.vr_out):
        print(f"  {name:8} game.exe {summary[name]['bytes']:>10} bytes  {summary[name]['sha256'][:16]}")
    print("relinked stock exe: " + ("identical to the installed one apart from the link time and build id"
                                    if differing == 0 else f"{differing} bytes DIFFER from the installed one"))
    print(f"done in {time.monotonic() - started:.0f} s")
    return 0


if __name__ == "__main__":
    sys.exit(main())
