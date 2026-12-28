#!/bin/sh
# Release archives from finished builds (docs/BUILDING.md "Release packages"). No disc image, no game data:
# only the binaries named here and the repository's docs.
#   pc/tools/package.sh OUT_DIR [--linux BUILD_DIR] [--windows BUILD_DIR] [--linux64 BUILD_DIR]
#                               [--windows64 BUILD_DIR] [--linuxarm64 BUILD_DIR] [--windowsarm64 BUILD_DIR]
#                               [--server BUILD_DIR] [--hub BUILD_DIR]
# (no build: only the notes and the checksums, e.g. over archives downloaded into OUT_DIR)
#     --linux     build/  (cmake/linux-i686.cmake)  -> recvx-enhanced-port-VER-linux-i686.tar.gz (+ -debug)
#     --windows   build-win/ (cmake/mingw-i686.cmake) -> recvx-enhanced-port-VER-windows-x86.zip (+ -debug)
#     --linux64   build64/ (-DRECVX_64BIT=ON, experimental) -> recvx-enhanced-port-VER-linux-x86_64.tar.gz (+ -debug)
#     --windows64 build-win64/ (cmake/mingw-x86_64.cmake -DRECVX_64BIT=ON, experimental)
#                                                     -> recvx-enhanced-port-VER-windows-x64.zip (+ -debug)
#     --linuxarm64   build-arm64/ (cmake/linux-aarch64.cmake -DRECVX_64BIT=ON, experimental)
#                                                     -> recvx-enhanced-port-VER-linux-arm64.tar.gz (+ -debug)
#     --windowsarm64 build-winarm64/ (cmake/mingw-aarch64.cmake -DRECVX_64BIT=ON, experimental, never run)
#                                                     -> recvx-enhanced-port-VER-windows-arm64.zip (+ -debug)
#     --server    build-server/ (cmake -S pc/server)  -> recvx-server-VER-linux-x86_64.tar.gz
#     --hub       build-hub/ (cmake -S pc/hub)        -> recvx-hub-VER-linux-x86_64.tar.gz
# Also writes OUT_DIR/RELEASE_NOTES.md and OUT_DIR/SHA256SUMS (over every archive in OUT_DIR); stops when CHANGELOG.md
# has no "## VER" section with text in it (a release needs its notes).
# Each archive carries licenses/: BUILD_DIR/licenses/ (the build copies there the licence texts of what it links,
# cmake/licenses.cmake); without it the archive is not made.
# The -debug archives hold the unstripped binaries, for addr2line on crash-log addresses.
# Tools: strip (STRIP), i686-w64-mingw32-strip (WIN_STRIP) and x86_64-w64-mingw32-strip (WIN64_STRIP; or
# $MINGW_PREFIX/bin), aarch64-linux-gnu-strip (ARM64_STRIP), aarch64-w64-mingw32-strip (WINARM64_STRIP; or
# $LLVM_MINGW/bin), tar, zip, sha256sum.
set -eu
root=$(cd "$(dirname "$0")/../.." && pwd)
[ $# -ge 1 ] || { sed -n 2,26p "$0"; exit 2; }
out=$(mkdir -p "$1" && cd "$1" && pwd); shift
ver=$(sed -n 's/^project(recvx_pc VERSION \([0-9.]*\).*/\1/p' "$root/CMakeLists.txt")
[ -n "$ver" ] || { echo "no version in CMakeLists.txt" >&2; exit 1; }
# the changelog section of this version ("## VER" or "## VER (date)", not "## Unreleased"), checked before any archive
notes=$(awk -v v="$ver" '/^## /{p = $2 == v; next} p' "$root/CHANGELOG.md")
[ -n "$(printf '%s' "$notes" | tr -d ' \t\n')" ] || {
    echo "CHANGELOG.md has no text under \"## $ver\": rename \"## Unreleased\" to \"## $ver (date)\" for a release" >&2; exit 1; }
stage=$(mktemp -d); trap 'rm -rf "$stage"' EXIT
# (recomplauncher.json: RecompLauncher's description of the game, next to the program; docs/BUILDING.md "Release packages")
docs="README.md LICENSE THIRD_PARTY_NOTICES.md CHANGELOG.md docs/USER_GUIDE.md recomplauncher.json"

copy_docs() {   # copy_docs DIR FILES...
    d=$1; shift
    for f in "$@"; do mkdir -p "$d/$(dirname "$f")"; cp "$root/$f" "$d/$f"; done
}
tgz() {   # tgz NAME: stage/NAME -> out/NAME.tar.gz, stable owners and order
    tar -C "$stage" --owner=0 --group=0 --numeric-owner --sort=name -czf "$out/$1.tar.gz" "$1"
}
need() { [ -f "$1" ] || { echo "missing $1 (build it first)" >&2; exit 1; }; }
licenses() {   # licenses BUILD_LICENSES_DIR DIR: the licence texts the build collected -> DIR/licenses/
    [ -n "$(find "$1" -maxdepth 1 -name '*.txt' 2>/dev/null)" ] || { echo "no licence texts in $1 (build the binary first)" >&2; exit 1; }
    mkdir -p "$2/licenses"; cp "$1"/*.txt "$2/licenses/"
}
mods_dirs() {   # mods_dirs DIR: the empty mods/ and mods/textures/ folders, each with a note
    mkdir -p "$1/mods/textures"
    printf '%s\r\n' "Mods: replacement room files and archive entries go here (see docs/USER_GUIDE.md)." \
        "BioRand writes its own folders here: biorand/ (BIORAND LEGACY) and biorand-runs/ (BIORAND)." > "$1/mods/README.txt"
    printf '%s\r\n' "HD texture packs for PCSX2 (SLUS-20184) go here, as they come; each pack in its own folder." \
        "Several packs: number the folders (1_addon, 2_base); the first by name wins." > "$1/mods/textures/README.txt"
}

linux_pkg() {   # linux_pkg BUILD_DIR ARCH [STRIP]
    b=$1/pc/recvx; need "$b"
    n=recvx-enhanced-port-$ver-linux-$2; d=$stage/$n; mkdir -p "$d"
    need "$1/pc/librecvx_biorand.so"   # (native BioRand's generator, loaded at run time: pc/biorand/capi.h)
    ${3:-${STRIP:-strip}} -o "$d/recvx" "$b"
    ${3:-${STRIP:-strip}} -o "$d/librecvx_biorand.so" "$1/pc/librecvx_biorand.so"
    chmod 755 "$d/recvx"
    copy_docs "$d" $docs
    licenses "$1/licenses" "$d"
    mods_dirs "$d"
    tgz "$n"
    mkdir -p "$stage/$n-debug"; cp "$b" "$stage/$n-debug/recvx"; cp "$1/pc/librecvx_biorand.so" "$stage/$n-debug/"; tgz "$n-debug"
}
windows_pkg() {   # windows_pkg BUILD_DIR ARCH STRIP
    b=$1/pc/recvx.exe; need "$b"
    n=recvx-enhanced-port-$ver-windows-$2; d=$stage/$n; mkdir -p "$d"
    need "$1/pc/recvx_biorand.dll"
    "$3" -o "$d/recvx.exe" "$b"
    "$3" -o "$d/recvx_biorand.dll" "$1/pc/recvx_biorand.dll"
    copy_docs "$d" $docs
    licenses "$1/licenses" "$d"
    mods_dirs "$d"
    (cd "$stage" && rm -f "$out/$n.zip" && zip -qrX "$out/$n.zip" "$n")
    mkdir -p "$stage/$n-debug"; cp "$b" "$stage/$n-debug/recvx.exe"; cp "$1/pc/recvx_biorand.dll" "$stage/$n-debug/"
    (cd "$stage" && rm -f "$out/$n-debug.zip" && zip -qrX "$out/$n-debug.zip" "$n-debug")
}
mingw=${MINGW_PREFIX:+$MINGW_PREFIX/bin/}
llvm_mingw=${LLVM_MINGW:+$LLVM_MINGW/bin/}

while [ $# -gt 0 ]; do
    case $1 in
    --linux) linux_pkg "$2" i686 ;;
    --windows) windows_pkg "$2" x86 "${WIN_STRIP:-${mingw}i686-w64-mingw32-strip}" ;;
    --linux64) linux_pkg "$2" x86_64 ;;
    --windows64) windows_pkg "$2" x64 "${WIN64_STRIP:-${mingw}x86_64-w64-mingw32-strip}" ;;
    --linuxarm64) linux_pkg "$2" arm64 "${ARM64_STRIP:-aarch64-linux-gnu-strip}" ;;
    --windowsarm64) windows_pkg "$2" arm64 "${WINARM64_STRIP:-${llvm_mingw}aarch64-w64-mingw32-strip}" ;;
    --server)
        need "$2/recvx-server"; need "$2/recvx-client"
        n=recvx-server-$ver-linux-x86_64; d=$stage/$n; mkdir -p "$d"
        strip -o "$d/recvx-server" "$2/recvx-server"
        strip -o "$d/recvx-client" "$2/recvx-client"
        cp "$root/pc/server/recvx-server.conf.example" "$root/pc/server/recvx-server.service" "$d/"
        copy_docs "$d" README.md LICENSE THIRD_PARTY_NOTICES.md CHANGELOG.md docs/SERVER.md
        licenses "$2/licenses" "$d"
        tgz "$n"
        ;;
    --hub)
        need "$2/recvx-hub"; need "$2/recvx-hub-client"
        n=recvx-hub-$ver-linux-x86_64; d=$stage/$n; mkdir -p "$d"
        strip -o "$d/recvx-hub" "$2/recvx-hub"
        strip -o "$d/recvx-hub-client" "$2/recvx-hub-client"
        cp "$root/pc/hub/recvx-hub.conf.example" "$root/pc/hub/recvx-hub.service" "$d/"
        copy_docs "$d" README.md LICENSE THIRD_PARTY_NOTICES.md CHANGELOG.md docs/HUB.md docs/SERVER.md
        licenses "$2/licenses" "$d"
        tgz "$n"
        ;;
    *) echo "unknown argument $1" >&2; exit 2 ;;
    esac
    shift 2
done

# release notes: the changelog section (above), first start, the AI note of the README
{
    printf '%s\n' "$notes"
    echo
    cat <<EOF
## Requirements / first start

- Your own disc image of *Resident Evil Code: Veronica X*, PS2 NTSC-U, **SLUS-20184** (\`.iso\`).
  No game data is included in these downloads.
- **Windows** (\`recvx-enhanced-port-$ver-windows-x86.zip\`): Windows 10 or later, OpenGL 3.3.
  Unpack and run \`recvx.exe\`.
- **Linux** (\`recvx-enhanced-port-$ver-linux-i686.tar.gz\`): glibc 2.34 or newer and the 32-bit
  (multilib) OpenGL, X11/Wayland and audio libraries. Unpack and run \`./recvx\`.
- On the first start a file selector asks for the disc image; the choice is remembered. Settings
  and saves go to \`save/\` next to the game. F1 opens the settings. See \`docs/USER_GUIDE.md\`.
EOF
    if [ -n "$(find "$out" -maxdepth 1 \( -name '*-linux-x86_64.tar.gz' -o -name '*-windows-x64.zip' \) ! -name '*-debug*' ! -name 'recvx-server-*' ! -name 'recvx-hub-*')" ]; then
        cat <<EOF
- **Experimental 64-bit builds** (\`...-linux-x86_64.tar.gz\`, \`...-windows-x64.zip\`): the same game as a
  64-bit program; on Linux it needs no 32-bit libraries. Saves and co-op work between all builds; the
  32-bit builds above are the tested ones. See "Which build" in \`docs/USER_GUIDE.md\`.
EOF
    fi
    if [ -n "$(find "$out" -maxdepth 1 -name '*-linux-arm64.tar.gz')" ]; then
        cat <<EOF
- **Experimental Linux arm64 build** (\`...-linux-arm64.tar.gz\`): the 64-bit game for 64-bit ARM Linux,
  glibc 2.34 or newer, OpenGL 3.3. Built and its tests run on an arm64 machine; the game itself has been
  played only under emulation. Saves and co-op work with all other builds.
EOF
    fi
    if [ -n "$(find "$out" -maxdepth 1 -name '*-windows-arm64.zip')" ]; then
        cat <<EOF
- **Experimental Windows on Arm build** (\`...-windows-arm64.zip\`, Windows 11 on Arm): built, never run.
EOF
    fi
    if [ -n "$(find "$out" -maxdepth 1 -name '*-android-arm64*.apk')" ]; then
        cat <<EOF
- **Experimental Android build** (\`...-android-arm64_experimental.apk\`): Android 10 or later, arm64, OpenGL ES 3.0
  with 16-bit float render targets. Install the APK, then pick your disc image on the first start. Touch controls
  or a gamepad; BIORAND generates its games on the device, BIORAND LEGACY plays packs generated on a PC. See \`docs/ANDROID.md\`.
EOF
    fi
    # (always: these two are added to the finished release by jobs of their own, build.yml attach-macos and attach-ios)
    cat <<EOF
- **Experimental macOS build** (\`...-macos-arm64.dmg\`): macOS 11 or later on a Mac with an Apple chip.
- **Experimental iPhone and iPad build** (\`...-ios-arm64.ipa\`): iOS 15 or later, installed with your own Apple ID.
  How to install and first start both: \`docs/USER_GUIDE.md\`. These two are built separately and can appear here later
  than the other downloads.
EOF
    cat <<EOF
- Co-op server (\`recvx-server-$ver-linux-x86_64.tar.gz\`): static Linux binary, see \`docs/SERVER.md\`.
EOF
    if [ -n "$(find "$out" -maxdepth 1 -name 'recvx-hub-*')" ]; then
        cat <<EOF
- Co-op hub server (\`recvx-hub-$ver-linux-x86_64.tar.gz\`): static Linux binary, see \`docs/HUB.md\`.
EOF
    fi
    cat <<EOF
- Check downloads with \`sha256sum -c SHA256SUMS\` (not the macOS and iOS ones: GitHub shows their SHA-256 beside them).

EOF
    awk '/^> /{print; q = 1; next} q {exit}' "$root/README.md"
} > "$out/RELEASE_NOTES.md"

(cd "$out" && find . -maxdepth 1 \( -name '*.tar.gz' -o -name '*.zip' -o -name '*.apk' \) | sed 's|^\./||' | sort | xargs -r sha256sum > SHA256SUMS)
for f in "$out"/*.tar.gz; do [ -e "$f" ] && { echo "== $(basename "$f")"; tar -tzvf "$f"; }; done
for f in "$out"/*.zip; do [ -e "$f" ] && { echo "== $(basename "$f")"; unzip -l "$f"; }; done
cat "$out/SHA256SUMS"
