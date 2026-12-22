#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
DERIVED="/tmp/hud-ipa-build"
STAGE="/tmp/hud-ipa-stage"
OUT="$ROOT/output/HUDConnect.ipa"

echo "==> Building HUDNavigator (Release, generic iOS, unsigned)..."
xcodebuild -project "$ROOT/ios/HUDNavigator.xcodeproj" \
  -scheme HUDNavigator \
  -configuration Release \
  -destination 'generic/platform=iOS' \
  -derivedDataPath "$DERIVED" \
  CODE_SIGNING_ALLOWED=NO \
  build

rm -rf "$STAGE"
mkdir -p "$STAGE/Payload" "$ROOT/output"
cp -R "$DERIVED/Build/Products/Release-iphoneos/HUDNavigator.app" "$STAGE/Payload/"

# Strip any signatures/profiles so SideStore / AltStore can re-sign cleanly.
find "$STAGE/Payload" \( -name '_CodeSignature' -o -name 'embedded.mobileprovision' \) -exec rm -rf {} +

rm -f "$OUT"
(cd "$STAGE" && zip -qr "$OUT" Payload)
rm -rf "$STAGE"

ls -lh "$OUT"
echo "==> Done: $OUT"
