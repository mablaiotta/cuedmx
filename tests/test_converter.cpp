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


// Conversor de librerías: lectura y escritura de los 5 formatos y ida y vuelta entre todos ellos.

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>

#include "cuedmx/converter/converter.hpp"

using namespace cuedmx;
using namespace cuedmx::converter;
using core::AttributeType;
using core::ChannelDefinition;
using core::Resolution;

namespace {

int g_failures = 0;

#define CHECK(expr)                                                                \
    do {                                                                           \
        if (!(expr)) {                                                             \
            std::fprintf(stderr, "%s:%d: FALLO: %s\n", __FILE__, __LINE__, #expr); \
            ++g_failures;                                                          \
        }                                                                          \
    } while (0)

Model sample() {
    Model m;
    m.manufacturer = "Acme";
    m.name = "Spot Test";
    ModelMode mode;
    mode.name = "Estandar";
    auto& p = mode.profile;
    p.manufacturer = m.manufacturer;
    p.model = m.name;
    const auto add = [&](AttributeType a, int off, Resolution r = Resolution::Bit8, float def = 0.0f) {
        ChannelDefinition c{.attribute = a};
        c.offset = static_cast<uint16_t>(off);
        c.resolution = r;
        c.fine_offset = static_cast<uint16_t>(r == Resolution::Bit16 ? off + 1 : off + 1);
        c.default_value = def;
        c.highlight_value = a == AttributeType::Dimmer ? 1.0f : def;
        p.channels.push_back(c);
        return &p.channels.back();
    };
    add(AttributeType::Pan, 0, Resolution::Bit16, 0.5f);
    add(AttributeType::Tilt, 2, Resolution::Bit16, 0.5f);
    add(AttributeType::Dimmer, 4);
    add(AttributeType::Red, 5);
    add(AttributeType::Green, 6);
    add(AttributeType::Blue, 7);
    add(AttributeType::Shutter, 8);
    auto* wheel = add(AttributeType::ColorWheel, 9);
    wheel->slots = {{"Open", 0.0f, 20.0f / 255.0f, 0xFFFFFFFFu}, {"Red", 21.0f / 255.0f, 40.0f / 255.0f, 0xFF0000FFu}, {"Blue", 41.0f / 255.0f, 1.0f, 0x0000FFFFu}};
    add(AttributeType::Gobo, 10);
    add(AttributeType::Zoom, 11, Resolution::Bit8, 0.25f);
    auto* ctl = add(AttributeType::Control, 12);
    ctl->name = "Reset";
    p.footprint = core::required_footprint(p);
    mode.profile = p;
    m.modes.push_back(mode);
    return m;
}

bool near(float a, float b) { return std::fabs(a - b) < 0.01f; }

// Compara lo esencial: atributo, offset, resolución y valor por defecto de cada canal (y slots del color).
void check_equivalent(const Model& a, const Model& b, const char* label) {
    if (a.modes.size() != b.modes.size()) {
        std::fprintf(stderr, "%s: distinto número de modos\n", label);
        ++g_failures;
        return;
    }
    const auto& pa = a.modes[0].profile;
    const auto& pb = b.modes[0].profile;
    if (pa.channels.size() != pb.channels.size()) {
        std::fprintf(stderr, "%s: %zu canales vs %zu\n", label, pa.channels.size(), pb.channels.size());
        ++g_failures;
        return;
    }
    for (std::size_t i = 0; i < pa.channels.size(); ++i) {
        const auto& x = pa.channels[i];
        const auto& y = pb.channels[i];
        const bool ok = x.attribute == y.attribute && x.offset == y.offset && x.resolution == y.resolution &&
                        (x.resolution == Resolution::Bit8 || x.fine_offset == y.fine_offset) && near(x.default_value, y.default_value) &&
                        x.slots.size() == y.slots.size();
        if (!ok) {
            std::fprintf(stderr, "%s: canal %zu difiere (attr %d/%d off %u/%u)\n", label, i, static_cast<int>(x.attribute), static_cast<int>(y.attribute), x.offset, y.offset);
            ++g_failures;
        }
    }
    CHECK(pa.footprint == pb.footprint);
    if (!pa.channels.empty() && !pa.channels[7].slots.empty() && pb.channels[7].slots.size() == pa.channels[7].slots.size()) {
        CHECK(pb.channels[7].slots[1].name == "Red" && near(pb.channels[7].slots[1].from, 21.0f / 255.0f));
    }
}

void test_roundtrip_all_formats() {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "cuedmx_converter_test";
    fs::remove_all(dir);
    const Model original = sample();
    for (int f = 0; f < kFormatCount; ++f) {
        const auto fmt = static_cast<Format>(f);
        const fs::path out = dir / format_id(fmt);
        std::vector<std::string> written;
        std::string error;
        CHECK(write_library(original, fmt, out.string(), &written, &error));
        CHECK(written.size() == 1);
        if (written.empty()) continue;
        CHECK(detect_format(written[0]) == fmt);
        Model back;
        CHECK(read_library(written[0], back, &error));
        CHECK(back.manufacturer == "Acme");
        check_equivalent(original, back, format_label(fmt));
        // N <-> M: de ese formato a todos los demás
        for (int g = 0; g < kFormatCount; ++g) {
            const auto fmt2 = static_cast<Format>(g);
            std::vector<std::string> written2;
            CHECK(write_library(back, fmt2, (dir / "x" / format_id(fmt) / format_id(fmt2)).string(), &written2, &error));
            Model again;
            CHECK(!written2.empty() && read_library(written2[0], again, &error));
            if (!written2.empty()) check_equivalent(original, again, (std::string(format_id(fmt)) + "->" + format_id(fmt2)).c_str());
        }
    }
    fs::remove_all(dir);
}

void test_gdtf_is_valid_zip_and_names() {
    std::vector<OutputFile> files;
    CHECK(serialize_library(sample(), Format::Gdtf, files));
    CHECK(files.size() == 1 && files[0].name == "Acme_Spot_Test.gdtf");
    CHECK(files[0].content.rfind("PK\x03\x04", 0) == 0 && files[0].content.find("description.xml") != std::string::npos);
    Model m;
    std::string error;
    CHECK(parse_library(files[0].content, Format::Gdtf, m, &error) && m.modes[0].profile.channels.size() == 11);
    // los nombres de canal de control se conservan
    CHECK(m.modes[0].profile.channels.back().name == "Reset");
}

void test_multimode_and_batch() {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "cuedmx_converter_batch";
    fs::remove_all(dir);
    Model m = sample();
    ModelMode compact = m.modes[0];
    compact.name = "Compacto";
    compact.profile.channels.resize(5);
    compact.profile.footprint = core::required_footprint(compact.profile);
    m.modes.push_back(compact);
    // QLC+ y MA2: un archivo con los dos modos; cdjf y fxt: un archivo por modo
    std::vector<OutputFile> files;
    CHECK(serialize_library(m, Format::Qlc, files) && files.size() == 1);
    files.clear();
    CHECK(serialize_library(m, Format::CueDMX, files) && files.size() == 2);
    files.clear();
    CHECK(serialize_library(m, Format::Ma2, files) && files.size() == 1);
    Model back;
    CHECK(parse_library(files[0].content, Format::Ma2, back) && back.modes.size() == 2 && back.modes[1].profile.channels.size() == 5);

    // lote: carpeta -> otro formato
    CHECK(write_library(m, Format::CueDMX, (dir / "in").string()));
    std::ofstream(dir / "in" / "notas.txt") << "no es una librería";
    std::ofstream(dir / "in" / "roto.qxf") << "<nada";
    const BatchResult r = convert_path((dir / "in").string(), Format::Qlc, (dir / "out").string());
    CHECK(r.converted == 2 && r.failed == 1 && r.skipped == 1);
    CHECK(fs::exists(dir / "out"));
    CHECK(!format_from_id("nope") && format_from_id("MA3") == Format::Gdtf && format_from_id(".qxf") == Format::Qlc && format_from_id("qlc+") == Format::Qlc);
    fs::remove_all(dir);
}

void test_text_parsers() {
    // QLC+ escrito a mano: grupo Intensity con Colour, canal fino y capacidades con color
    const char* qxf =
        "<?xml version=\"1.0\"?><FixtureDefinition xmlns=\"http://www.qlcplus.org/FixtureDefinition\">"
        "<Creator><Name>QLC+</Name></Creator><Manufacturer>Foo</Manufacturer><Model>Bar</Model><Type>Moving Head</Type>"
        "<Channel Name=\"Pan\"><Group Byte=\"0\">Pan</Group></Channel><Channel Name=\"Pan Fine\"><Group Byte=\"1\">Pan</Group></Channel>"
        "<Channel Name=\"Rojo\"><Group Byte=\"0\">Intensity</Group><Colour>Red</Colour></Channel>"
        "<Channel Name=\"Gobos\"><Group Byte=\"0\">Gobo</Group><Capability Min=\"0\" Max=\"9\">Open</Capability>"
        "<Capability Min=\"10\" Max=\"255\" Color=\"#ff0000\">Star &amp; Dots</Capability></Channel>"
        "<Mode Name=\"Basic\"><Channel Number=\"0\">Pan</Channel><Channel Number=\"1\">Pan Fine</Channel>"
        "<Channel Number=\"2\">Rojo</Channel><Channel Number=\"3\">Gobos</Channel></Mode></FixtureDefinition>";
    Model m;
    std::string error;
    CHECK(parse_library(qxf, Format::Qlc, m, &error));
    const auto& ch = m.modes[0].profile.channels;
    CHECK(ch.size() == 3 && ch[0].attribute == AttributeType::Pan && ch[0].resolution == Resolution::Bit16 && ch[0].fine_offset == 1);
    CHECK(ch[1].attribute == AttributeType::Red && ch[2].attribute == AttributeType::Gobo && ch[2].slots.size() == 2 && ch[2].slots[1].name == "Star & Dots");
    CHECK(!parse_library("<FixtureDefinition><Model>x</Model></FixtureDefinition>", Format::Qlc, m, &error));

    const char* fxt = "[Fixture]\nManufacturer=Foo\nName=Wash\nChannel1=Dimmer\nChannel2=Red\nChannel3=Pan\nChannel4=Pan Fine\n";
    CHECK(parse_library(fxt, Format::Freestyler, m, &error));
    CHECK(m.modes[0].profile.channels.size() == 3 && m.modes[0].profile.channels[2].resolution == Resolution::Bit16);
    CHECK(!parse_library("sin cabecera", Format::Freestyler, m, &error));
    CHECK(!parse_library("<MA><Info/></MA>", Format::Ma2, m, &error));
}

} // namespace

int main() {
    test_roundtrip_all_formats();
    test_gdtf_is_valid_zip_and_names();
    test_multimode_and_batch();
    test_text_parsers();
    if (g_failures) {
        std::fprintf(stderr, "%d fallo(s)\n", g_failures);
        return EXIT_FAILURE;
    }
    std::puts("test_converter: OK");
    return EXIT_SUCCESS;
}
