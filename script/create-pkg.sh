#!/bin/bash
# Build an installer for this Mac, or for another one: build/Resoniq-Studio-<version>.pkg
#
#   ./script/create-pkg.sh
#
# Holds the app (with the factory presets inside) and the VST3, AU and CLAP
# plugins that are built, each as a choice. Signed ad hoc: on another Mac, right-click
# the package and choose Open the first time.
set -euo pipefail
cd "$(dirname "$0")/.."

[ "$(uname)" = Darwin ] || { echo "macOS only" >&2; exit 1; }
name="Resoniq Studio"
id="com.resoniq.studio"
full_version="$(tr -d '[:space:]' < VERSION)"
version="${full_version%%-*}"  # package versions are numbers only
built="build/plugin/TONE3000_artefacts/Release"
resources="script/installer/Resources"
output="build/Resoniq-Studio-${full_version}.pkg"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

[ -d "$built/Standalone/$name.app" ] || { echo "Build the app first: $built/Standalone/$name.app" >&2; exit 1; }

choices="" outline=""
add() { # key, built bundle, install folder, title
  [ -d "$2" ] || { echo "Not built, left out: $2"; return; }
  local stage="$work/$1" bundle
  bundle="$stage/$(basename "$2")"
  mkdir -p "$stage"
  ditto "$2" "$bundle"
  xattr -cr "$bundle"
  codesign --force --deep --sign - "$bundle"
  codesign --verify --deep --strict "$bundle"
  # Never moved to wherever an older copy happens to be.
  pkgbuild --analyze --root "$stage" "$work/$1.plist" >/dev/null
  plutil -replace 0.BundleIsRelocatable -bool NO "$work/$1.plist"
  pkgbuild --root "$stage" --component-plist "$work/$1.plist" --identifier "$id.pkg.$1" --version "$version" \
    --install-location "$3" "$work/$1.pkg" >/dev/null
  outline+="<line choice=\"$1\"/>"
  choices+="<choice id=\"$1\" title=\"$4\" description=\"Installs $(basename "$2") in $3.\"><pkg-ref id=\"$id.pkg.$1\"/></choice>"
  choices+="<pkg-ref id=\"$id.pkg.$1\" version=\"$version\">$1.pkg</pkg-ref>"
}
add app "$built/Standalone/$name.app" /Applications "Application"
add vst3 "$built/VST3/$name.vst3" /Library/Audio/Plug-Ins/VST3 "VST3 plugin"
add au "$built/AU/$name.component" /Library/Audio/Plug-Ins/Components "Audio Unit"
add clap "$built/CLAP/$name.clap" /Library/Audio/Plug-Ins/CLAP "CLAP plugin"

# hostArchitectures: without it Installer runs under Rosetta and asks to install that.
cat > "$work/distribution.xml" <<XML
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
  <title>$name $full_version</title>
  <options customize="always" allow-external-scripts="no" hostArchitectures="arm64,x86_64"/>
  <domains enable_localSystem="true"/>
  <background file="background.tiff" mime-type="image/tiff" alignment="bottomleft" scaling="none"/>
  <background-darkAqua file="background-dark.tiff" mime-type="image/tiff" alignment="bottomleft" scaling="none"/>
  <welcome file="welcome.html" mime-type="text/html"/>
  <readme file="readme.html" mime-type="text/html"/>
  <choices-outline>$outline</choices-outline>
  $choices
</installer-gui-script>
XML
productbuild --distribution "$work/distribution.xml" --package-path "$work" --resources "$resources" "$output" >/dev/null
echo "Installer ready: $output"
