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


#include "cuedmx/net/usb_dmx_sender.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#elif defined(__linux__)
#include <asm/termbits.h> // termios2: baudios arbitrarios (250000); no se mezcla con <termios.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>
#elif defined(__APPLE__)
#include <fcntl.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>
#ifndef IOSSIOSPEED
#define IOSSIOSPEED _IOW('T', 2, speed_t) // baudios arbitrarios en macOS (IOKit/serial/ioss.h)
#endif
#endif

namespace cuedmx::net {

#ifdef _WIN32
const UsbDmxSender::handle_t UsbDmxSender::kNoHandle = INVALID_HANDLE_VALUE;
#else
const UsbDmxSender::handle_t UsbDmxSender::kNoHandle = -1;
#endif

namespace {

constexpr uint8_t kProStart = 0x7E, kProEnd = 0xE7, kProLabelSendDmx = 0x06;
constexpr uint32_t kOpenBaud = 250000, kProBaud = 115200; // el baudio del Pro es virtual (USB); se fija por compatibilidad

// "COM3" / "com3" -> 3 (1..999).
bool parse_com(std::string_view s, int& n) {
    if (s.size() < 4 || s.size() > 6) return false;
    for (std::size_t i = 0; i < 3; ++i) {
        if (std::toupper(static_cast<unsigned char>(s[i])) != "COM"[i]) return false;
    }
    const auto [ptr, ec] = std::from_chars(s.data() + 3, s.data() + s.size(), n);
    return ec == std::errc{} && ptr == s.data() + s.size() && n >= 1 && n <= 999 && s[3] != '0';
}

constexpr std::string_view kWinPrefix = "\\\\.\\";

bool all_digits(std::string_view s) {
    return !s.empty() && s.size() <= 3 && std::all_of(s.begin(), s.end(), [](unsigned char c) { return std::isdigit(c) != 0; });
}

// macOS: sufijo tras cu.usbserial / tty.usbmodem...: alfanumérico, '-', '_' o '.'; sin '/' ni "..".
bool valid_mac_suffix(std::string_view s) {
    if (!s.empty() && s.front() == '-') s.remove_prefix(1);
    if (s.empty() || s.size() > 40 || s.find("..") != std::string_view::npos) return false;
    return std::all_of(s.begin(), s.end(), [](unsigned char c) { return std::isalnum(c) != 0 || c == '-' || c == '_' || c == '.'; });
}

constexpr std::array<std::string_view, 4> kMacPrefixes{"/dev/cu.usbserial", "/dev/cu.usbmodem", "/dev/tty.usbserial", "/dev/tty.usbmodem"};

// Orden natural: bloques de dígitos como números.
bool natural_less(const std::string& a, const std::string& b) {
    std::size_t i = 0, j = 0;
    while (i < a.size() && j < b.size()) {
        if (std::isdigit(static_cast<unsigned char>(a[i])) && std::isdigit(static_cast<unsigned char>(b[j]))) {
            std::size_t ie = i, je = j;
            while (ie < a.size() && std::isdigit(static_cast<unsigned char>(a[ie]))) ++ie;
            while (je < b.size() && std::isdigit(static_cast<unsigned char>(b[je]))) ++je;
            std::string_view da(a.data() + i, ie - i), db(b.data() + j, je - j);
            while (da.size() > 1 && da.front() == '0') da.remove_prefix(1);
            while (db.size() > 1 && db.front() == '0') db.remove_prefix(1);
            if (da.size() != db.size()) return da.size() < db.size();
            if (const int c = da.compare(db); c != 0) return c < 0;
            i = ie;
            j = je;
        } else {
            if (a[i] != b[j]) return a[i] < b[j];
            ++i;
            ++j;
        }
    }
    return (a.size() - i) < (b.size() - j);
}

int port_rank(const std::string& p) { return p.starts_with("/dev/tty.") ? 1 : 0; } // salientes /dev/cu.* primero

void put_error(std::string* error, std::string text) {
    if (error) *error = std::move(text);
}

} // namespace

std::string_view usb_dmx_protocol_name(UsbDmxProtocol protocol) noexcept { return protocol == UsbDmxProtocol::Open ? "open" : "pro"; }

bool usb_dmx_protocol_from_name(std::string_view name, UsbDmxProtocol& out) noexcept {
    if (name == "pro") out = UsbDmxProtocol::Pro;
    else if (name == "open") out = UsbDmxProtocol::Open;
    else return false;
    return true;
}

std::size_t usb_dmx_build_pro_packet(std::span<uint8_t, kUsbProMaxPacket> out, std::span<const uint8_t> data) noexcept {
    const std::size_t slots = std::clamp(data.size(), kUsbDmxMinSlots, kUsbDmxMaxSlots);
    const std::size_t payload = slots + 1; // START code + slots
    uint8_t* p = out.data();
    p[0] = kProStart;
    p[1] = kProLabelSendDmx;
    p[2] = static_cast<uint8_t>(payload & 0xFF); // LSB
    p[3] = static_cast<uint8_t>(payload >> 8);   // MSB
    p[4] = 0x00;                                 // START code
    const std::size_t copy = std::min(data.size(), slots);
    if (copy > 0) std::memcpy(p + 5, data.data(), copy);
    if (slots > copy) std::memset(p + 5 + copy, 0, slots - copy);
    p[5 + slots] = kProEnd;
    return 6 + slots;
}

bool usb_dmx_valid_port(std::string_view port) noexcept {
    int n = 0;
    if (parse_com(port, n)) return true;
    if (port.starts_with(kWinPrefix) && parse_com(port.substr(kWinPrefix.size()), n)) return true;
    for (const std::string_view prefix : {std::string_view("/dev/ttyUSB"), std::string_view("/dev/ttyACM")}) {
        if (port.starts_with(prefix) && all_digits(port.substr(prefix.size()))) return true;
    }
    for (const std::string_view prefix : kMacPrefixes) {
        if (port.starts_with(prefix) && valid_mac_suffix(port.substr(prefix.size()))) return true;
    }
    return false;
}

std::string usb_dmx_normalize_port(std::string_view port) {
    int n = 0;
    if (port.starts_with(kWinPrefix)) port.remove_prefix(kWinPrefix.size());
    if (parse_com(port, n)) return std::string(kWinPrefix) + "COM" + std::to_string(n);
    return std::string(port);
}

std::string usb_dmx_display_port(std::string_view port) {
    int n = 0;
    if (port.starts_with(kWinPrefix) && parse_com(port.substr(kWinPrefix.size()), n)) return "COM" + std::to_string(n);
    if (parse_com(port, n)) return "COM" + std::to_string(n);
    return std::string(port);
}

std::string usb_dmx_native_port(std::string_view port) {
#ifdef _WIN32
    return usb_dmx_normalize_port(port);
#else
    return std::string(port);
#endif
}

UsbDmxError usb_dmx_classify_win32_error(unsigned long code) noexcept {
    switch (code) {
    case 2:  // ERROR_FILE_NOT_FOUND
    case 3:  // ERROR_PATH_NOT_FOUND
    case 55: // ERROR_DEV_NOT_EXIST
    case 1167: // ERROR_DEVICE_NOT_CONNECTED
        return UsbDmxError::NotFound;
    case 5:  // ERROR_ACCESS_DENIED (puerto COM abierto por otro programa)
    case 32: // ERROR_SHARING_VIOLATION
        return UsbDmxError::Busy;
    default:
        return UsbDmxError::Other;
    }
}

UsbDmxError usb_dmx_classify_errno(int code) noexcept {
    switch (code) {
    case ENOENT:
    case ENODEV:
    case ENXIO:
        return UsbDmxError::NotFound;
    case EBUSY:
        return UsbDmxError::Busy;
    case EACCES:
    case EPERM:
        return UsbDmxError::PermissionDenied;
    default:
        return UsbDmxError::Other;
    }
}

UsbDmxDiagnostic usb_dmx_make_diagnostic(UsbDmxError reason, std::string_view port, int os_code, UsbDmxPlatform platform) {
    UsbDmxDiagnostic d;
    d.reason = reason;
    d.os_code = os_code;
    const std::string name = usb_dmx_display_port(port);
    const bool win = platform == UsbDmxPlatform::Windows;
    switch (reason) {
    case UsbDmxError::None:
        break;
    case UsbDmxError::InvalidPort:
        d.message = port.empty() ? "No hay ningún puerto elegido."
                                 : "Puerto no válido: '" + name + "' (use COM1..COM999, /dev/ttyUSBn, /dev/ttyACMn o /dev/cu.usb*).";
        break;
    case UsbDmxError::NotFound:
        if (port.empty()) {
            d.message = win ? "No se detectó ningún puerto COM. Revisa que el adaptador esté conectado y tenga activado «Cargar VCP» "
                              "(Virtual COM Port) en el Administrador de dispositivos; luego desconecta y reconecta el USB."
                            : "No se detectó ningún puerto serie. Revisa que el adaptador USB-DMX esté conectado.";
        } else if (win) {
            d.message = "Puerto no encontrado (" + name + "). Revisa que el adaptador tenga activado «Cargar VCP» (Virtual COM Port) en el "
                        "Administrador de dispositivos y reconecta el USB.";
        } else {
            d.message = "Puerto no encontrado: " + name + " (¿el adaptador está conectado?).";
        }
        break;
    case UsbDmxError::Busy:
        d.message = "Puerto ocupado por otra aplicación (" + name + "): cierra QLC+ u otro software DMX y vuelve a conectar.";
        break;
    case UsbDmxError::PermissionDenied:
        d.message = platform == UsbDmxPlatform::Linux
                        ? "Sin permisos en " + name + ": añade tu usuario al grupo uucp o dialout (sudo usermod -a -G uucp $USER) o ejecuta "
                          "scripts/install_udev_rules.sh; después vuelve a iniciar sesión."
                        : "Sin permisos para abrir " + name + ": revisa los permisos del dispositivo o cierra otro software que lo use.";
        break;
    case UsbDmxError::ConfigFailed:
        d.message = "No se pudo configurar " + name + " como puerto DMX (¿es un adaptador USB-DMX?).";
        break;
    case UsbDmxError::Unsupported:
        d.message = "La salida USB DMX no está soportada en esta plataforma.";
        break;
    case UsbDmxError::Other:
        d.message = "No se pudo abrir " + name + (os_code != 0 ? " (código " + std::to_string(os_code) + ")" : std::string());
        break;
    }
    return d;
}

void usb_dmx_sort_ports(std::vector<std::string>& ports) {
    std::sort(ports.begin(), ports.end(), [](const std::string& a, const std::string& b) {
        const int ra = port_rank(a), rb = port_rank(b);
        return ra != rb ? ra < rb : natural_less(a, b);
    });
    ports.erase(std::unique(ports.begin(), ports.end()), ports.end());
}

std::vector<std::string> scan_serial_ports() {
    std::vector<std::string> ports;
#ifdef _WIN32
    HKEY key = nullptr;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "HARDWARE\\DEVICEMAP\\SERIALCOMM", 0, KEY_READ, &key) == ERROR_SUCCESS) {
        for (DWORD index = 0;; ++index) {
            char name[256];
            char data[64];
            DWORD name_size = sizeof(name), data_size = sizeof(data) - 1, type = 0;
            const LONG r = RegEnumValueA(key, index, name, &name_size, nullptr, &type, reinterpret_cast<LPBYTE>(data), &data_size);
            if (r == ERROR_NO_MORE_ITEMS) break;
            if (r != ERROR_SUCCESS || type != REG_SZ) continue;
            data[data_size] = '\0';
            if (const std::string canonical = usb_dmx_normalize_port(data); usb_dmx_valid_port(canonical)) ports.push_back(canonical);
        }
        RegCloseKey(key);
    }
#else
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator("/dev", ec)) {
        const std::string path = "/dev/" + entry.path().filename().string();
#ifdef __APPLE__
        if (usb_dmx_valid_port(path)) ports.push_back(path);
#else
        if ((path.starts_with("/dev/ttyUSB") || path.starts_with("/dev/ttyACM")) && usb_dmx_valid_port(path)) ports.push_back(path);
#endif
    }
#ifdef __APPLE__
    // Cada adaptador aparece como cu.* y tty.*: se prefiere el saliente (cu) para una apertura sin bloqueo.
    std::erase_if(ports, [&](const std::string& p) {
        return p.starts_with("/dev/tty.") && std::find(ports.begin(), ports.end(), "/dev/cu." + p.substr(9)) != ports.end();
    });
#endif
#endif
    usb_dmx_sort_ports(ports);
    return ports;
}

UsbDmxSender::~UsbDmxSender() { close(); }

std::string UsbDmxSender::port() const {
    std::lock_guard lock(mutex_);
    return port_;
}

UsbDmxDiagnostic UsbDmxSender::diagnostic() const {
    std::lock_guard lock(mutex_);
    return diag_;
}

bool UsbDmxSender::open(std::string_view port, UsbDmxProtocol protocol, std::string* error) {
    constexpr auto platform = usb_dmx_current_platform();
    if (!usb_dmx_valid_port(port)) {
        std::lock_guard lock(mutex_);
        diag_ = usb_dmx_make_diagnostic(UsbDmxError::InvalidPort, port, 0, platform);
        put_error(error, diag_.message);
        return false;
    }
    close();
    std::lock_guard lock(mutex_);
    const auto fail = [&](UsbDmxError reason, int code) {
        diag_ = usb_dmx_make_diagnostic(reason, port, code, platform);
        put_error(error, diag_.message);
        return false;
    };
    const std::string path = usb_dmx_native_port(port);
    const uint32_t baud = protocol == UsbDmxProtocol::Open ? kOpenBaud : kProBaud;
#ifdef _WIN32
    HANDLE h = CreateFileA(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        const DWORD code = GetLastError();
        return fail(usb_dmx_classify_win32_error(code), static_cast<int>(code));
    }
    DCB dcb{};
    dcb.DCBlength = sizeof(dcb);
    bool ok = GetCommState(h, &dcb) != 0;
    if (ok) {
        dcb.BaudRate = baud;
        dcb.ByteSize = 8;
        dcb.Parity = NOPARITY;
        dcb.StopBits = protocol == UsbDmxProtocol::Open ? TWOSTOPBITS : ONESTOPBIT;
        dcb.fBinary = TRUE;
        dcb.fOutxCtsFlow = dcb.fOutxDsrFlow = FALSE;
        dcb.fDtrControl = DTR_CONTROL_DISABLE;
        dcb.fRtsControl = RTS_CONTROL_DISABLE;
        dcb.fOutX = dcb.fInX = FALSE;
        ok = SetCommState(h, &dcb) != 0;
    }
    COMMTIMEOUTS timeouts{};
    timeouts.WriteTotalTimeoutConstant = 50;
    ok = ok && SetCommTimeouts(h, &timeouts) != 0;
    if (!ok) {
        const DWORD code = GetLastError();
        CloseHandle(h);
        return fail(UsbDmxError::ConfigFailed, static_cast<int>(code));
    }
    handle_ = h;
#elif defined(__linux__) || defined(__APPLE__)
    const int fd = ::open(path.c_str(), O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (fd < 0) {
        const int code = errno;
        return fail(usb_dmx_classify_errno(code), code);
    }
#if defined(__linux__)
    termios2 tio{};
    if (ioctl(fd, TCGETS2, &tio) != 0) {
        const int code = errno;
        ::close(fd);
        return fail(UsbDmxError::ConfigFailed, code);
    }
    tio.c_iflag = 0;
    tio.c_oflag = 0;
    tio.c_lflag = 0;
    tio.c_cflag = BOTHER | CS8 | CREAD | CLOCAL | (protocol == UsbDmxProtocol::Open ? CSTOPB : 0);
    tio.c_ispeed = tio.c_ospeed = baud;
    if (ioctl(fd, TCSETS2, &tio) != 0) {
        const int code = errno;
        ::close(fd);
        return fail(UsbDmxError::ConfigFailed, code);
    }
#else
    termios tio{};
    bool ok = tcgetattr(fd, &tio) == 0;
    if (ok) {
        cfmakeraw(&tio);
        tio.c_cflag |= CS8 | CREAD | CLOCAL;
        tio.c_cflag &= static_cast<tcflag_t>(~(CRTSCTS | PARENB));
        if (protocol == UsbDmxProtocol::Open) tio.c_cflag |= CSTOPB;
        else tio.c_cflag &= static_cast<tcflag_t>(~CSTOPB);
        ok = tcsetattr(fd, TCSANOW, &tio) == 0;
    }
    speed_t speed = baud;
    ok = ok && ioctl(fd, IOSSIOSPEED, &speed) != -1; // 250000 baud no es un valor estándar de termios
    if (!ok) {
        const int code = errno;
        ::close(fd);
        return fail(UsbDmxError::ConfigFailed, code);
    }
#endif
    handle_ = fd;
#else
    (void)baud;
    (void)path;
    return fail(UsbDmxError::Unsupported, 0);
#endif
    protocol_ = protocol;
    port_ = std::string(port);
    diag_ = {};
    open_.store(true, std::memory_order_relaxed);
    return true;
}

void UsbDmxSender::close() noexcept {
    std::lock_guard lock(mutex_);
    if (!open_.exchange(false)) return;
#ifdef _WIN32
    CloseHandle(handle_);
#elif defined(__linux__) || defined(__APPLE__)
    ::close(handle_);
#endif
    handle_ = kNoHandle;
}

bool UsbDmxSender::write_all(const uint8_t* data, std::size_t size) noexcept {
#ifdef _WIN32
    DWORD written = 0;
    return WriteFile(handle_, data, static_cast<DWORD>(size), &written, nullptr) != 0 && written == size;
#elif defined(__linux__) || defined(__APPLE__)
    std::size_t done = 0;
    while (done < size) {
        const ssize_t n = ::write(handle_, data + done, size - done);
        if (n > 0) {
            done += static_cast<std::size_t>(n);
        } else if (n < 0 && (errno == EAGAIN || errno == EINTR)) {
            if (errno == EAGAIN && done == 0) return false; // tty lleno: se omite el cuadro, no se bloquea el hilo de 40 Hz
            std::this_thread::sleep_for(std::chrono::microseconds(200));
        } else {
            return false;
        }
    }
    return true;
#else
    (void)data;
    (void)size;
    return false;
#endif
}

bool UsbDmxSender::send_dmx(std::span<const uint8_t> data) noexcept {
    if (!enabled() || !is_open()) return true;
    std::unique_lock lock(mutex_, std::try_to_lock);
    if (!lock.owns_lock() || !is_open()) return true; // GUI abriendo / cerrando: se omite el cuadro

    if (protocol_ == UsbDmxProtocol::Pro) {
        const std::size_t total = usb_dmx_build_pro_packet(std::span<uint8_t, kUsbProMaxPacket>(packet_), data);
        return write_all(packet_.data(), total);
    }

    // Open DMX: START code + slots tras un BREAK (>= 88 us) y MAB (>= 8 us). La resolución del temporizador del SO
    // alarga el BREAK, lo que DMX512 tolera (hasta 1 s).
    const std::size_t slots = std::min(data.size(), kUsbDmxMaxSlots);
    packet_[0] = 0x00;
    if (slots > 0) std::memcpy(packet_.data() + 1, data.data(), slots);
    if (slots < kUsbDmxMaxSlots) std::memset(packet_.data() + 1 + slots, 0, kUsbDmxMaxSlots - slots);
#ifdef _WIN32
    FlushFileBuffers(handle_); // la ráfaga anterior debe haber salido entera antes del BREAK
    SetCommBreak(handle_);
    std::this_thread::sleep_for(std::chrono::microseconds(120));
    ClearCommBreak(handle_);
    std::this_thread::sleep_for(std::chrono::microseconds(20));
#elif defined(__linux__) || defined(__APPLE__)
#ifdef __linux__
    ioctl(handle_, TCSBRK, 1); // equivale a tcdrain(): espera a que termine la ráfaga previa
#else
    tcdrain(handle_);
#endif
    ioctl(handle_, TIOCSBRK);
    std::this_thread::sleep_for(std::chrono::microseconds(120));
    ioctl(handle_, TIOCCBRK);
    std::this_thread::sleep_for(std::chrono::microseconds(20));
#endif
    return write_all(packet_.data(), 1 + kUsbDmxMaxSlots);
}

} // namespace cuedmx::net
