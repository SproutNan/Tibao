#!/bin/bash
# Build the reviewable source using your Mac's SDK. No installation or downloads.
set -euo pipefail
cd "$(dirname "$0")"
if [ "$(uname -s)" != Darwin ]; then echo "请在 Mac 上运行。"; exit 1; fi
if ! /usr/bin/xcode-select -p >/dev/null 2>&1; then
  echo "本机编译需要 Apple 命令行工具。可在终端运行 xcode-select --install 后重试。"
  exit 1
fi
out=$(/usr/bin/mktemp -d "$PWD/LocalBuild.XXXXXX")
app="$out/Tibao.app"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources"
echo "1/3  测试识别逻辑"
/usr/bin/xcrun clang -std=c11 -O2 -Wall -Wextra Tests/test.c -o "$out/test"
"$out/test"
/usr/bin/xcrun clang -std=c11 -O2 -Wall -Wextra Tests/everyday.c -o "$out/everyday"
"$out/everyday"
/usr/bin/xcrun clang -std=c11 -O2 -Wall -Wextra Tests/whitelist.c -o "$out/whitelist"
"$out/whitelist"
/usr/bin/xcrun clang -fobjc-arc -O2 Tests/devices.m -framework Carbon -framework Cocoa -framework IOKit -o "$out/devices"
"$out/devices"
/usr/bin/xcrun clang -fobjc-arc Tests/names.m -framework Foundation -o "$out/names"
suite="local.tibao.test.$(/usr/bin/uuidgen)"
"$out/names" "$suite" save
"$out/names" "$suite" read
echo "2/3  用本机的 macOS SDK 编译"
mkdir -p "$app/Contents/Library/LaunchDaemons"
cp Source/local.tibao.KeyboardGuard.Lock16.plist "$app/Contents/Library/LaunchDaemons/"
cp Source/Info.plist "$app/Contents/Info.plist"
cp Source/AppIcon.icns "$app/Contents/Resources/AppIcon.icns"
/usr/bin/xcrun --sdk macosx clang -std=gnu11 -fobjc-arc -Wall -Wextra -O2 \
   -mmacosx-version-min=13.0 -Wno-deprecated-declarations \
   Source/Tibao.m -framework Cocoa -framework ApplicationServices -framework QuartzCore \
   -framework IOKit -framework Carbon -framework CoreGraphics -framework Security -framework SystemConfiguration -framework ServiceManagement -o "$app/Contents/MacOS/Tibao"
echo "3/3  本地签名并验证"
/usr/bin/codesign --options runtime --force --sign - --timestamp=none "$app"
/usr/bin/codesign --verify --deep --strict --verbose=2 "$app"
printf '构建成功。请将这个 App 拖至「应用程序」再打开。\n%s\n' "$app"
