#!/bin/sh
# SPDX-FileCopyrightText: 2026 Matías Alejandro Blaiotta <contacto@matiasblaiotta.ar>
# SPDX-License-Identifier: AGPL-3.0-or-later
# CueDMX portable: ejecuta la GUI con fixtures/ y shows/ de esta carpeta (sin instalación).
cd "$(dirname "$(readlink -f "$0")")" || exit 1
exec ./cuedmx-gui "$@"
