"""Instruction-level difference between an old (26568081) and new (26926980) exe code region of different length.

Usage: python3 -I region_diff.py <old entry> <old end> <new entry> <new end>
Branch, call and RIP-relative operands are replaced by IN (inside the region) or EXT, so moved but otherwise equal
code compares equal. Alignment filler between functions (the bytes after a ret/jmp/int3 up to the next 16-aligned
address, which the protector refills per build) is not decoded. What differs is printed and hashed (the changed instructions, not their offsets): vector_evidence.py
accepts a region whose length changed only when that hash is the reviewed one in reshaped.json.
As a module: diff(oa, oe, na, ne) -> (text lines, sha256 of them).
"""
import difflib, hashlib, sys
from pathlib import Path
sys.path.insert(0, "/home/goose/Documents/Codex/2026-10-22/a-2/work/ffi-comparison/python-deps")
import capstone
from capstone.x86 import X86_OP_IMM, X86_OP_MEM, X86_REG_RIP
H = Path(__file__).resolve().parent; W = H.parent.parent
OLD = (W / "26568081/runtime/images/exe-26568081.bin").read_bytes(); NEW = (H / "images/exe-26926980.bin").read_bytes()
cs = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64); cs.detail = True
ENDS = ("ret", "jmp", "int3")


def target(i):
    for op in i.operands:
        if op.type == X86_OP_IMM and (i.mnemonic.startswith("j") or i.mnemonic == "call"): return op.imm
        if op.type == X86_OP_MEM and op.mem.base == X86_REG_RIP: return i.address + i.size + op.mem.disp
    return None


def sweep(img, start, end, targets):
    """Decode start..end. After a ret/jmp/int3 that does not end on a 16-aligned address the bytes up to the next
    aligned address are filler unless a branch from decoded code lands right there."""
    out = []; at = start
    while at < end:
        i = next(cs.disasm(img[at:min(end, at + 16)], at), None)
        if i is None:
            at += 1; continue
        out.append(i); at = i.address + i.size
        if i.mnemonic in ENDS and at % 16 and at not in targets:
            at = (at | 15) + 1
    return out


def lines(img, start, end):
    targets = set()                                       # grow from nothing: only code that is reached adds targets
    while True:
        more = {t for t in map(target, sweep(img, start, end, targets)) if t is not None} | targets
        if more == targets: break
        targets = more
    out = []
    for i in sweep(img, start, end, targets):
        s = i.op_str; t = target(i)
        if t is not None:
            s = "%s<%s>" % (s.split("0x")[0].split("rip")[0], "IN" if start <= t < end else "EXT")
        out.append((i.address, "%s %s" % (i.mnemonic, s)))
    return out


def diff(oa, oe, na, ne):
    A = lines(OLD, oa, oe); B = lines(NEW, na, ne)
    sm = difflib.SequenceMatcher(None, [x[1] for x in A], [x[1] for x in B], autojunk=False)
    text = []
    for tag, i1, i2, j1, j2 in sm.get_opcodes():
        if tag == "equal": continue
        text.append("@ old +%#x new +%#x" % ((A[i1][0] if i1 < len(A) else oe) - oa, (B[j1][0] if j1 < len(B) else ne) - na))
        text += ["- " + x[1] for x in A[i1:i2]] + ["+ " + x[1] for x in B[j1:j2]]
    return text, hashlib.sha256("\n".join(x for x in text if x[0] != "@").encode()).hexdigest()   # offsets are not hashed


if __name__ == "__main__":
    t, h = diff(*(int(x, 16) for x in sys.argv[1:5]))
    print("\n".join(t)); print("sha256", h)
