// CueDMX - Lighting Control System
// Copyright (C) 2026 Matías Alejandro Blaiotta <contacto@matiasblaiotta.ar>
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as published
// by the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <https://www.gnu.org/licenses/>.


#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Salida DMX por puerto serie / USB (Enttec DMX USB Pro, Enttec Open DMX / FTDI). Un único universo del motor.
namespace cuedmx::net {

enum class UsbDmxProtocol : uint8_t {
    Pro,  // Enttec DMX USB Pro: tramas 0x7E, label 0x06, longitud 16 bits LSB/MSB, START code + datos, 0xE7
    Open, // Enttec Open DMX / FTDI directo: 250 kbaud 8N2 con BREAK de hardware antes de cada ráfaga
};

inline constexpr std::size_t kUsbDmxMaxSlots = 512;
inline constexpr std::size_t kUsbDmxMinSlots = 24; // el Pro exige al menos 24 slots de datos
inline constexpr std::size_t kUsbProMaxPacket = 518; // 0x7E, label, len(2), START code, 512 datos, 0xE7

[[nodiscard]] std::string_view usb_dmx_protocol_name(UsbDmxProtocol protocol) noexcept; // "pro" / "open"
[[nodiscard]] bool usb_dmx_protocol_from_name(std::string_view name, UsbDmxProtocol& out) noexcept;

// Trama "Output Only Send DMX Packet Request" del Pro: 0x7E 0x06 LSB MSB 0x00 <datos> 0xE7. `data` se trunca a 512 y
// se rellena con ceros hasta 24 slots. Devuelve el tamaño de la trama.
[[nodiscard]] std::size_t usb_dmx_build_pro_packet(std::span<uint8_t, kUsbProMaxPacket> out,
                                                   std::span<const uint8_t> data) noexcept;

// Causa estructurada de un fallo al abrir el puerto (la GUI elige la ayuda según el motivo).
enum class UsbDmxError : uint8_t {
    None,
    InvalidPort,      // nombre de puerto no aceptado (o vacío)
    NotFound,         // el puerto no existe / no hay puerto COM expuesto (Windows: falta «Cargar VCP»)
    Busy,             // abierto por otra aplicación (ERROR_ACCESS_DENIED en Windows, EBUSY en POSIX)
    PermissionDenied, // sin permisos sobre el dispositivo (EACCES: grupo serie / regla udev)
    ConfigFailed,     // el puerto abrió pero no admitió la configuración serie
    Unsupported,      // plataforma sin salida USB DMX
    Other,
};

enum class UsbDmxPlatform : uint8_t { Windows, Linux, MacOS };

[[nodiscard]] constexpr UsbDmxPlatform usb_dmx_current_platform() noexcept {
#if defined(_WIN32)
    return UsbDmxPlatform::Windows;
#elif defined(__APPLE__)
    return UsbDmxPlatform::MacOS;
#else
    return UsbDmxPlatform::Linux;
#endif
}

// Último fallo de open(): motivo, código del SO (GetLastError / errno; 0 si no aplica) y texto legible en español.
struct UsbDmxDiagnostic {
    UsbDmxError reason = UsbDmxError::None;
    int os_code = 0;
    std::string message;
};

[[nodiscard]] UsbDmxError usb_dmx_classify_win32_error(unsigned long code) noexcept; // GetLastError()
[[nodiscard]] UsbDmxError usb_dmx_classify_errno(int code) noexcept;
// Diagnóstico con el consejo propio de la plataforma. `port` vacío = no se detectó ningún puerto.
[[nodiscard]] UsbDmxDiagnostic usb_dmx_make_diagnostic(UsbDmxError reason, std::string_view port, int os_code, UsbDmxPlatform platform);

// Puertos serie del sistema, en orden natural (COM2 antes que COM10; /dev/cu.* antes que /dev/tty.*).
// Windows: HKLM\HARDWARE\DEVICEMAP\SERIALCOMM, en formato canónico \\.\COMn. Linux: /dev/ttyUSB* y /dev/ttyACM*.
// macOS: /dev/cu.usbserial*, /dev/cu.usbmodem* y /dev/tty.usbserial* / tty.usbmodem* (sin duplicar los que ya tienen cu.*).
[[nodiscard]] std::vector<std::string> scan_serial_ports();
// Orden natural (los bloques de dígitos se comparan como números); los /dev/tty.* van después de los /dev/cu.*.
void usb_dmx_sort_ports(std::vector<std::string>& ports);

// Puertos aceptados: COM1..COM999 (con o sin \\.\ ), /dev/ttyUSB<n>, /dev/ttyACM<n> y, en macOS,
// /dev/cu.usbserial-*, /dev/cu.usbmodem*, /dev/tty.usbserial-* y /dev/tty.usbmodem*.
[[nodiscard]] bool usb_dmx_valid_port(std::string_view port) noexcept;
// Formato canónico: "COM3" / "com3" / "\\.\COM3" -> "\\.\COM3" (sin duplicar el prefijo); el resto, sin cambios.
[[nodiscard]] std::string usb_dmx_normalize_port(std::string_view port);
// Nombre para mostrar en la GUI y guardar en la configuración: "\\.\COM3" -> "COM3".
[[nodiscard]] std::string usb_dmx_display_port(std::string_view port);
// Nombre para abrir el puerto en la plataforma: en Windows, canónico; en POSIX, igual.
[[nodiscard]] std::string usb_dmx_native_port(std::string_view port);

// open()/close()/is_open() desde la GUI; send_dmx() desde el hilo de 40 Hz (no se bloquea: si el puerto está siendo
// abierto o cerrado, omite el cuadro).
class UsbDmxSender {
public:
    UsbDmxSender() = default;
    ~UsbDmxSender();

    UsbDmxSender(const UsbDmxSender&) = delete;
    UsbDmxSender& operator=(const UsbDmxSender&) = delete;

    bool open(std::string_view port, UsbDmxProtocol protocol, std::string* error = nullptr);
    void close() noexcept;
    [[nodiscard]] bool is_open() const noexcept { return open_.load(std::memory_order_relaxed); }

    // Transmite si `enabled()` y el puerto está abierto. false solo ante un error de escritura.
    bool send_dmx(std::span<const uint8_t> data) noexcept;

    void set_enabled(bool enabled) noexcept { enabled_.store(enabled, std::memory_order_relaxed); }
    [[nodiscard]] bool enabled() const noexcept { return enabled_.load(std::memory_order_relaxed); }
    // Universo del motor (base 0) que sale por USB; por defecto 0 (Universo 1).
    void set_universe(uint16_t universe) noexcept { universe_.store(universe, std::memory_order_relaxed); }
    [[nodiscard]] uint16_t universe() const noexcept { return universe_.load(std::memory_order_relaxed); }

    [[nodiscard]] std::string port() const;
    // Diagnóstico del último open() (vacío tras un éxito). Solo desde el hilo de la GUI.
    [[nodiscard]] UsbDmxDiagnostic diagnostic() const;
    [[nodiscard]] UsbDmxProtocol protocol() const noexcept { return protocol_; }

private:
#ifdef _WIN32
    using handle_t = void*;
#else
    using handle_t = int;
#endif
    static const handle_t kNoHandle;
    bool write_all(const uint8_t* data, std::size_t size) noexcept;

    mutable std::mutex mutex_;
    handle_t handle_ = kNoHandle;
    UsbDmxProtocol protocol_ = UsbDmxProtocol::Pro;
    std::string port_;
    UsbDmxDiagnostic diag_;
    std::atomic<bool> open_{false};
    std::atomic<bool> enabled_{false};
    std::atomic<uint16_t> universe_{0};
    std::array<uint8_t, kUsbProMaxPacket> packet_{};
};

} // namespace cuedmx::net
