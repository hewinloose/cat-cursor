#!/usr/bin/env bash
set -euo pipefail

PACKAGE_DIR="$(cd "$(dirname "$0")/.." && pwd)"
ROOT_DIR="$(dirname "$PACKAGE_DIR")"
APP_NAME="CatCursor"
RAW_VERSION="${APP_VERSION:-1.0.0}"
BUNDLE_VERSION="${RAW_VERSION#v}"
BUILD_NUMBER="${APP_BUILD_NUMBER:-1}"
BUNDLE_DIR="$ROOT_DIR/build/${APP_NAME}.app"
CONTENTS_DIR="$BUNDLE_DIR/Contents"
MACOS_DIR="$CONTENTS_DIR/MacOS"
RESOURCES_DIR="$CONTENTS_DIR/Resources"
ICONSET_DIR="$ROOT_DIR/build/AppIcon.iconset"

BUILD_ARGS=(-c release)
BUILD_LABEL="release"
if [[ "${1:-}" == "--universal" ]]; then
  BUILD_ARGS+=(--arch arm64 --arch x86_64)
  BUILD_LABEL="release (universal: arm64 + x86_64)"
fi

echo "==> Building ${APP_NAME} (${BUILD_LABEL})..."
cd "$PACKAGE_DIR"
swift build "${BUILD_ARGS[@]}"

BIN_PATH="$(swift build "${BUILD_ARGS[@]}" --show-bin-path)/${APP_NAME}"
if [[ ! -x "$BIN_PATH" ]]; then
  echo "Error: compiled binary not found at $BIN_PATH" >&2
  exit 1
fi

echo "==> Assembling ${BUNDLE_DIR}..."
rm -rf "$BUNDLE_DIR" "$ICONSET_DIR"
mkdir -p "$MACOS_DIR" "$RESOURCES_DIR" "$ICONSET_DIR"
cp "$BIN_PATH" "$MACOS_DIR/${APP_NAME}"
chmod +x "$MACOS_DIR/${APP_NAME}"

echo "==> Bundling original cat audio assets..."
cp -R "$ROOT_DIR/Shared/Sounds" "$RESOURCES_DIR/Sounds"

echo "==> Generating vector sticker AppIcon.icns..."
MASTER_ICON="$ROOT_DIR/build/icon_1024.png"
"$BIN_PATH" --export-icon "$MASTER_ICON" 1024

for sz in 16 32 128 256 512; do
  sips -z "$sz" "$sz" "$MASTER_ICON" --out "$ICONSET_DIR/icon_${sz}x${sz}.png" >/dev/null
  dbl=$((sz * 2))
  sips -z "$dbl" "$dbl" "$MASTER_ICON" --out "$ICONSET_DIR/icon_${sz}x${sz}@2x.png" >/dev/null
done

iconutil -c icns "$ICONSET_DIR" -o "$RESOURCES_DIR/AppIcon.icns"
rm -rf "$ICONSET_DIR" "$MASTER_ICON"

cat > "$CONTENTS_DIR/Info.plist" << EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>CFBundleDevelopmentRegion</key>
    <string>en</string>
    <key>CFBundleExecutable</key>
    <string>CatCursor</string>
    <key>CFBundleIconFile</key>
    <string>AppIcon</string>
    <key>CFBundleIdentifier</key>
    <string>com.catcursor.desktop</string>
    <key>CFBundleInfoDictionaryVersion</key>
    <string>6.0</string>
    <key>CFBundleName</key>
    <string>Cat Cursor</string>
    <key>CFBundleDisplayName</key>
    <string>Cat Cursor</string>
    <key>CFBundlePackageType</key>
    <string>APPL</string>
    <key>CFBundleShortVersionString</key>
    <string>${BUNDLE_VERSION}</string>
    <key>CFBundleVersion</key>
    <string>${BUILD_NUMBER}</string>
    <key>LSMinimumSystemVersion</key>
    <string>14.0</string>
    <key>LSUIElement</key>
    <true/>
    <key>NSHighResolutionCapable</key>
    <true/>
</dict>
</plist>
EOF

echo "==> Ad-hoc signing ${BUNDLE_DIR}..."
codesign --force --deep --sign - "$BUNDLE_DIR"

echo "==> Done! Launch with: open \"$BUNDLE_DIR\""
