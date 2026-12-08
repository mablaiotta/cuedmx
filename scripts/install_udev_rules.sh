#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Matías Alejandro Blaiotta <contacto@matiasblaiotta.ar>
# SPDX-License-Identifier: AGPL-3.0-or-later
# CueDMX - instala la regla udev 99-cuedmx-usb.rules para acceder al adaptador USB-DMX (FTDI FT232, VID 0403 / PID 6001)
# sin sudo ni grupos. Uso: sudo scripts/install_udev_rules.sh
set -euo pipefail

RULES=/etc/udev/rules.d/99-cuedmx-usb.rules

if [[ $EUID -ne 0 ]]; then
    echo "Este script necesita privilegios: ejecútalo con  sudo $0" >&2
    exit 1
fi

cat > "$RULES" <<'RULE'
# CueDMX: Open DMX / Enttec DMX USB Pro (FTDI FT232R/FT232BM). Acceso de lectura/escritura para todos los usuarios.
SUBSYSTEM=="tty", ATTRS{idVendor}=="0403", ATTRS{idProduct}=="6001", MODE="0666"
SUBSYSTEM=="usb", ATTRS{idVendor}=="0403", ATTRS{idProduct}=="6001", MODE="0666"
RULE
chmod 644 "$RULES"

udevadm control --reload-rules
udevadm trigger --subsystem-match=tty --subsystem-match=usb
echo "Regla instalada en $RULES. Vuelve a conectar el adaptador USB-DMX."
