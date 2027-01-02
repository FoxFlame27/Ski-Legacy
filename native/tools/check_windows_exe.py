#!/usr/bin/env python3
"""The finished Windows program, looked at before it is packed (Jan 2 2027, after a version that crashed on every PC):
  - it needs no DLL that Windows itself does not bring (Microsoft's C++ runtime is inside),
  - its main thread has at least 8 MB of stack.
usage: check_windows_exe.py SkiLegacy.exe"""
import struct
import sys

b = open(sys.argv[1], 'rb').read()
pe = struct.unpack_from('<I', b, 0x3c)[0]
assert b[pe:pe + 4] == b'PE\0\0', 'not a Windows program'
sections, opt_size = struct.unpack_from('<H', b, pe + 6)[0], struct.unpack_from('<H', b, pe + 20)[0]
opt = pe + 24
assert struct.unpack_from('<H', b, opt)[0] == 0x20b, 'not a 64-bit program'
stack = struct.unpack_from('<Q', b, opt + 72)[0]
table = opt + opt_size


def at(rva):
    for i in range(sections):
        size, va, raw, ptr = struct.unpack_from('<IIII', b, table + 40 * i + 8)
        if va <= rva < va + max(size, raw):
            return rva - va + ptr
    raise ValueError(hex(rva))


dlls, p = [], at(struct.unpack_from('<I', b, opt + 112 + 8)[0])
while struct.unpack_from('<I', b, p + 12)[0]:
    q = at(struct.unpack_from('<I', b, p + 12)[0])
    dlls.append(b[q:b.index(b'\0', q)].decode())
    p += 20
bad = [d for d in dlls if d.lower().startswith(('msvcp', 'vcruntime', 'concrt', 'vcomp', 'ucrtbase', 'sdl2', 'libstdc', 'libgcc', 'libwinpthread'))]
print(f'stack {stack // 1024} KB, {len(dlls)} DLLs: {", ".join(dlls)}')
if bad:
    print('NOT on every PC:', ', '.join(bad))
if stack < 8 << 20:
    print('too little stack')
sys.exit(1 if bad or stack < 8 << 20 else 0)
