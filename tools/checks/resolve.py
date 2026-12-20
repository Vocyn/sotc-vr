# resolve.py <game.exe> <log>: names the "[vr-stall]   #n game.exe+0x..." lines of a log from the program's own symbol table
import struct, sys, re, bisect
d = open(sys.argv[1], "rb").read()
pe = struct.unpack_from("<I", d, 0x3C)[0]
nsec, _, symptr, nsym, optsz = struct.unpack_from("<HIIIH", d, pe + 6)
sec = pe + 24 + optsz
va = [struct.unpack_from("<I", d, sec + 40 * i + 12)[0] for i in range(nsec)]
strings = symptr + 18 * nsym
syms, i = [], 0
while i < nsym:
    name, value, section, typ, cls, aux = struct.unpack_from("<8sIhHBB", d, symptr + 18 * i)
    if 0 < section <= nsec and cls in (2, 3):
        if name[:4] == b"\0\0\0\0":
            o = strings + struct.unpack_from("<I", name, 4)[0]
            name = d[o:d.index(b"\0", o)]
        else:
            name = name.rstrip(b"\0")
        if not name.startswith(b"."):
            syms.append((va[section - 1] + value, name.decode("latin-1")))
    i += 1 + aux
syms.sort()
keys = [s[0] for s in syms]
# the game's own routines by address (the port's build folder, as tools/mips.py reads it), for the thread table
import os
guest = []
try:
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
    from run import PORT
    builds = os.path.join(str(PORT), "data", "builds")
    for b in os.listdir(builds):
        for module in ("gamecore", "kernel", "loader"):
            f = os.path.join(builds, b, module, "functions.csv")
            if os.path.isfile(f):
                for l in open(f).readlines()[1:]:
                    r = l.strip().split(",")
                    guest.append((int(r[1], 16), int(r[2], 16), r[0]))
    guest.sort()
except Exception as e:
    print("(the game's routine names could not be read:", e, ")")
gkeys = [g[0] for g in guest]
def gname(m):
    a = int(m.group(0), 16)
    k = bisect.bisect_right(gkeys, a) - 1
    if k >= 0 and guest[k][0] <= a < max(guest[k][1], guest[k][0] + 4):
        return f"{m.group(0)} ({guest[k][2]}+0x{a - guest[k][0]:x})"
    return m.group(0)
for line in open(sys.argv[2], encoding="utf-8", errors="replace"):
    if "[vr-stall]" not in line:
        continue
    m = re.search(r"\[vr-stall\]\s+(thread \d+ )?#(\d+) (\S+)\+0x([0-9a-f]+)", line)
    if not m:
        line = line.rstrip()
        if "thread" in line and " at " in line:
            line = re.sub(r"\b[0-9a-f]{8}\b", gname, line)
        print(line[:420])
        continue
    who, off = (m.group(1) or "") + "#" + m.group(2), int(m.group(4), 16)
    if m.group(3).lower() != "game.exe":
        print(f"  {who} {m.group(3)}+0x{off:x}")
        continue
    k = bisect.bisect_right(keys, off) - 1
    print(f"  {who} {syms[k][1]}+0x{off - syms[k][0]:x}" if k >= 0 else f"  {who} game.exe+0x{off:x}")
