#!/usr/bin/env bash
# CueDMX - renombra en masa fixtures/*.candileja-fixture.json a *.cdjf
# Copyright (C) 2026 Matías Alejandro Blaiotta <contacto@matiasblaiotta.ar> - GNU AGPL v3
# Uso: scripts/migrar_a_cdjf.sh [carpeta]   (por defecto: fixtures/ junto a la raíz del proyecto)
set -euo pipefail

dir="${1:-$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)/fixtures}"
[ -d "$dir" ] || { echo "No existe la carpeta: $dir" >&2; exit 1; }

movidos=0
omitidos=0
shopt -s nullglob
for f in "$dir"/*.candileja-fixture.json; do
    destino="${f%.candileja-fixture.json}.cdjf"
    if [ -e "$destino" ]; then
        echo "Omitido (ya existe): $(basename "$destino")"
        omitidos=$((omitidos + 1))
        continue
    fi
    mv -- "$f" "$destino"
    echo "$(basename "$f") -> $(basename "$destino")"
    movidos=$((movidos + 1))
done
echo "Migrados: $movidos, omitidos: $omitidos"
