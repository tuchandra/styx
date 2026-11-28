#!/usr/bin/env bash
# Build launcher/ZJLauncher.app (SwiftUI, needs the Xcode command line tools). The app finds the repo by walking up
# from its own location, so keep it inside the repo (or set ZJ_REPO=/path/to/mac-port-spike).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")" && pwd)"
cd "$ROOT"
swift build -c release
BIN="$(swift build -c release --show-bin-path)/ZJLauncher"
APP="$ROOT/ZJLauncher.app"
rm -rf "$APP"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources"
cp "$BIN" "$APP/Contents/MacOS/ZJLauncher"
cp "$ROOT/Info.plist" "$APP/Contents/Info.plist"
printf 'APPL????' > "$APP/Contents/PkgInfo"
codesign --force --sign - "$APP"
echo "Built $APP"
echo "Open with: open \"$APP\""
