#!/bin/sh
# The iOS/iPadOS app from a finished build (docs/BUILDING.md "iOS"), run on a Mac with Xcode:
#   pc/tools/package_ios.sh OUT_DIR BUILD_DIR
#     -> OUT_DIR/recvx-enhanced-port-VER-ios-arm64.ipa (Payload/CVX Enhanced Port.app) and ...-debug.tar.gz (the
#        unstripped binary, for atos on a crash report's addresses); from a simulator's build OUT_DIR/CVX Enhanced Port.app
# No disc image, no game data. Signed ad hoc, without entitlements or a provisioning profile: AltStore, SideStore, Sideloadly
# and Xcode sign it with the player's own Apple ID when they install it.
set -eu
root=$(cd "$(dirname "$0")/../.." && pwd)
[ $# -eq 2 ] || { sed -n 2,8p "$0"; exit 2; }
out=$(mkdir -p "$1" && cd "$1" && pwd); build=$(cd "$2" && pwd)
ver=$(sed -n 's/^project(recvx_pc VERSION \([0-9.]*\).*/\1/p' "$root/CMakeLists.txt")
[ -n "$ver" ] || { echo "no version in CMakeLists.txt" >&2; exit 1; }
for f in pc/recvx licenses/imgui.txt; do
    [ -f "$build/$f" ] || { echo "missing $build/$f (build it first)" >&2; exit 1; }
done
case $(vtool -show-build "$build/pc/recvx" | awk '$1 == "platform" { print $2 }') in
    IOS) platform=iPhoneOS ;;
    IOSSIMULATOR) platform=iPhoneSimulator ;;
    *) echo "$build/pc/recvx is not an iOS program" >&2; exit 1 ;;
esac
minos=$(vtool -show-build "$build/pc/recvx" | awk '$1 == "minos" { print $2 }')
n=recvx-enhanced-port-$ver-ios-arm64
stage=$(mktemp -d); trap 'find "$stage" -depth -delete' EXIT
app="$stage/Payload/CVX Enhanced Port.app"
mkdir -p "$app/licenses" "$stage/$n-debug"

cp "$build/pc/recvx" "$app/"
cp "$build/pc/recvx" "$stage/$n-debug/"
strip -S -x "$app/recvx"
cp "$build"/licenses/*.txt "$app/licenses/"
icon() { sips -s format png -z "$1" "$1" "$root/pc/res/recvx-enhanced.ico" --out "$app/$2.png" >/dev/null; }
icon 120 AppIcon60x60@2x
icon 180 AppIcon60x60@3x
icon 152 AppIcon76x76@2x~ipad
icon 167 AppIcon83.5x83.5@2x~ipad

# all ways up (an iPhone never upside down); Documents in the Files app and on a computer (UIFileSharingEnabled, LSSupportsOpeningDocumentsInPlace);
# UILaunchScreen: the whole screen, not a letterboxed old-size one
cat > "$app/Info.plist" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>CFBundleIdentifier</key><string>de.cvxenhanced.recvx</string>
<key>CFBundleName</key><string>CVX Enhanced</string>
<key>CFBundleDisplayName</key><string>CVX Enhanced</string>
<key>CFBundleExecutable</key><string>recvx</string>
<key>CFBundlePackageType</key><string>APPL</string>
<key>CFBundleInfoDictionaryVersion</key><string>6.0</string>
<key>CFBundleShortVersionString</key><string>$ver</string>
<key>CFBundleVersion</key><string>$ver</string>
<key>CFBundleSupportedPlatforms</key><array><string>$platform</string></array>
<key>CFBundleIcons</key><dict><key>CFBundlePrimaryIcon</key><dict><key>CFBundleIconFiles</key><array><string>AppIcon60x60</string></array></dict></dict>
<key>CFBundleIcons~ipad</key><dict><key>CFBundlePrimaryIcon</key><dict><key>CFBundleIconFiles</key><array><string>AppIcon60x60</string><string>AppIcon76x76</string><string>AppIcon83.5x83.5</string></array></dict></dict>
<key>MinimumOSVersion</key><string>$minos</string>
<key>LSRequiresIPhoneOS</key><true/>
<key>UIDeviceFamily</key><array><integer>1</integer><integer>2</integer></array>
<key>UIRequiredDeviceCapabilities</key><array><string>arm64</string></array>
<key>UILaunchScreen</key><dict/>
<key>UISupportedInterfaceOrientations</key><array><string>UIInterfaceOrientationLandscapeRight</string><string>UIInterfaceOrientationLandscapeLeft</string><string>UIInterfaceOrientationPortrait</string></array>
<key>UISupportedInterfaceOrientations~ipad</key><array><string>UIInterfaceOrientationLandscapeRight</string><string>UIInterfaceOrientationLandscapeLeft</string><string>UIInterfaceOrientationPortrait</string><string>UIInterfaceOrientationPortraitUpsideDown</string></array>
<key>UIApplicationSupportsIndirectInputEvents</key><true/>
<key>UIStatusBarHidden</key><true/>
<key>UIFileSharingEnabled</key><true/>
<key>LSSupportsOpeningDocumentsInPlace</key><true/>
<key>CADisableMinimumFrameDurationOnPhone</key><true/>
<key>GCSupportsControllerUserInteraction</key><true/>
<key>GCSupportsGameMode</key><true/>
<key>LSApplicationCategoryType</key><string>public.app-category.action-games</string>
<key>NSLocalNetworkUsageDescription</key><string>Online co-op with a partner in your own network.</string>
</dict></plist>
EOF
plutil -lint -s "$app/Info.plist"
codesign --force --sign - "$app"
codesign --verify --strict "$app"

if [ $platform = iPhoneSimulator ]; then
    [ ! -d "$out/CVX Enhanced Port.app" ] || find "$out/CVX Enhanced Port.app" -depth -delete
    cp -R "$app" "$out/"
    exit
fi
rm -f "$out/$n.ipa"
(cd "$stage" && zip -qry "$out/$n.ipa" Payload)
tar -C "$stage" -czf "$out/$n-debug.tar.gz" "$n-debug"
shasum -a 256 "$out/$n.ipa"
