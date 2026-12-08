#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Matías Alejandro Blaiotta <contacto@matiasblaiotta.ar>
# SPDX-License-Identifier: AGPL-3.0-or-later
# Crea CueDMX.app (Universal), el portable (.zip) y el instalador .dmg.
# Uso: scripts/package_macos.sh <build_dir> <version> <out_dir>
set -euo pipefail
build="$(cd "$1" && pwd)"; version="$2"; out="$3"
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
mkdir -p "$out"; out="$(cd "$out" && pwd)"
stage="$(mktemp -d)"; app="$stage/CueDMX.app"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources"
cp "$build/cuedmx-gui" "$build/cuedmx-engine" "$build/cuedmx-converter" "$app/Contents/MacOS/"
cp "$root/packaging/macos/launcher.sh" "$app/Contents/MacOS/CueDMX"; chmod +x "$app/Contents/MacOS/CueDMX"
sed "s/@VERSION@/$version/g" "$root/packaging/macos/Info.plist.in" > "$app/Contents/Info.plist"
cp -R "$root/fixtures" "$root/docs" "$app/Contents/Resources/"
rm -rf "$app/Contents/Resources/docs/screenshots"
cp "$root/LICENSE" "$root/README.md" "$root/README.es.md" "$root/THIRD_PARTY_NOTICES.md" "$app/Contents/Resources/"
# Ícono: mismo render procedimental de la app -> .iconset -> .icns
if [[ -x "$build/cuedmx-icon" ]]; then
    set="$stage/cuedmx.iconset"; mkdir -p "$set"
    for s in 16 32 64 128 256 512 1024; do "$build/cuedmx-icon" "$stage/i$s.png" "$s"; done
    cp "$stage/i16.png" "$set/icon_16x16.png";      cp "$stage/i32.png" "$set/icon_16x16@2x.png"
    cp "$stage/i32.png" "$set/icon_32x32.png";      cp "$stage/i64.png" "$set/icon_32x32@2x.png"
    cp "$stage/i128.png" "$set/icon_128x128.png";   cp "$stage/i256.png" "$set/icon_128x128@2x.png"
    cp "$stage/i256.png" "$set/icon_256x256.png";   cp "$stage/i512.png" "$set/icon_256x256@2x.png"
    cp "$stage/i512.png" "$set/icon_512x512.png";   cp "$stage/i1024.png" "$set/icon_512x512@2x.png"
    iconutil -c icns "$set" -o "$app/Contents/Resources/cuedmx.icns"
fi
# Firma ad-hoc (sin cuenta de desarrollador); con CODESIGN_IDENTITY se firma con un certificado real.
codesign --force --deep --sign "${CODESIGN_IDENTITY:--}" "$app"
# Portable: .app dentro de un zip (ditto conserva permisos y firma).
ditto -c -k --sequesterRsrc --keepParent "$app" "$out/CueDMX_macOS_Universal_v${version}_portable.zip"
# Instalador: DMG con CueDMX.app y enlace a /Applications.
dmg="$stage/dmg"; mkdir -p "$dmg"; cp -R "$app" "$dmg/"; ln -s /Applications "$dmg/Applications"
hdiutil create -volname "CueDMX $version" -srcfolder "$dmg" -ov -format UDZO "$out/CueDMX_macOS_Universal_v${version}.dmg"
rm -rf "$stage"
