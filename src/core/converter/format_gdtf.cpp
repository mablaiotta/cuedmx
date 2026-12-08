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


// Exportador GDTF (.gdtf = ZIP con description.xml, DIN SPEC 15800) con un escritor ZIP mínimo (método "stored").

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <set>

#include "common.hpp"
#include "xml.hpp"

namespace cuedmx::converter {

using core::AttributeType;
using core::ChannelDefinition;
using core::FixtureProfile;
using core::Resolution;

namespace {

uint32_t crc32(const std::string& data) {
    static const std::array<uint32_t, 256> table = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    uint32_t c = 0xFFFFFFFFu;
    for (const char ch : data) c = table[(c ^ static_cast<uint8_t>(ch)) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

void put16(std::string& o, uint16_t v) {
    o.push_back(static_cast<char>(v & 0xFF));
    o.push_back(static_cast<char>(v >> 8));
}
void put32(std::string& o, uint32_t v) {
    put16(o, static_cast<uint16_t>(v & 0xFFFF));
    put16(o, static_cast<uint16_t>(v >> 16));
}

// ZIP con un solo archivo almacenado sin comprimir (válido para cualquier lector ZIP; GDTF no exige DEFLATE).
std::string zip_single(const std::string& name, const std::string& data) {
    std::string out;
    const uint32_t crc = crc32(data);
    const auto size = static_cast<uint32_t>(data.size());
    put32(out, 0x04034b50);
    put16(out, 20);
    put16(out, 0);
    put16(out, 0);    // método 0: stored
    put16(out, 0);    // hora
    put16(out, 0x21); // fecha 1980-01-01
    put32(out, crc);
    put32(out, size);
    put32(out, size);
    put16(out, static_cast<uint16_t>(name.size()));
    put16(out, 0);
    out += name;
    out += data;
    const auto central_at = static_cast<uint32_t>(out.size());
    put32(out, 0x02014b50);
    put16(out, 20);
    put16(out, 20);
    put16(out, 0);
    put16(out, 0);
    put16(out, 0);
    put16(out, 0x21);
    put32(out, crc);
    put32(out, size);
    put32(out, size);
    put16(out, static_cast<uint16_t>(name.size()));
    put16(out, 0);
    put16(out, 0);
    put16(out, 0);
    put16(out, 0);
    put32(out, 0);
    put32(out, 0); // desplazamiento de la cabecera local
    out += name;
    const auto central_size = static_cast<uint32_t>(out.size()) - central_at;
    put32(out, 0x06054b50);
    put16(out, 0);
    put16(out, 0);
    put16(out, 1);
    put16(out, 1);
    put32(out, central_size);
    put32(out, central_at);
    put16(out, 0);
    return out;
}

const char* gdtf_attribute(AttributeType t) noexcept {
    switch (t) {
    case AttributeType::Dimmer: return "Dimmer";
    case AttributeType::Pan: return "Pan";
    case AttributeType::Tilt: return "Tilt";
    case AttributeType::Red: return "ColorAdd_R";
    case AttributeType::Green: return "ColorAdd_G";
    case AttributeType::Blue: return "ColorAdd_B";
    case AttributeType::White: return "ColorAdd_W";
    case AttributeType::Amber: return "ColorAdd_A";
    case AttributeType::UV: return "ColorAdd_UV";
    case AttributeType::Cyan: return "ColorSub_C";
    case AttributeType::Magenta: return "ColorSub_M";
    case AttributeType::Yellow: return "ColorSub_Y";
    case AttributeType::WarmWhite: return "ColorAdd_WW";
    case AttributeType::ColdWhite: return "ColorAdd_CW";
    case AttributeType::ColorWheel: return "Color1";
    case AttributeType::Shutter: return "Shutter1";
    case AttributeType::Gobo: return "Gobo1";
    case AttributeType::GoboRotation: return "Gobo1Pos";
    case AttributeType::Gobo2: return "Gobo2";
    case AttributeType::Gobo2Rotation: return "Gobo2Pos";
    case AttributeType::Prism: return "Prism1";
    case AttributeType::PrismRotation: return "Prism1Pos";
    case AttributeType::Focus: return "Focus1";
    case AttributeType::Zoom: return "Zoom";
    case AttributeType::Iris: return "Iris";
    case AttributeType::Frost: return "Frost1";
    case AttributeType::Speed: return "PanTiltSpeed";
    case AttributeType::Control: return "Control1";
    default: return "NoFeature";
    }
}

struct Feature {
    const char* group;
    const char* feature;
};

Feature gdtf_feature(AttributeType t) noexcept {
    switch (core::attribute_group(t)) {
    case core::AttributeFamily::Dimmer: return {"Dimmer", "Dimmer"};
    case core::AttributeFamily::Position: return {"Position", "PanTilt"};
    case core::AttributeFamily::Gobo: return {"Gobo", "Gobo"};
    case core::AttributeFamily::Color: return {"Color", "Color"};
    case core::AttributeFamily::Beam: return {"Beam", "Beam"};
    default: return {"Control", "Control"};
    }
}

std::string dmx_text(float normalized, int bytes) {
    const double max = std::pow(256.0, bytes) - 1.0;
    return std::to_string(static_cast<long long>(std::llround(std::clamp(normalized, 0.0f, 1.0f) * max))) + "/" + std::to_string(bytes);
}

// RGBA sRGB -> CIE 1931 "x,y,Y".
std::string cie_text(uint32_t rgba) {
    const auto lin = [](uint32_t v) {
        const double c = v / 255.0;
        return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
    };
    const double r = lin((rgba >> 24) & 0xFF), g = lin((rgba >> 16) & 0xFF), b = lin((rgba >> 8) & 0xFF);
    const double X = 0.4124 * r + 0.3576 * g + 0.1805 * b;
    const double Y = 0.2126 * r + 0.7152 * g + 0.0722 * b;
    const double Z = 0.0193 * r + 0.1192 * g + 0.9505 * b;
    const double sum = X + Y + Z;
    char buf[64];
    if (sum <= 0.0) std::snprintf(buf, sizeof buf, "0.3127,0.3290,0.0000");
    else std::snprintf(buf, sizeof buf, "%.4f,%.4f,%.4f", X / sum, Y / sum, Y * 100.0);
    return buf;
}

std::string guid(const std::string& seed) {
    uint64_t h[2] = {1469598103934665603ull, 1099511628211ull};
    for (const char c : seed) {
        h[0] = (h[0] ^ static_cast<uint8_t>(c)) * 1099511628211ull;
        h[1] = (h[1] ^ static_cast<uint8_t>(c)) * 14029467366897019727ull;
    }
    char buf[40];
    std::snprintf(buf, sizeof buf, "%08X-%04X-%04X-%04X-%012llX", static_cast<unsigned>(h[0] >> 32), static_cast<unsigned>((h[0] >> 16) & 0xFFFF),
                  static_cast<unsigned>(h[0] & 0xFFFF), static_cast<unsigned>(h[1] >> 48), static_cast<unsigned long long>(h[1] & 0xFFFFFFFFFFFFull));
    return buf;
}

std::string no_dots(std::string s) {
    std::replace(s.begin(), s.end(), '.', ' ');
    return s;
}

} // namespace

bool serialize_gdtf(const Model& model, std::vector<OutputFile>& out) {
    std::vector<FixtureProfile> profiles;
    for (const ModelMode& m : model.modes) profiles.push_back(normalized_for_export(m.profile));

    xml::Writer w;
    w.open("GDTF", {{"DataVersion", "1.2"}});
    w.open("FixtureType", {{"Name", model.name},
                           {"ShortName", model.name.substr(0, 16)},
                           {"LongName", model.name},
                           {"Manufacturer", model.manufacturer},
                           {"Description", "Exportado por CueDMX 1.0.0"},
                           {"FixtureTypeID", guid(model.manufacturer + "/" + model.name)},
                           {"Thumbnail", ""},
                           {"RefFT", ""},
                           {"CanHaveChildren", "No"}});

    std::set<AttributeType> used;
    for (const auto& p : profiles) {
        for (const auto& c : p.channels) used.insert(c.attribute);
    }
    w.open("AttributeDefinitions");
    w.leaf("ActivationGroups");
    w.open("FeatureGroups");
    std::set<std::pair<std::string, std::string>> features;
    for (const AttributeType t : used) features.emplace(gdtf_feature(t).group, gdtf_feature(t).feature);
    std::string current;
    for (const auto& [group, feature] : features) {
        if (group != current) {
            if (!current.empty()) w.close();
            w.open("FeatureGroup", {{"Name", group}, {"Pretty", group}});
            current = group;
        }
        w.leaf("Feature", {{"Name", feature}});
    }
    if (!current.empty()) w.close();
    w.close();
    w.open("Attributes");
    std::set<std::string> attr_done;
    for (const AttributeType t : used) {
        const std::string name = gdtf_attribute(t);
        if (!attr_done.insert(name).second) continue;
        const Feature f = gdtf_feature(t);
        w.leaf("Attribute", {{"Name", name}, {"Pretty", std::string(core::attribute_label(t))}, {"Feature", std::string(f.group) + "." + f.feature}});
    }
    w.close();
    w.close(); // AttributeDefinitions

    // Ruedas con nombre: una por canal con slots.
    w.open("Wheels");
    std::set<std::string> wheels_done;
    for (const auto& p : profiles) {
        for (const auto& c : p.channels) {
            if (c.slots.empty()) continue;
            const std::string wheel = no_dots(std::string(gdtf_attribute(c.attribute)) + "_" + std::to_string(c.offset + 1));
            if (!wheels_done.insert(wheel).second) continue;
            w.open("Wheel", {{"Name", wheel}});
            for (const auto& s : c.slots) {
                xml::Writer::Attrs a{{"Name", s.name.empty() ? "Slot" : s.name}};
                if (s.color) a.emplace_back("Color", cie_text(s.color));
                w.leaf("Slot", a);
            }
            w.close();
        }
    }
    w.close();
    w.leaf("PhysicalDescriptions");
    w.open("Models");
    w.leaf("Model", {{"Name", "Body"}, {"Length", "0.1"}, {"Width", "0.1"}, {"Height", "0.1"}, {"PrimitiveType", "Cube"}});
    w.close();
    w.open("Geometries");
    w.leaf("Geometry", {{"Name", "Body"}, {"Model", "Body"}});
    w.close();

    w.open("DMXModes");
    for (std::size_t i = 0; i < profiles.size(); ++i) {
        w.open("DMXMode", {{"Name", model.modes[i].name}, {"Geometry", "Body"}});
        w.open("DMXChannels");
        for (const ChannelDefinition& c : profiles[i].channels) {
            const int bytes = c.resolution == Resolution::Bit16 ? 2 : 1;
            const std::string attr = gdtf_attribute(c.attribute);
            const std::string fn_name = no_dots(c.attribute == AttributeType::Control || c.attribute == AttributeType::Dummy
                                                    ? (c.name.empty() ? attr : c.name)
                                                    : export_channel_name(c));
            const std::string offsets = std::to_string(c.offset + 1) + (bytes == 2 ? "," + std::to_string(c.fine_offset + 1) : std::string{});
            w.open("DMXChannel", {{"DMXBreak", "1"},
                                  {"Offset", offsets},
                                  {"InitialFunction", "Body_" + attr + "." + attr + "." + fn_name},
                                  {"Highlight", dmx_text(c.highlight_value, bytes)},
                                  {"Geometry", "Body"}});
            w.open("LogicalChannel", {{"Attribute", attr}, {"Snap", "No"}, {"Master", "None"}, {"MibFade", "0"}, {"DMXChangeTimeLimit", "0"}});
            xml::Writer::Attrs fa{{"Name", fn_name},
                                  {"Attribute", attr},
                                  {"OriginalAttribute", ""},
                                  {"DMXFrom", dmx_text(0.0f, bytes)},
                                  {"Default", dmx_text(c.default_value, bytes)},
                                  {"PhysicalFrom", "0"},
                                  {"PhysicalTo", "1"},
                                  {"RealFade", "0"}};
            if (c.slots.empty()) {
                w.leaf("ChannelFunction", fa);
            } else {
                fa.emplace_back("Wheel", no_dots(attr + "_" + std::to_string(c.offset + 1)));
                w.open("ChannelFunction", fa);
                int index = 1;
                for (const auto& s : c.slots) {
                    w.leaf("ChannelSet", {{"Name", s.name.empty() ? "Slot" : s.name},
                                          {"DMXFrom", dmx_text(s.from, bytes)},
                                          {"PhysicalFrom", "0"},
                                          {"PhysicalTo", "1"},
                                          {"WheelSlotIndex", std::to_string(index++)}});
                }
                w.close();
            }
            w.close();
            w.close();
        }
        w.close();
        w.leaf("Relations");
        w.leaf("FTMacros");
        w.close();
    }
    w.close();
    w.leaf("Revisions");
    w.leaf("FTPresets");
    w.leaf("Protocols");
    w.close(); // FixtureType
    w.close(); // GDTF

    out.push_back({sanitize_filename(model.manufacturer + "_" + model.name) + ".gdtf", zip_single("description.xml", w.str())});
    return true;
}

} // namespace cuedmx::converter
