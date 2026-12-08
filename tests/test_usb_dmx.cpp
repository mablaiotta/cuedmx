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


#include <array>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "cuedmx/net/usb_dmx_sender.hpp"

using namespace cuedmx::net;

namespace {

int g_failures = 0;

#define CHECK(expr)                                                                \
    do {                                                                           \
        if (!(expr)) {                                                             \
            std::fprintf(stderr, "%s:%d: FALLO: %s\n", __FILE__, __LINE__, #expr); \
            ++g_failures;                                                          \
        }                                                                          \
    } while (0)

void test_pro_packet() {
    std::array<uint8_t, kUsbProMaxPacket> buf{};
    std::vector<uint8_t> dmx(512);
    for (std::size_t i = 0; i < dmx.size(); ++i) dmx[i] = static_cast<uint8_t>(i + 1);

    std::size_t n = usb_dmx_build_pro_packet(buf, dmx);
    CHECK(n == 518);
    CHECK(buf[0] == 0x7E && buf[1] == 0x06);
    CHECK(buf[2] == (513 & 0xFF) && buf[3] == (513 >> 8)); // 513 = START code + 512 slots (LSB, MSB)
    CHECK(buf[4] == 0x00);
    CHECK(buf[5] == 1 && buf[5 + 511] == static_cast<uint8_t>(512));
    CHECK(buf[517] == 0xE7);

    // Datos cortos: se rellena hasta 24 slots.
    const std::array<uint8_t, 3> few{10, 20, 30};
    n = usb_dmx_build_pro_packet(buf, few);
    CHECK(n == 6 + 24);
    CHECK(buf[2] == 25 && buf[3] == 0 && buf[4] == 0);
    CHECK(buf[5] == 10 && buf[6] == 20 && buf[7] == 30 && buf[8] == 0 && buf[28] == 0);
    CHECK(buf[29] == 0xE7);

    // Más de 512: se trunca.
    const std::vector<uint8_t> big(600, 9);
    CHECK(usb_dmx_build_pro_packet(buf, big) == 518 && buf[517] == 0xE7);
}

void test_ports_and_names() {
    for (int n = 1; n <= 12; ++n) {
        const std::string com = "COM" + std::to_string(n);
        CHECK(usb_dmx_valid_port(com) && usb_dmx_valid_port("\\\\.\\" + com));
    }
    CHECK(usb_dmx_valid_port("COM32") && usb_dmx_valid_port("COM33") && usb_dmx_valid_port("COM256") && usb_dmx_valid_port("com7"));
    CHECK(!usb_dmx_valid_port("COM0") && !usb_dmx_valid_port("COM1000") && !usb_dmx_valid_port("COM") && !usb_dmx_valid_port("COMx") &&
          !usb_dmx_valid_port("\\\\.\\\\\\.\\COM3") && !usb_dmx_valid_port("\\\\.\\"));
    CHECK(usb_dmx_valid_port("/dev/cu.usbserial-A50285BI") && usb_dmx_valid_port("/dev/cu.usbmodem14101") &&
          usb_dmx_valid_port("/dev/tty.usbserial-1420") && usb_dmx_valid_port("/dev/tty.usbmodem-1"));
    CHECK(!usb_dmx_valid_port("/dev/cu.usbserial") && !usb_dmx_valid_port("/dev/cu.Bluetooth-Incoming-Port") &&
          !usb_dmx_valid_port("/dev/cu.usbserial-../sda") && !usb_dmx_valid_port("/dev/cu.usbserial-a/b"));
    CHECK(usb_dmx_valid_port("/dev/ttyUSB0") && usb_dmx_valid_port("/dev/ttyACM1"));
    CHECK(!usb_dmx_valid_port("/dev/ttyUSB") && !usb_dmx_valid_port("/dev/sda") && !usb_dmx_valid_port("/etc/passwd") &&
          !usb_dmx_valid_port("") && !usb_dmx_valid_port("/dev/ttyUSB0/../sda"));

    UsbDmxProtocol p = UsbDmxProtocol::Open;
    CHECK(usb_dmx_protocol_from_name("pro", p) && p == UsbDmxProtocol::Pro);
    CHECK(usb_dmx_protocol_from_name("open", p) && p == UsbDmxProtocol::Open);
    CHECK(!usb_dmx_protocol_from_name("otro", p) && usb_dmx_protocol_name(UsbDmxProtocol::Open) == "open");
}

void test_normalize_and_sort() {
    const std::string canon = "\\\\.\\COM3";
    CHECK(usb_dmx_normalize_port("COM3") == canon && usb_dmx_normalize_port("com3") == canon && usb_dmx_normalize_port(canon) == canon);
    CHECK(usb_dmx_normalize_port("\\\\.\\COM12") == "\\\\.\\COM12" && usb_dmx_normalize_port("COM256") == "\\\\.\\COM256");
    CHECK(usb_dmx_normalize_port("/dev/ttyUSB0") == "/dev/ttyUSB0" && usb_dmx_normalize_port("") == "");
    CHECK(usb_dmx_display_port(canon) == "COM3" && usb_dmx_display_port("COM3") == "COM3" && usb_dmx_display_port("/dev/ttyACM1") == "/dev/ttyACM1");

    std::vector<std::string> ports{"COM10", "COM2", "COM1", "COM2", "COM100"};
    usb_dmx_sort_ports(ports);
    CHECK((ports == std::vector<std::string>{"COM1", "COM2", "COM10", "COM100"}));

    std::vector<std::string> linux_ports{"/dev/ttyUSB10", "/dev/ttyUSB2", "/dev/ttyACM0", "/dev/ttyUSB0"};
    usb_dmx_sort_ports(linux_ports);
    CHECK((linux_ports == std::vector<std::string>{"/dev/ttyACM0", "/dev/ttyUSB0", "/dev/ttyUSB2", "/dev/ttyUSB10"}));

    // macOS: los salientes /dev/cu.* van antes que los /dev/tty.*.
    std::vector<std::string> mac{"/dev/tty.usbserial-1", "/dev/cu.usbserial-2", "/dev/cu.usbmodem9", "/dev/cu.usbmodem10"};
    usb_dmx_sort_ports(mac);
    CHECK((mac == std::vector<std::string>{"/dev/cu.usbmodem9", "/dev/cu.usbmodem10", "/dev/cu.usbserial-2", "/dev/tty.usbserial-1"}));
}

void test_diagnostics() {
    CHECK(usb_dmx_classify_win32_error(2) == UsbDmxError::NotFound && usb_dmx_classify_win32_error(3) == UsbDmxError::NotFound);
    CHECK(usb_dmx_classify_win32_error(5) == UsbDmxError::Busy && usb_dmx_classify_win32_error(32) == UsbDmxError::Busy);
    CHECK(usb_dmx_classify_win32_error(9999) == UsbDmxError::Other);
    CHECK(usb_dmx_classify_errno(ENOENT) == UsbDmxError::NotFound && usb_dmx_classify_errno(EBUSY) == UsbDmxError::Busy);
    CHECK(usb_dmx_classify_errno(EACCES) == UsbDmxError::PermissionDenied && usb_dmx_classify_errno(EIO) == UsbDmxError::Other);

    const auto has = [](const UsbDmxDiagnostic& d, const char* text) { return d.message.find(text) != std::string::npos; };
    auto d = usb_dmx_make_diagnostic(UsbDmxError::NotFound, "\\\\.\\COM4", 2, UsbDmxPlatform::Windows);
    CHECK(d.reason == UsbDmxError::NotFound && d.os_code == 2 && has(d, "VCP") && has(d, "COM4") && !has(d, "\\\\.\\"));
    d = usb_dmx_make_diagnostic(UsbDmxError::NotFound, "", 0, UsbDmxPlatform::Windows);
    CHECK(has(d, "Cargar VCP") && has(d, "ningún puerto"));
    d = usb_dmx_make_diagnostic(UsbDmxError::NotFound, "/dev/ttyUSB0", ENOENT, UsbDmxPlatform::Linux);
    CHECK(!has(d, "VCP") && has(d, "/dev/ttyUSB0"));
    d = usb_dmx_make_diagnostic(UsbDmxError::Busy, "COM3", 5, UsbDmxPlatform::Windows);
    CHECK(d.reason == UsbDmxError::Busy && has(d, "QLC+"));
    d = usb_dmx_make_diagnostic(UsbDmxError::PermissionDenied, "/dev/ttyUSB0", EACCES, UsbDmxPlatform::Linux);
    CHECK(has(d, "uucp") && has(d, "udev"));
    d = usb_dmx_make_diagnostic(UsbDmxError::PermissionDenied, "/dev/cu.usbserial-1", EACCES, UsbDmxPlatform::MacOS);
    CHECK(!has(d, "uucp") && !d.message.empty());
    CHECK(usb_dmx_make_diagnostic(UsbDmxError::None, "COM3", 0, UsbDmxPlatform::Windows).message.empty());
    CHECK(usb_dmx_make_diagnostic(UsbDmxError::Other, "COM3", 77, UsbDmxPlatform::Windows).message.find("77") != std::string::npos);

    // open() fallido deja el motivo estructurado; un éxito (si hubiera hardware) lo limpia.
    UsbDmxSender sender;
    std::string error;
    CHECK(!sender.open("/etc/passwd", UsbDmxProtocol::Pro, &error));
    CHECK(sender.diagnostic().reason == UsbDmxError::InvalidPort && sender.diagnostic().message == error);
#ifndef _WIN32
    error.clear();
    CHECK(!sender.open("/dev/ttyUSB999", UsbDmxProtocol::Pro, &error) && !sender.is_open());
    CHECK(sender.diagnostic().reason == UsbDmxError::NotFound && sender.diagnostic().os_code == ENOENT && !error.empty());
#endif
}

void test_scan_serial_ports() {
    const auto ports = scan_serial_ports();
    for (const auto& p : ports) CHECK(usb_dmx_valid_port(p)); // solo puertos que el emisor acepta
    for (std::size_t i = 1; i < ports.size(); ++i) CHECK(ports[i - 1] != ports[i]);
}

void test_sender_state() {
    UsbDmxSender sender;
    std::string error;
    CHECK(!sender.open("/etc/passwd", UsbDmxProtocol::Pro, &error) && !error.empty() && !sender.is_open());
    const std::array<uint8_t, 4> data{1, 2, 3, 4};
    CHECK(sender.send_dmx(data)); // cerrado o desactivado: sin efecto
    sender.set_enabled(true);
    CHECK(sender.send_dmx(data));
    sender.set_universe(2);
    CHECK(sender.universe() == 2);
}

} // namespace

int main() {
    test_pro_packet();
    test_ports_and_names();
    test_normalize_and_sort();
    test_diagnostics();
    test_scan_serial_ports();
    test_sender_state();
    if (g_failures) {
        std::fprintf(stderr, "%d fallo(s)\n", g_failures);
        return EXIT_FAILURE;
    }
    std::puts("test_usb_dmx: OK");
    return EXIT_SUCCESS;
}
