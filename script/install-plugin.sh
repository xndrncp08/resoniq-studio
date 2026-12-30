#!/usr/bin/env bash
# Install the built plugins for this user, where hosts look for them:
#
#   ./script/install-plugin.sh [VST3|AU|CLAP]...    (all three by default)
#
# No administrator rights. Touches only Resoniq Studio's own bundles: the
# official TONE3000 plugin can sit beside them. The factory presets are read from
# /Applications/Resoniq Studio.app, so install that as well.
set -euo pipefail
cd "$(dirname "$0")/.."

[ "$(uname)" = Darwin ] || { echo "macOS only" >&2; exit 1; }
built="build/plugin/TONE3000_artefacts/Release"
home="$HOME/Library/Audio/Plug-Ins"

[ $# -gt 0 ] || set -- VST3 AU CLAP
for format in "$@"; do
  case "$format" in
    VST3) bundle="Resoniq Studio.vst3"; to="$home/VST3" ;;
    AU) bundle="Resoniq Studio.component"; to="$home/Components" ;;
    CLAP) bundle="Resoniq Studio.clap"; to="$home/CLAP" ;;
    *) echo "Usage: $0 [VST3|AU|CLAP]..." >&2; exit 1 ;;
  esac
  [ -d "$built/$format/$bundle" ] || { echo "Not built: $built/$format/$bundle" >&2; exit 1; }
  mkdir -p "$to"
  rm -rf "${to:?}/$bundle"
  ditto "$built/$format/$bundle" "$to/$bundle"
  codesign --force --deep --sign - "$to/$bundle"
  codesign --verify --deep --strict "$to/$bundle"
  echo "Installed $to/$bundle"
done
# Lets hosts and auval see a new Audio Unit without a restart.
killall -9 AudioComponentRegistrar 2>/dev/null || true
