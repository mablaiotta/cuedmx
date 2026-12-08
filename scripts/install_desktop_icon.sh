#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Matías Alejandro Blaiotta <contacto@matiasblaiotta.ar>
# SPDX-License-Identifier: AGPL-3.0-or-later
# Instala el ícono y el lanzador (.desktop) de CueDMX para el usuario actual.
# En Wayland (KDE/KWin) el ícono de la ventana sale del app_id "cuedmx" -> cuedmx.desktop.
# Uso: scripts/install_desktop_icon.sh [ruta/a/cuedmx-gui]   (por defecto build/cuedmx-gui)
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
gui="$(realpath "${1:-$root/build/cuedmx-gui}")"
[[ -x "$gui" ]] || { echo "No existe el ejecutable: $gui (compílalo o pasa su ruta)" >&2; exit 1; }

data="${XDG_DATA_HOME:-$HOME/.local/share}"
apps_dir="$data/applications"
mkdir -p "$apps_dir"

# Residuos de la identidad anterior.
rm -f "$apps_dir/candileja-dmx.desktop" "$data"/icons/hicolor/*/apps/candileja-dmx.png

# El ícono se genera con el mismo código procedimental de la aplicación (render_app_icon).
build_dir="$(dirname "$gui")"
cmake --build "$build_dir" --target cuedmx-icon -j"$(nproc)" >/dev/null
for size in 128 64 48 32 16; do
    mkdir -p "$data/icons/hicolor/${size}x${size}/apps"
    "$build_dir/cuedmx-icon" "$data/icons/hicolor/${size}x${size}/apps/cuedmx.png" "$size"
done

# Exec con ruta absoluta: el binario no está en el PATH.
cat > "$apps_dir/cuedmx.desktop" <<DESKTOP
[Desktop Entry]
Type=Application
Name=CueDMX
Comment=Consola de Iluminación DMX
Exec=$gui
Icon=cuedmx
Terminal=false
Categories=AudioVideo;Utility;
StartupWMClass=cuedmx
DESKTOP

command -v update-desktop-database >/dev/null && update-desktop-database "$apps_dir" || true
command -v gtk-update-icon-cache >/dev/null && gtk-update-icon-cache -q -t "$data/icons/hicolor" || true
command -v kbuildsycoca6 >/dev/null && kbuildsycoca6 >/dev/null 2>&1 || true
echo "Instalado: $data/icons/hicolor/{128,64,48,32,16}/apps/cuedmx.png y $apps_dir/cuedmx.desktop"
