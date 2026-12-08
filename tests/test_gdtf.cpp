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

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "cuedmx/core/gdtf.hpp"
#include "gdtf_test_data.hpp"

using namespace cuedmx::core;

namespace {

int g_failures = 0;

#define CHECK(expr)                                                                \
    do {                                                                           \
        if (!(expr)) {                                                             \
            std::fprintf(stderr, "%s:%d: FALLO: %s\n", __FILE__, __LINE__, #expr); \
            ++g_failures;                                                          \
        }                                                                          \
    } while (0)

bool near(float a, float b) { return std::fabs(a - b) < 1e-4f; }

const ChannelDefinition* find_channel(const FixtureProfile& p, AttributeType type, uint16_t offset) {
    for (const auto& ch : p.channels) {
        if (ch.attribute == type && ch.offset == offset) return &ch;
    }
    return nullptr;
}

void test_inflate() {
    std::string expected;
    for (int i = 0; i < 400; ++i) expected += "Canal " + std::to_string(i) + " valor " + std::to_string((i * 37) % 256) + ";";
    std::vector<uint8_t> out;
    std::string error;
    CHECK(gdtf::inflate(gdtf_test::kDeflated, out, 1 << 20, &error));
    CHECK(std::string(out.begin(), out.end()) == expected);
    // Límite de tamaño (anti zip bomb) y datos truncados.
    CHECK(!gdtf::inflate(gdtf_test::kDeflated, out, 100, &error));
    CHECK(!gdtf::inflate(std::span<const uint8_t>(gdtf_test::kDeflated).first(40), out, 1 << 20, &error));
    CHECK(gdtf::inflate(gdtf_test::kStored, out, 1024, &error) && std::string(out.begin(), out.end()) == "hola stored");
}

void test_zip() {
    std::vector<uint8_t> out;
    std::string error;
    CHECK(gdtf::zip_extract(gdtf_test::kSpotGdtf, "description.xml", out, &error));
    CHECK(std::string(out.begin(), out.end()).find("<GDTF") != std::string::npos);
    CHECK(gdtf::zip_extract(gdtf_test::kSpotGdtf, "thumbnail.png", out, &error) && out.size() == 9);
    CHECK(!gdtf::zip_extract(gdtf_test::kSpotGdtf, "missing.xml", out, &error));
    const uint8_t garbage[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23};
    CHECK(!gdtf::zip_extract(garbage, "description.xml", out, &error));
}

void test_import() {
    gdtf::Import imported;
    std::string error;
    CHECK(gdtf::import_archive(gdtf_test::kSpotGdtf, imported, &error));
    if (!error.empty()) std::fprintf(stderr, "  %s\n", error.c_str());
    CHECK(imported.manufacturer == "Acme" && imported.name == "Spot & Wash 300");
    CHECK(imported.modes.size() == 2);
    if (imported.modes.size() != 2) return;

    const auto& standard = imported.modes[0];
    const FixtureProfile& p = standard.profile;
    CHECK(standard.name == "Standard" && p.model == "Spot & Wash 300 (Standard)" && p.manufacturer == "Acme");
    CHECK(p.footprint == 9 && p.channels.size() == 7);
    CHECK(validate_profile(p).empty());
    const auto* pan = find_channel(p, AttributeType::Pan, 0);
    CHECK(pan && pan->resolution == Resolution::Bit16 && pan->fine_offset == 1 && near(pan->default_value, 32768.0f / 65535.0f));
    const auto* tilt = find_channel(p, AttributeType::Tilt, 2);
    CHECK(tilt && tilt->fine_offset == 3 && near(tilt->default_value, 16384.0f / 65535.0f));
    const auto* dimmer = find_channel(p, AttributeType::Dimmer, 4);
    CHECK(dimmer && dimmer->resolution == Resolution::Bit8 && near(dimmer->default_value, 0.0f) && near(dimmer->highlight_value, 1.0f));
    CHECK(find_channel(p, AttributeType::Red, 5));
    const auto* gobo = find_channel(p, AttributeType::Gobo, 6);
    CHECK(gobo && near(gobo->default_value, 10.0f / 255.0f)); // función inicial "Open"
    CHECK(find_channel(p, AttributeType::PrismRotation, 7));
    CHECK(find_channel(p, AttributeType::Control, 8)); // Effects1: canal de control etiquetado
    // Avisos: solo el canal en DMXBreak 2 (el canal virtual se omite en silencio; Effects1 ya tiene equivalente).
    CHECK(standard.warnings.size() == 1);

    // Modo con GeometryReference: el canal de la celda se replica en cada instancia (DMXOffset 2 y 5).
    const FixtureProfile& pixel = imported.modes[1].profile;
    CHECK(pixel.footprint == 7 && pixel.channels.size() == 7 && validate_profile(pixel).empty());
    const auto* master = find_channel(pixel, AttributeType::Dimmer, 0);
    CHECK(master && near(master->default_value, 1.0f)); // Default en el DMXChannel (GDTF 1.0)
    CHECK(find_channel(pixel, AttributeType::Red, 1) && find_channel(pixel, AttributeType::Red, 4));
    CHECK(find_channel(pixel, AttributeType::Green, 2) && find_channel(pixel, AttributeType::Green, 5));
    CHECK(find_channel(pixel, AttributeType::Blue, 3) && find_channel(pixel, AttributeType::Blue, 6));
    // Cada GeometryReference es una celda direccionable: el Dimmer del Master es la instancia 0 y los colores se reparten
    // entre las celdas 1 y 2 (numeradas por posición DMX).
    CHECK(pixel.instance_count() == 2 && master->instance == 0);
    CHECK(find_channel(pixel, AttributeType::Red, 1)->instance == 1 && find_channel(pixel, AttributeType::Red, 4)->instance == 2);
    CHECK(find_channel(pixel, AttributeType::Green, 2)->instance == 1 && find_channel(pixel, AttributeType::Blue, 6)->instance == 2);
    // El modo estándar no tiene celdas.
    CHECK(p.instance_count() == 0);
}

void test_mapping_and_errors() {
    bool known = false;
    CHECK(gdtf::map_attribute("ColorAdd_UV", &known) == AttributeType::UV && known);
    CHECK(gdtf::map_attribute("Gobo2PosRotate") == AttributeType::Gobo2Rotation);
    CHECK(gdtf::map_attribute("Shutter1Strobe") == AttributeType::Shutter);
    CHECK(gdtf::map_attribute("Color1") == AttributeType::ColorWheel);
    CHECK(gdtf::map_attribute("Focus1") == AttributeType::Focus);
    CHECK(gdtf::map_attribute("PanTiltSpeed") == AttributeType::Speed);
    CHECK(gdtf::map_attribute("EffectsPos", &known) == AttributeType::Control && known);
    CHECK(gdtf::map_attribute("Effects1Pos") == AttributeType::Control);
    CHECK(gdtf::map_attribute("AnimationWheel", &known) == AttributeType::Control && known);
    CHECK(gdtf::map_attribute("PrismPos") == AttributeType::PrismRotation);
    CHECK(gdtf::map_attribute("Fog", &known) == AttributeType::Dummy && !known);

    gdtf::Import imported;
    std::string error;
    CHECK(!gdtf::parse_description("<GDTF><FixtureType Name=\"x\"></GDTF>", imported, &error));
    CHECK(!gdtf::parse_description("<Otro/>", imported, &error));
    CHECK(!gdtf::parse_description("<GDTF><FixtureType Name=\"x\"><DMXModes/></FixtureType></GDTF>", imported, &error));
    CHECK(gdtf::parse_description("<GDTF><FixtureType Name='Par &#233;'><DMXModes><DMXMode Name='M'><DMXChannels>"
                                  "<DMXChannel Offset='1'><LogicalChannel Attribute='Dimmer'/></DMXChannel>"
                                  "</DMXChannels></DMXMode></DMXModes></FixtureType></GDTF>",
                                  imported, &error));
    CHECK(imported.name == "Par \xC3\xA9" && imported.modes.size() == 1 && imported.modes[0].profile.model == "Par \xC3\xA9");

    // Rueda de color: tramos con nombre (de la rueda si el ChannelSet no lo trae) y color CIE xyY -> sRGB; el giro
    // (ChannelSet sin WheelSlotIndex) limita el último tramo pero no se lista.
    CHECK(gdtf::parse_description(
        "<GDTF><FixtureType Name='Beam'><Wheels><Wheel Name='C1'>"
        "<Slot Name='Open' Color='0.3127,0.3290,100'/><Slot Name='Red' Color='0.64,0.33,21.26'/><Slot Name='Blue' Color='0.15,0.06,7.22'/>"
        "</Wheel></Wheels><DMXModes><DMXMode Name='M'><DMXChannels><DMXChannel Offset='1'><LogicalChannel Attribute='Color1'>"
        "<ChannelFunction Name='Color1' Attribute='Color1' DMXFrom='0/1' Wheel='C1'>"
        "<ChannelSet Name='' DMXFrom='0/1' WheelSlotIndex='1'/><ChannelSet Name='Rojo' DMXFrom='10/1' WheelSlotIndex='2'/>"
        "<ChannelSet DMXFrom='20/1' WheelSlotIndex='3'/></ChannelFunction>"
        "<ChannelFunction Name='Spin' Attribute='Color1WheelSpin' DMXFrom='128/1'><ChannelSet Name='CW' DMXFrom='128/1'/></ChannelFunction>"
        "</LogicalChannel></DMXChannel></DMXChannels></DMXMode></DMXModes></FixtureType></GDTF>",
        imported, &error));
    const auto* wheel = imported.modes.empty() ? nullptr : find_channel(imported.modes[0].profile, AttributeType::ColorWheel, 0);
    CHECK(wheel && wheel->slots.size() == 3);
    if (wheel && wheel->slots.size() == 3) {
        const auto& s = wheel->slots;
        CHECK(s[0].name == "Open" && near(s[0].from, 0.0f) && near(s[0].to, 9.0f / 255.0f) && s[0].color == 0xFFFFFFFFu);
        CHECK(s[1].name == "Rojo" && near(s[1].from, 10.0f / 255.0f) && near(s[1].to, 19.0f / 255.0f) && s[1].color == 0xFF0000FFu);
        CHECK(s[2].name == "Blue" && near(s[2].to, 127.0f / 255.0f) && (s[2].color >> 8 & 0xFF) == 0xFF && (s[2].color >> 24) < 0x40);
    }
}

} // namespace

int main() {
    test_inflate();
    test_zip();
    test_import();
    test_mapping_and_errors();
    if (g_failures) {
        std::fprintf(stderr, "%d fallo(s)\n", g_failures);
        return EXIT_FAILURE;
    }
    std::puts("test_gdtf: OK");
    return EXIT_SUCCESS;
}
