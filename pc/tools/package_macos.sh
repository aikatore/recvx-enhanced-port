#!/bin/sh
# The macOS release from a finished build (docs/BUILDING.md "macOS"), run on a Mac with Xcode's command line tools:
#   pc/tools/package_macos.sh OUT_DIR BUILD_DIR
#     -> OUT_DIR/recvx-enhanced-port-VER-macos-arm64.dmg ("CVX Enhanced Port.app", a link to Applications, the docs)
#        and ...-macos-arm64-debug.tar.gz (the unstripped binaries, for atos on a crash report's addresses)
# No disc image, no game data. Signed ad hoc (no Apple account): the player allows the app once in Privacy & Security.
set -eu
root=$(cd "$(dirname "$0")/../.." && pwd)
[ $# -eq 2 ] || { sed -n 2,6p "$0"; exit 2; }
out=$(mkdir -p "$1" && cd "$1" && pwd); build=$(cd "$2" && pwd)
ver=$(sed -n 's/^project(recvx_pc VERSION \([0-9.]*\).*/\1/p' "$root/CMakeLists.txt")
[ -n "$ver" ] || { echo "no version in CMakeLists.txt" >&2; exit 1; }
for f in pc/recvx pc/librecvx_biorand.dylib licenses/imgui.txt; do
    [ -f "$build/$f" ] || { echo "missing $build/$f (build it first)" >&2; exit 1; }
done
n=recvx-enhanced-port-$ver-macos-arm64
stage=$(mktemp -d); trap 'find "$stage" -depth -delete' EXIT
app="$stage/dmg/CVX Enhanced Port.app"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources/licenses" "$stage/dmg/docs" "$stage/icon.iconset" "$stage/$n-debug"

cp "$build/pc/recvx" "$build/pc/librecvx_biorand.dylib" "$app/Contents/MacOS/"
cp "$build/pc/recvx" "$build/pc/librecvx_biorand.dylib" "$stage/$n-debug/"
strip -S -x "$app/Contents/MacOS/recvx" "$app/Contents/MacOS/librecvx_biorand.dylib"
cp "$build"/licenses/*.txt "$app/Contents/Resources/licenses/"
minos=$(vtool -show-build "$app/Contents/MacOS/recvx" | awk '$1 == "minos" { print $2 }')

# the program icon (the .ico's biggest picture) in the sizes a Mac asks for
for s in 16 32 128 256 512; do
    sips -s format png -z $s $s "$root/pc/res/recvx-enhanced.ico" --out "$stage/icon.iconset/icon_${s}x$s.png" >/dev/null
    sips -s format png -z $((s * 2)) $((s * 2)) "$root/pc/res/recvx-enhanced.ico" --out "$stage/icon.iconset/icon_${s}x$s@2x.png" >/dev/null
done
iconutil -c icns -o "$app/Contents/Resources/recvx.icns" "$stage/icon.iconset"

cat > "$app/Contents/Info.plist" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>CFBundleIdentifier</key><string>de.cvxenhanced.recvx</string>
<key>CFBundleName</key><string>CVX Enhanced Port</string>
<key>CFBundleDisplayName</key><string>CVX Enhanced Port</string>
<key>CFBundleExecutable</key><string>recvx</string>
<key>CFBundleIconFile</key><string>recvx</string>
<key>CFBundlePackageType</key><string>APPL</string>
<key>CFBundleInfoDictionaryVersion</key><string>6.0</string>
<key>CFBundleShortVersionString</key><string>$ver</string>
<key>CFBundleVersion</key><string>$ver</string>
<key>CFBundleDocumentTypes</key><array><dict><key>CFBundleTypeName</key><string>PS2 disc image</string><key>CFBundleTypeRole</key><string>Viewer</string><key>LSHandlerRank</key><string>Alternate</string><key>CFBundleTypeExtensions</key><array><string>iso</string><string>chd</string></array></dict></array>
<key>LSMinimumSystemVersion</key><string>$minos</string>
<key>LSApplicationCategoryType</key><string>public.app-category.action-games</string>
<key>NSHighResolutionCapable</key><true/>
<key>NSLocalNetworkUsageDescription</key><string>Online co-op with a partner in your own network.</string>
</dict></plist>
EOF
plutil -lint -s "$app/Contents/Info.plist"
codesign --force --sign - "$app/Contents/MacOS/librecvx_biorand.dylib"
codesign --force --sign - "$app"
codesign --verify --strict --deep "$app"

ln -s /Applications "$stage/dmg/Applications"
cp "$root/README.md" "$root/LICENSE" "$root/THIRD_PARTY_NOTICES.md" "$root/CHANGELOG.md" "$root/docs/USER_GUIDE.md" "$stage/dmg/docs/"
hdiutil create -quiet -ov -volname "CVX Enhanced Port $ver" -srcfolder "$stage/dmg" -fs HFS+ -format UDZO "$out/$n.dmg"
tar -C "$stage" -czf "$out/$n-debug.tar.gz" "$n-debug"
shasum -a 256 "$out/$n.dmg"
