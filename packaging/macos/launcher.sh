#!/bin/sh
# SPDX-FileCopyrightText: 2026 Matías Alejandro Blaiotta <contacto@matiasblaiotta.ar>
# SPDX-License-Identifier: AGPL-3.0-or-later
# CueDMX.app: la app usa rutas relativas (fixtures/, shows/); Finder la lanza con cwd "/", así que se trabaja en
# ~/Library/Application Support/CueDMX (o en ./CueDMX-Data junto al .app si existe: modo portable en pendrive).
here="$(cd "$(dirname "$0")" && pwd)"
app_dir="$(cd "$here/../../.." && pwd)"
if [ -d "$app_dir/CueDMX-Data" ]; then data="$app_dir/CueDMX-Data"; else data="$HOME/Library/Application Support/CueDMX"; fi
mkdir -p "$data/shows" || exit 1
cd "$data" || exit 1
[ -d fixtures ] || cp -R "$here/../Resources/fixtures" . 2>/dev/null
exec "$here/cuedmx-gui" "$@"
