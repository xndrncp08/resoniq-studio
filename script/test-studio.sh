#!/bin/bash
# Build and run the studio/ tests on their own: script/test-studio.sh [gtest filter]
set -eu
root="$(cd "$(dirname "$0")/.." && pwd)"
build="${STUDIO_BUILD_DIR:-$root/build-studio}"
[ -f "$build/build.ninja" ] || cmake -S "$root/studio" -B "$build" -G Ninja >/dev/null
cmake --build "$build" --target StudioTests
exec "$build/StudioTests_artefacts/Release/StudioTests" --gtest_brief=1 --gtest_filter="${1:-*}"
