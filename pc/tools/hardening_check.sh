#!/bin/bash
# The exploit mitigations of built binaries (cmake/hardening.cmake, docs/BUILDING.md "Hardening flags"): one table row
# per file, exit 1 when one is missing. Static inspection only (readelf, objdump, strings): nothing is run, so Windows
# and Android binaries are checked on Linux too.
#
#   pc/tools/hardening_check.sh build/pc/recvx build-win/pc/recvx.exe build-server/recvx-server ...
#
# ELF: a PIE (ASLR), no executable stack (NX), full RELRO (a GNU_RELRO segment and BIND_NOW), the stack protector
# (__stack_chk_fail) and fortified libc calls: __snprintf_chk or __vsnprintf_chk, which our code brings and a static
# libstdc++ or libc built with FORTIFY does not (the column counts every __*_chk; the level, 2, does not show in a
# binary: cmake/hardening.cmake checks it when configuring). By their symbols, so give the build's
# files: package.sh's stripped copies of the static servers have none left.
# PE: DYNAMICBASE with relocations (x64: HIGH_ENTROPY_VA too), NXCOMPAT, the stack protector and fortified calls (the
# symbols; stripped: the messages of their failure paths, linked only when used), and no import from a toolchain DLL
# (libssp-0.dll, libgcc_s_*.dll, ...).
# The 32-bit game is linked at 0x30000000 on purpose (docs/ARCHITECTURE.md "Data model and memory"): its fixed image is
# shown as "fixed" and accepted, any other image without ASLR fails.
OBJDUMP=${OBJDUMP:-objdump}
[ $# -gt 0 ] || { echo "usage: $0 BINARY..." >&2; exit 2; }
bad=0
printf '%-44s %-7s %-4s %-6s %-7s %-8s %s\n' binary ASLR NX RELRO canary FORTIFY 'toolchain DLLs'
for f in "$@"; do
    [ -f "$f" ] || { echo "$f: no such file" >&2; bad=1; continue; }
    aslr=no nx=no relro=no canary=no fortify=no dlls=-
    if head -c 4 "$f" | grep -q ELF; then
        h=$(readelf -hlW "$f" 2>/dev/null); d=$(readelf -dW "$f" 2>/dev/null); s=$(readelf -sW "$f" 2>/dev/null)
        echo "$h" | grep -q 'Type: *DYN' && aslr=yes
        echo "$h" | grep -q 'LOAD *0x[0-9a-f]* 0x30000000 ' && aslr=fixed
        echo "$h" | grep 'GNU_STACK' | grep -qv 'RWE' && nx=yes
        if echo "$h" | grep -q 'GNU_RELRO'; then
            relro=part
            echo "$d" | grep -Eq 'BIND_NOW|FLAGS_1.*NOW' && relro=full
        fi
        dlls=n/a
        n=$(echo "$s" | grep -Eo '__[a-z0-9_]+_chk\b' | grep -v stack_chk | sort -u | wc -l)
        echo "$s" | grep -Eq '__v?snprintf_chk' && fortify="yes($n)"
    else
        h=$("$OBJDUMP" -p "$f" 2>/dev/null); s=$("$OBJDUMP" -t "$f" 2>/dev/null); relro=n/a
        dc=0x$(echo "$h" | sed -n 's/^DllCharacteristics[[:space:]]*0*\([0-9a-fA-F]*\).*/\1/p'); dc=$((dc))
        if [ $((dc & 0x40)) -ne 0 ] && "$OBJDUMP" -h "$f" | grep -q '\.reloc'; then
            aslr=yes
            echo "$h" | grep -q 'Magic.*020b' && [ $((dc & 0x20)) -eq 0 ] && aslr=low   # (PE32+ without 64-bit ASLR)
        fi
        echo "$h" | grep -Eq '^ImageBase[[:space:]]*0*30000000$' && aslr=fixed
        [ $((dc & 0x100)) -ne 0 ] && nx=yes
        dlls=$(echo "$h" | sed -n 's/^[[:space:]]*DLL Name: //p' | grep -i '^lib' | tr '\n' ' ')
        [ -n "$dlls" ] || dlls=none
        n=$(echo "$s" | grep -Eo '__[a-z0-9_]+_chk\b' | grep -v stack_chk | sort -u | wc -l)
        [ "$n" -gt 0 ] && fortify="yes($n)"
        txt=$(strings -a "$f")
        echo "$txt" | grep -q 'stack smashing detected' && canary=yes
        [ $fortify = no ] && echo "$txt" | grep -q 'buffer overflow detected' && fortify=yes
    fi
    echo "$s" | grep -q '__stack_chk_fail' && canary=yes
    printf '%-44s %-7s %-4s %-6s %-7s %-8s %s\n' "$f" $aslr $nx $relro $canary "$fortify" "$dlls"
    case "$aslr $nx $relro $canary $fortify $dlls" in
        yes\ yes\ full\ yes\ yes*\ n/a|fixed\ yes\ full\ yes\ yes*\ n/a|yes\ yes\ n/a\ yes\ yes*\ none|fixed\ yes\ n/a\ yes\ yes*\ none) ;;
        *) bad=1;;
    esac
done
[ $bad = 0 ] || { echo "hardening_check: a mitigation is missing (cmake/hardening.cmake)" >&2; exit 1; }
