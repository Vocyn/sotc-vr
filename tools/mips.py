"""A small R5900 disassembler for reading the game's own functions (the port's tools/disasm.py needs capstone).

Usage: python tools/mips.py <name|0xstart> [0xend]     (reads the port's build folder; nothing is written)

Covers the instructions the game's C code is made of; anything else is shown as its word.
"""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from run import PORT  # the port's folder, as the other tools find it (SOTC_PORT)

PORT = str(PORT)
BUILD = os.path.join(PORT, "data", "builds")
R = "zero at v0 v1 a0 a1 a2 a3 t0 t1 t2 t3 t4 t5 t6 t7 s0 s1 s2 s3 s4 s5 s6 s7 t8 t9 k0 k1 gp sp fp ra".split()


class Elf:
    def __init__(self, path):
        self.d = open(path, "rb").read()
        d = self.d
        phoff, = struct.unpack_from("<I", d, 0x1C)
        phentsize, phnum = struct.unpack_from("<HH", d, 0x2A)
        self.segs = []
        for i in range(phnum):
            t, off, va, pa, fsz, msz = struct.unpack_from("<IIIIII", d, phoff + i * phentsize)
            if t == 1 and fsz:
                self.segs.append((va, off, fsz))

    def read32(self, a):
        for va, off, fsz in self.segs:
            if va <= a < va + fsz:
                return struct.unpack_from("<I", self.d, off + a - va)[0]
        return None


def s16(x):
    return x - 0x10000 if x & 0x8000 else x


def dis(w, pc, names):
    op, rs, rt, rd, sa, fn = w >> 26, (w >> 21) & 31, (w >> 16) & 31, (w >> 11) & 31, (w >> 6) & 31, w & 63
    imm, simm = w & 0xFFFF, s16(w & 0xFFFF)
    br = pc + 4 + (simm << 2)
    if w == 0:
        return "nop"
    if op == 0:
        t = {0x20: "add", 0x21: "addu", 0x22: "sub", 0x23: "subu", 0x24: "and", 0x25: "or", 0x26: "xor", 0x27: "nor", 0x2A: "slt", 0x2B: "sltu",
             0x2D: "daddu", 0x2F: "dsubu", 0x0A: "movz", 0x0B: "movn"}
        if fn in t:
            return f"{t[fn]} {R[rd]}, {R[rs]}, {R[rt]}"
        t = {0x00: "sll", 0x02: "srl", 0x03: "sra", 0x38: "dsll", 0x3A: "dsrl", 0x3B: "dsra", 0x3C: "dsll32", 0x3E: "dsrl32", 0x3F: "dsra32"}
        if fn in t:
            return f"{t[fn]} {R[rd]}, {R[rt]}, {sa}"
        if fn == 0x08:
            return f"jr {R[rs]}"
        if fn == 0x09:
            return f"jalr {R[rs]}"
        if fn in (0x18, 0x19, 0x1A, 0x1B):
            return f"{['mult', 'multu', 'div', 'divu'][fn - 0x18]} {R[rs]}, {R[rt]}"
        if fn in (0x10, 0x12):
            return f"{'mfhi' if fn == 0x10 else 'mflo'} {R[rd]}"
    if op == 1:
        t = {0: "bltz", 1: "bgez", 2: "bltzl", 3: "bgezl"}
        if rt in t:
            return f"{t[rt]} {R[rs]}, 0x{br:08x}"
    if op in (2, 3):
        a = ((pc + 4) & 0xF0000000) | ((w & 0x3FFFFFF) << 2)
        return f"{'j' if op == 2 else 'jal'} 0x{a:08x}" + (f"   ; {names[a]}" if a in names else "")
    t = {4: "beq", 5: "bne", 0x14: "beql", 0x15: "bnel"}
    if op in t:
        return f"{t[op]} {R[rs]}, {R[rt]}, 0x{br:08x}"
    t = {6: "blez", 7: "bgtz", 0x16: "blezl", 0x17: "bgtzl"}
    if op in t:
        return f"{t[op]} {R[rs]}, 0x{br:08x}"
    t = {8: "addi", 9: "addiu", 0x0A: "slti", 0x0B: "sltiu", 0x18: "daddi", 0x19: "daddiu"}
    if op in t:
        return f"{t[op]} {R[rt]}, {R[rs]}, {simm}"
    t = {0x0C: "andi", 0x0D: "ori", 0x0E: "xori"}
    if op in t:
        return f"{t[op]} {R[rt]}, {R[rs]}, 0x{imm:x}"
    if op == 0x0F:
        return f"lui {R[rt]}, 0x{imm:x}"
    t = {0x20: "lb", 0x21: "lh", 0x23: "lw", 0x24: "lbu", 0x25: "lhu", 0x27: "lwu", 0x28: "sb", 0x29: "sh", 0x2B: "sw", 0x37: "ld", 0x3F: "sd",
         0x1E: "lq", 0x1F: "sq"}
    if op in t:
        return f"{t[op]} {R[rt]}, {simm}({R[rs]})"
    if op in (0x31, 0x39):
        return f"{'lwc1' if op == 0x31 else 'swc1'} f{rt}, {simm}({R[rs]})"
    if op == 0x11:
        if rs == 0:
            return f"mfc1 {R[rt]}, f{rd}"
        if rs == 4:
            return f"mtc1 {R[rt]}, f{rd}"
        if rs == 8:
            return f"{['bc1f', 'bc1t', 'bc1fl', 'bc1tl'][rt & 3]} 0x{br:08x}"
        if rs == 0x10:
            ft, fs, fd = rt, rd, sa
            t = {0: "add.s", 1: "sub.s", 2: "mul.s", 3: "div.s", 0x18: "adda.s", 0x1A: "mula.s", 0x1C: "madd.s", 0x1D: "msub.s", 0x28: "max.s", 0x29: "min.s"}
            if fn in t:
                return f"{t[fn]} f{fd}, f{fs}, f{ft}"
            t = {4: "sqrt.s", 5: "abs.s", 6: "mov.s", 7: "neg.s", 0x24: "cvt.w.s", 0x16: "rsqrt.s"}
            if fn in t:
                return f"{t[fn]} f{fd}, f{fs}" + (f", f{ft}" if fn in (4, 0x16) else "")
            t = {0x30: "c.f.s", 0x32: "c.eq.s", 0x34: "c.lt.s", 0x36: "c.le.s"}
            if fn in t:
                return f"{t[fn]} f{fs}, f{ft}"
        if rs == 0x14 and fn == 0x20:
            return f"cvt.s.w f{sa}, f{rd}"
    return f".word 0x{w:08x}"


def main():
    builds = [os.path.join(BUILD, b) for b in os.listdir(BUILD) if os.path.isdir(os.path.join(BUILD, b))]
    game = os.path.join(builds[0], os.environ.get("SOTC_MODULE", "gamecore"))
    elf = Elf(os.path.join(game, "SOTC.elf"))
    rows = [l.strip().split(",") for l in open(os.path.join(game, "functions.csv")).readlines()[1:]]
    byname = {r[0]: (int(r[1], 16), int(r[2], 16)) for r in rows}
    names = {int(r[1], 16): r[0] for r in rows}
    for l in open(os.path.join(game, "symbols.txt")):
        a, n = l.split()[:2]
        names[int(a, 16)] = n
        byname.setdefault(n, (int(a, 16), 0))
    q = sys.argv[1]
    if q.startswith("0x"):
        lo = int(q, 16)
        hi = int(sys.argv[2], 16) if len(sys.argv) > 2 else lo + 0x100
    else:
        lo, hi = byname[q]
        if len(sys.argv) > 2:
            hi = lo + int(sys.argv[2], 0)
        elif not hi:
            later = sorted(a for a in names if a > lo)
            hi = later[0] if later else lo + 0x100
    for a in range(lo, hi, 4):
        w = elf.read32(a)
        if w is None:
            print(f"{a:08x}: (not in the file)")
            break
        print(f"{a:08x}: {dis(w, a, names)}" + (f"   <{names[a]}>" if a in names and a != lo else ""))


if __name__ == "__main__":
    main()
