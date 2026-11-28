#!/usr/bin/env python3
"""
asm2c_ptr.py - asm2c output with its operand base registers as host pointers.

asm2c.py binds each C operand of an asm statement to an EE register holding its value as a
32-bit EE address (`opN.sd[0] = (int32_t)(uintptr_t)(expr)`) and addresses memory through
`EE_PTR(opN.w[0] + k)`. That ties the code to 32-bit addresses (docs/ARCHITECTURE.md "What is
still emulated"). Where such a register is only ever a base address - every use is
`(opN.w[0] + (uint32_t)(k))` as the address of a load or store, or an increment of itself by a
constant - this rewrites it as a `char*`:

    ee_reg op0 = {{0}};                           ->  (gone)
    op0.sd[0] = (int32_t)(uintptr_t)(md);         ->  char* const op0 = (char*)(md);
    vu_load_vf(4, EE_PTR((op0.w[0] + (uint32_t)(16))));   ->  vu_load_vf(4, (op0 + (16)));
    R8.sd[0] = EE_LW((op0.w[0] + (uint32_t)(0)));         ->  R8.sd[0] = EE_LWP(op0 + (0));
    op1.sd[0] = (int32_t)(op1.w[0] + (uint32_t)(12));     ->  op1 += (12);

The same addresses, read and written in the same order (ee_asm.h's *P accessors at a host
pointer). Registers used any other way (compared, stored, combined with another register, loaded
from memory) are left as they are.

Usage: asm2c_ptr.py [--dry] file.c ...      (rewrites in place; --dry: counts only; --selftest)
asm2c.py applies it to every block it translates.
"""
import re, sys

K = r'(?P<k>[^()]*(?:\([^()]*\)[^()]*)*)'          # a constant, one level of parentheses (offsetof)

def at(name, k):
    k = k.strip()
    if k in ('0', '-0'):
        return name
    if re.fullmatch(r'-\s*\w+', k):
        return '%s - %s' % (name, k[1:].strip())
    return '%s + %s' % (name, k if re.fullmatch(r'[\w]+|offsetof\([^()]*\)', k) else '(%s)' % k)

def addr_rx(name):
    return r'\(%s\.w\[0\] \+ \(uint32_t\)\(%s\)\)' % (re.escape(name), K)

def convert_block(b, stats):
    inits = re.findall(r'^([ \t]*)(\w+)\.sd\[0\] = \(int32_t\)\(uintptr_t\)\((.*)\);[ \t]*$', b, re.M)
    for indent, name, expr in inits:
        decl = re.search(r'^[ \t]*ee_reg %s = \{\{0\}\};[ \t]*\n' % re.escape(name), b, re.M)
        if not decl or expr.count('(') != expr.count(')') or re.search(r'\+\+|--|\w\s*\(', expr.replace('(uintptr_t)', '')):
            stats['kept'] += 1
            continue
        a = addr_rx(name)
        inc = r'^[ \t]*%s\.sd\[0\] = \(int32_t\)\(%s\.w\[0\] \+ \(uint32_t\)\(%s\)\);[ \t]*$' % (re.escape(name), re.escape(name), K)
        ctx = [
            (r'EE_PTR\(' + a + r'\)', lambda m: at(name, m.group('k')) if m.group('k').strip() == '0' else '(%s)' % at(name, m.group('k'))),
            (r'\b(EE_[LS][BHWD]U?F?)\(' + a, lambda m: '%sP(%s' % (m.group(1), at(name, m.group('k')))),
            (r'\b(ee_ldl|ee_ldr|ee_lq)\(([^,()]+(?:\([^()]*\))?[^,()]*), ' + a + r'\)', lambda m: '%sp(%s, %s)' % (m.group(1), m.group(2), at(name, m.group('k')))),
            (r'\b(ee_sdl|ee_sdr|ee_sq)\(' + a + ',', lambda m: '%sp(%s,' % (m.group(1), at(name, m.group('k')))),
        ]
        body = b.replace(decl.group(0), '', 1)
        initline = '%s%s.sd[0] = (int32_t)(uintptr_t)(%s);' % (indent, name, expr)
        n_inc = len(re.findall(inc, body, re.M))
        new = re.sub(inc, lambda m: re.match(r'[ \t]*', m.group(0)).group(0) + at(name, m.group('k')).replace(name + ' + ', name + ' += ', 1).replace(name + ' - ', name + ' -= ', 1) + ';', body, flags=re.M)
        for rx, f in ctx:
            new = re.sub(rx, f, new)
        rest = new.replace(initline, '', 1)
        rest = re.sub(r'\b%s \+= ' % re.escape(name), '', rest)
        rest = re.sub(r'\b%s\b' % re.escape(name), '', rest) if not re.search(r'\b%s\.' % re.escape(name), rest) and not re.search(r'&%s\b' % re.escape(name), rest) else rest
        if re.search(r'\b%s\b' % re.escape(name), rest):   # some other use: leave it
            stats['kept'] += 1
            continue
        b = new.replace(initline, '%schar*%s %s = (char*)(%s);' % (indent, '' if n_inc else ' const', name, expr), 1)
        stats['converted'] += 1
    return b

def convert(src, stats):
    out, i = [], 0
    for m in re.finditer(r'\{ /\* asm2c \*/', src):
        if m.start() < i:
            continue
        end = src.find('\n#endif', m.end())
        out.append(src[i:m.start()])
        out.append(convert_block(src[m.start():end], stats))
        i = end
    out.append(src[i:])
    return ''.join(out)

def selftest():
    src = """{ /* asm2c */
        ee_reg R8 = {{0}};
        ee_reg op0 = {{0}};
        ee_reg op1 = {{0}};
        ee_reg op2 = {{0}};
        op0.sd[0] = (int32_t)(uintptr_t)(m);
        op1.sd[0] = (int32_t)(uintptr_t)(ps);
        op2.sd[0] = (int32_t)(uintptr_t)(n);
        R8.sd[0] = EE_LW((op1.w[0] + (uint32_t)(offsetof(V, z))));
        vu_load_vf(5, EE_PTR((op0.w[0] + (uint32_t)(16))));
        R8.d[0] = ee_ldl(R8.d[0], (op1.w[0] + (uint32_t)(7)));
        ee_sq((op0.w[0] + (uint32_t)(0)), &R8);
        op1.sd[0] = (int32_t)(op1.w[0] + (uint32_t)(-12));
        R8.sd[0] = (int32_t)(op2.w[0] + R8.w[0]);
    }"""
    st = {'converted': 0, 'kept': 0}
    out = convert_block(src, st)
    for want in ['char* const op0 = (char*)(m);', 'char* op1 = (char*)(ps);', 'EE_LWP(op1 + offsetof(V, z))',
                 'vu_load_vf(5, (op0 + 16));', 'ee_ldlp(R8.d[0], op1 + 7)', 'ee_sqp(op0, &R8)', 'op1 -= 12;',
                 'op2.sd[0] = (int32_t)(uintptr_t)(n);', 'ee_reg op2 = {{0}};']:
        assert want in out, (want, out)
    assert st == {'converted': 2, 'kept': 1}, st
    print('asm2c_ptr selftest ok')

if __name__ == '__main__':
    if '--selftest' in sys.argv:
        selftest(); sys.exit(0)
    dry = '--dry' in sys.argv
    for path in [a for a in sys.argv[1:] if a != '--dry']:
        src = open(path, encoding='latin-1').read()
        stats = {'converted': 0, 'kept': 0}
        new = convert(src, stats)
        print('%s: %d registers as pointers, %d kept' % (path, stats['converted'], stats['kept']))
        if not dry and new != src:
            open(path, 'w', encoding='latin-1').write(new)
