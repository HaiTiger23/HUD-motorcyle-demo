#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

FAST=0
if [[ "${1:-}" == "--fast" ]]; then
  FAST=1
fi

echo "==> Running C++ protocol tests (ASan + UBSan)"
clang++ -std=c++11 -Wall -Wextra -Werror -fsanitize=address,undefined \
  -Ilib/nav_protocol test/nav_protocol_test.cpp lib/nav_protocol/nav_protocol.cpp \
  -o /tmp/hud-verify-nav
/tmp/hud-verify-nav

clang++ -std=c++11 -Wall -Wextra -Werror -fsanitize=address,undefined \
  -Ilib/phone_protocol test/phone_protocol_test.cpp lib/phone_protocol/phone_protocol.cpp \
  -o /tmp/hud-verify-phone
/tmp/hud-verify-phone

clang++ -std=c++11 -Wall -Wextra -Werror -fsanitize=address,undefined \
  -Ilib/lunar_calendar test/lunar_calendar_test.cpp lib/lunar_calendar/lunar_calendar.cpp \
  -o /tmp/hud-verify-lunar
/tmp/hud-verify-lunar

clang++ -std=c++11 -Wall -Wextra -Werror -fsanitize=address,undefined \
  -Ilib/voice_protocol test/voice_protocol_test.cpp \
  -o /tmp/hud-verify-voice
/tmp/hud-verify-voice

clang++ -std=c++11 -Wall -Wextra -Werror -fsanitize=address,undefined \
  -Ilib/app_protocol test/app_protocol_test.cpp lib/app_protocol/app_protocol.cpp \
  -o /tmp/hud-verify-app
/tmp/hud-verify-app

echo "==> Running Swift XCTest suite (ios/Core)"
swift test --package-path ios/Core

echo "==> Running Swift HUDCoreChecks"
swift run --package-path ios/Core HUDCoreChecks

echo "==> Running EdgeSpeech offline checks"
swiftc -parse-as-library ios/Checks/EdgeSpeechChecks.swift ios/HUDNavigator/EdgeSpeech.swift \
  -o /tmp/hud-verify-edge
/tmp/hud-verify-edge

if [[ "$FAST" -eq 0 ]]; then
  echo "==> Building ESP32-S3 firmware (PlatformIO)"
  pio run

  echo "==> Building iOS app (Simulator, unsigned)"
  xcodebuild -project ios/HUDNavigator.xcodeproj -scheme HUDNavigator \
    -destination 'generic/platform=iOS Simulator' CODE_SIGNING_ALLOWED=NO build
fi

echo "==> All checks passed!"
