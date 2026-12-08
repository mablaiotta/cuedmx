#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Matías Alejandro Blaiotta <contacto@matiasblaiotta.ar>
# SPDX-License-Identifier: AGPL-3.0-or-later
# Portable de Linux: CueDMX_Linux_x86_64_v<version>_portable.tar.gz
# Uso: scripts/package_portable.sh <build_dir> <version> <out_dir>
set -euo pipefail
build="$(cd "$1" && pwd)"; version="$2"; out="$3"
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
mkdir -p "$out"; out="$(cd "$out" && pwd)"
name="CueDMX_Linux_$(uname -m)_v${version}_portable"
stage="$(mktemp -d)"; dir="$stage/CueDMX"; mkdir -p "$dir/shows"
cp "$build/cuedmx-gui" "$build/cuedmx-engine" "$build/cuedmx-converter" "$dir/"
cp "$root/packaging/linux/portable-run.sh" "$dir/cuedmx.sh"; chmod +x "$dir/cuedmx.sh"
cp -r "$root/fixtures" "$root/docs" "$dir/"; rm -rf "$dir/docs/screenshots"
cp "$root/LICENSE" "$root/README.md" "$root/README.es.md" "$root/THIRD_PARTY_NOTICES.md" "$dir/"
cp "$root/scripts/install_udev_rules.sh" "$dir/"
tar -C "$stage" -czf "$out/$name.tar.gz" CueDMX
rm -rf "$stage"
