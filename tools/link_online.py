#!/usr/bin/env python3
"""ARM9 linker wrapper (used as $(LD)) that moves the online-only code into an overlay.

The co-op code (Wiistero, libdatachannel, libjuice, usrsctp, mbedTLS, dswifi, the DS net glue and the parts of libstdc++ only
they use) is linked at a fixed address at the top of main RAM, in a non-loadable segment that ndstool skips. It is written to
build/nitrogen/online.ovl and only copied into RAM when CO-OP is opened (source/core/overlay.cpp). Single-player keeps about
1.5 MB of RAM that would otherwise hold code it never runs. build/online_refs.txt lists every reference from the resident
program into the overlay; all of them must only run after the overlay is loaded.

  link_online.py <gcc> <link arguments...>
"""
import bisect
import os
import re
import struct
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BLOCKSDS = os.environ.get('BLOCKSDS', '/opt/wonderful/thirdparty/blocksds/core')

OVERLAY_OBJECTS = ('net.cpp.o', 'turn_credentials.cpp.o', 'wifi_setup.cpp.o', 'sctp_limits.cpp.o')
# Whole archives that only online mode uses. libwiistero keeps the members defining --wrap hooks resident (all file IO
# goes through them), and the nds posix / compat helper libraries they call stay resident too.
OVERLAY_ARCHIVES = ('libdatachannel-static.a', 'libjuice-static.a', 'libusrsctp.a', 'libmbedtls.a', 'libmbedx509.a',
                    'libmbedcrypto.a', 'libeverest.a', 'libp256m.a', 'libwiistero.a', 'libdswifi9.a')
SHARED_ARCHIVES = ('libstdc++.a',)  # members reachable only from overlay code move with it
HEAP_END = 0x023F4000  # top of the heap crt0 sets up in DS mode (0x02400000 - 48 KB)

TEXT = '.text .stub .text.* .gnu.linkonce.t.*'
RODATA = '.rodata .rodata.* .gnu.linkonce.r.* .ARM.extab* .gnu.linkonce.armextab.* .gcc_except_table .gcc_except_table.*'
DATA = '.data .data.* .gnu.linkonce.d*'
INIT = '.init_array .init_array.* .ctors .ctors.*'
BSS = '.dynbss .gnu.linkonce.b* .bss .bss.* COMMON'


def run(args, **kw):
    return subprocess.run(args, check=True, **kw)


def tool(gcc, name):
    return re.sub(r'gcc$', name, gcc)


def linked_members(map_path):
    """(archive, member) pairs included by the map's "Archive member included" table."""
    members = []
    with open(map_path, encoding='utf-8', errors='replace') as f:
        text = f.read()
    end = text.find('Discarded input sections')
    for m in re.finditer(r'^(\S+?\.a)\((\S+?)\)', text[:end if end > 0 else None], re.M):
        members.append((m.group(1), m.group(2)))
    return members


def symbols_of(nm, path):
    """{member: (defined, undefined)} for an archive, {None: ...} for an object file."""
    out = run([nm, path], capture_output=True, text=True).stdout
    result, member = {}, None
    for line in out.splitlines():
        if line.endswith(':') and ' ' not in line:
            member = line[:-1]
            continue
        parts = line.split()
        if len(parts) < 2:
            continue
        kind, name = parts[-2], parts[-1]
        defined, undefined = result.setdefault(member, (set(), set()))
        if kind in ('U', 'w', 'v'):
            undefined.add(name)
        elif kind.isupper() or kind in ('u',):
            defined.add(name)
    return result


def classify(gcc, objects, members):
    nm = tool(gcc, 'nm')
    units = {}  # key -> (defined, undefined, in_overlay or None when undecided)
    for obj in objects:
        syms = symbols_of(nm, obj).get(None, (set(), set()))
        units[obj] = (*syms, os.path.basename(obj) in OVERLAY_OBJECTS)
    archives = {}
    for archive, member in members:
        if archive not in archives:
            archives[archive] = symbols_of(nm, archive)
        defined, undefined = archives[archive].get(member, (set(), set()))
        name = os.path.basename(archive)
        if name in OVERLAY_ARCHIVES:
            overlay = not any(s.startswith('__wrap_') for s in defined)
        elif name in SHARED_ARCHIVES:
            overlay = None
        else:
            overlay = False
        units[(name, member)] = (defined, undefined, overlay)

    definers = {}
    for key, (defined, _, overlay) in units.items():
        for s in defined:
            # Prefer resident definitions for symbols defined more than once (COMDAT)
            if s not in definers or units[definers[s]][2] is True:
                definers[s] = key
    reached = set()
    queue = [k for k, u in units.items() if u[2] is False]
    while queue:
        key = queue.pop()
        for s in units[key][1]:
            target = definers.get(s)
            if target is not None and units[target][2] is None and target not in reached:
                reached.add(target)
                queue.append(target)

    overlay = []
    for key, (_, _, in_overlay) in units.items():
        if in_overlay is True or (in_overlay is None and key not in reached):
            overlay.append(f'*{os.path.basename(key)}' if isinstance(key, str) else f'*{key[0]}:{key[1]}')
    return sorted(overlay)


def write_script(out_dir, patterns):
    with open(os.path.join(BLOCKSDS, 'sys', 'crts', 'ds_arm9.ld'), encoding='utf-8') as f:
        script = f.read()

    def inputs(sections):
        return '\n'.join(f'        {p}({sections})' for p in patterns)

    overlay = f'''SECTIONS
{{
    .online __online_base :
    {{
        __online_start = .;
{inputs(TEXT)}
{inputs(RODATA)}
{inputs(DATA)}
        . = ALIGN(4);
        __online_init_start = .;
{chr(10).join(f"        KEEP ({p}({INIT}))" for p in patterns)}
        __online_init_end = .;
        . = ALIGN(32);
        __online_load_end = .;
    }} >online :ovl

    .online_bss __online_load_end (NOLOAD) :
    {{
{inputs(BSS)}
        . = ALIGN(32);
        __online_bss_end = .;
    }} >online :NONE
'''
    script, n = re.subn(r'SECTIONS\s*\{', lambda _: overlay, script, count=1)
    assert n == 1, 'ds_arm9.ld: no SECTIONS block'
    script, n = re.subn(r'PHDRS\s*\{', 'PHDRS {\n    ovl     PT_NULL FLAGS(7);', script, count=1)
    assert n == 1, 'ds_arm9.ld: no PHDRS block'
    script = 'MEMORY { online (rwx) : ORIGIN = 0x02000000, LENGTH = 4M }\n' + script
    ld = os.path.join(out_dir, 'online.ld')
    with open(ld, 'w', encoding='utf-8') as f:
        f.write(script)

    with open(os.path.join(BLOCKSDS, 'sys', 'crts', 'ds_arm9.specs'), encoding='utf-8') as f:
        specs = f.read()
    specs, n = re.subn(r'-T %:getenv\(BLOCKSDS /sys/crts/ds_arm9\.ld\)', '-T ' + ld, specs)
    assert n == 1, 'ds_arm9.specs: linker script option not found'
    spec_path = os.path.join(out_dir, 'online.specs')
    with open(spec_path, 'w', encoding='utf-8') as f:
        f.write(specs)
    return spec_path


def elf_symbols(gcc, elf):
    out = run([tool(gcc, 'nm'), elf], capture_output=True, text=True).stdout
    table = {}
    for line in out.splitlines():
        parts = line.split()
        if len(parts) == 3:
            table[parts[2]] = int(parts[0], 16)
    return table


def report_refs(gcc, elf, start, end, report_path):
    """Writes every relocation in resident code/data that targets the overlay; returns those from static constructors."""
    out = run([tool(gcc, 'readelf'), '-sW', '-rW', elf], capture_output=True, text=True).stdout
    funcs = []
    for line in out.splitlines():
        p = line.split()
        if len(p) >= 8 and p[0].endswith(':') and p[3] in ('FUNC', 'OBJECT'):
            addr, size = int(p[1], 16) & ~1, int(p[2], 0)
            funcs.append((addr, size, p[7]))
    funcs.sort()
    starts = [f[0] for f in funcs]

    def owner(addr):
        i = bisect.bisect_right(starts, addr) - 1
        if i >= 0 and addr < funcs[i][0] + max(funcs[i][1], 4):
            return funcs[i][2]
        return f'0x{addr:08x}'

    refs, ctor_refs, section = set(), [], None
    for line in out.splitlines():
        m = re.match(r"Relocation section '\.rel[a]?(\S+)'", line)
        if m:
            section = m.group(1)
            continue
        if section is None or section.startswith(('.debug', '.ARM.exidx', 'ARM.exidx', '.eh_frame', '.online')):
            continue
        p = line.split()
        if len(p) < 5 or not re.fullmatch(r'[0-9a-f]{8}', p[0]):
            continue
        offset, value = int(p[0], 16), int(p[3], 16) & ~1
        if start <= value < end and not start <= offset < end:
            name = p[4]
            refs.add((section, owner(offset), name))
            if section == '.init_array':
                ctor_refs.append(name)
    with open(report_path, 'w', encoding='utf-8') as f:
        f.writelines(f'{s}\t{o} -> {n}\n' for s, o, n in sorted(refs))
    return ctor_refs


def sort_exidx(elf):
    """Re-sorts the exception index by address. The linker orders it by load address, which leaves the ITCM entries between
    the resident and overlay ones, so the unwinder's binary search would miss functions."""
    with open(elf, 'rb') as f:
        data = bytearray(f.read())
    shoff = struct.unpack_from('<I', data, 0x20)[0]
    shentsize, shnum, shstrndx = struct.unpack_from('<HHH', data, 0x2E)
    sections = [struct.unpack_from('<10I', data, shoff + i * shentsize) for i in range(shnum)]
    names = sections[shstrndx][4]
    name = lambda s: data[names + s[0]:data.index(0, names + s[0])].decode()
    exidx = next(s for s in sections if name(s) in ('ARM.exidx', '.ARM.exidx'))
    addr, offset, size = exidx[3], exidx[4], exidx[5]

    def decode(word, at):
        value = word & 0x7FFFFFFF
        return (at + value - (0x80000000 if value & 0x40000000 else 0)) & 0xFFFFFFFF

    entries = []
    for i in range(0, size, 8):
        func, content = struct.unpack_from('<II', data, offset + i)
        # The second word is EXIDX_CANTUNWIND (1), inline unwind data (bit 31) or a prel31 pointer to .ARM.extab
        extab = None if content == 1 or content & 0x80000000 else decode(content, addr + i + 4)
        entries.append((decode(func, addr + i), extab, content))
    entries.sort(key=lambda e: e[0])
    for i, (func, extab, content) in enumerate(entries):
        at = addr + i * 8
        if extab is not None:
            content = (extab - (at + 4)) & 0x7FFFFFFF
        struct.pack_into('<II', data, offset + i * 8, (func - at) & 0x7FFFFFFF, content)
    with open(elf, 'wb') as f:
        f.write(data)


def main():
    gcc, args = sys.argv[1], sys.argv[2:]
    elf = args[args.index('-o') + 1]
    out_dir = os.path.join(os.path.dirname(elf), 'online')
    os.makedirs(out_dir, exist_ok=True)
    objects = [a for a in args if a.endswith('.o')]
    # Overlay objects go last so COMDAT copies from resident objects win
    ordered = sorted(objects, key=lambda a: os.path.basename(a) in OVERLAY_OBJECTS)
    first = args.index(objects[0])
    args = args[:first] + ordered + [a for a in args[first:] if not a.endswith('.o')]

    probe_map = os.path.join(out_dir, 'probe.map')
    probe = [a for a in args if not a.startswith('-Wl,-Map')]
    probe[probe.index('-o') + 1] = os.path.join(out_dir, 'probe.elf')
    placeholders = ('__online_start', '__online_load_end', '__online_bss_end', '__online_init_start', '__online_init_end')
    run([gcc] + probe + ['-Wl,-Map,' + probe_map] + [f'-Wl,--defsym={s}=0x02200000' for s in placeholders])
    spec = write_script(out_dir, classify(gcc, objects, linked_members(probe_map)))

    link = [('-specs=' + spec) if a.startswith('-specs=') else a for a in args]

    def link_at(base):
        res = subprocess.run([gcc] + link + [f'-Wl,--defsym=__online_base={base:#x}', '-Wl,--emit-relocs'],
                             stderr=subprocess.PIPE, text=True)
        # The overlay is deliberately in a PT_NULL segment so ndstool leaves it out of the ROM's ARM9 binary
        sys.stderr.writelines(l for l in res.stderr.splitlines(True) if "`.online' not in segment" not in l)
        if res.returncode:
            sys.exit(res.returncode)
        return elf_symbols(gcc, elf)

    syms = link_at(0x02200000)
    size = syms['__online_bss_end'] - syms['__online_start']
    base = (HEAP_END - size) & ~31
    syms = link_at(base)
    start, load_end, end = syms['__online_start'], syms['__online_load_end'], syms['__online_bss_end']
    if end > HEAP_END or syms['__end__'] >= start:
        sys.exit(f'online overlay does not fit: program ends {syms["__end__"]:#x}, overlay {start:#x}-{end:#x}')
    sort_exidx(elf)

    ovl_dir = os.path.join(ROOT, 'build', 'nitrogen')
    os.makedirs(ovl_dir, exist_ok=True)
    ovl = os.path.join(ovl_dir, 'online.ovl')
    run([tool(gcc, 'objcopy'), '-O', 'binary', '--only-section=.online', elf, ovl])
    if os.path.getsize(ovl) != load_end - start:
        sys.exit(f'online.ovl is {os.path.getsize(ovl)} bytes, expected {load_end - start}')
    ctor_refs = report_refs(gcc, elf, start, end, os.path.join(ROOT, 'build', 'online_refs.txt'))
    if ctor_refs:
        sys.exit('resident static constructors reference the overlay: ' + ', '.join(ctor_refs))
    print(f'  OVERLAY {(load_end - start) // 1024} KB code/data + {(end - load_end) // 1024} KB bss at {start:#x}; '
          f'{(start - syms["__end__"]) // 1024} KB heap below it')


if __name__ == '__main__':
    main()
