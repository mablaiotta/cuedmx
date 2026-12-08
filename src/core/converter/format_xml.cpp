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


// Formatos XML del conversor: QLC+ (.qxf) y grandMA2 (.xml).

#include <algorithm>
#include <charconv>
#include <cmath>
#include <map>

#include "common.hpp"
#include "xml.hpp"

namespace cuedmx::converter {

using core::AttributeType;
using core::ChannelDefinition;
using core::FixtureProfile;
using core::Resolution;

namespace {

bool fail(std::string* error, std::string msg) {
    if (error) *error = std::move(msg);
    return false;
}

int to_int(const std::string& s, int fallback = 0) {
    int v = fallback;
    const std::string t = trim(s);
    if (std::from_chars(t.data(), t.data() + t.size(), v).ec != std::errc{}) return fallback;
    return v;
}

// ------------------------------------------------------------------ QLC+

const char* qlc_group(AttributeType a) noexcept {
    switch (a) {
    case AttributeType::Dimmer:
    case AttributeType::Red:
    case AttributeType::Green:
    case AttributeType::Blue:
    case AttributeType::White:
    case AttributeType::Amber:
    case AttributeType::UV:
    case AttributeType::Cyan:
    case AttributeType::Magenta:
    case AttributeType::Yellow:
    case AttributeType::WarmWhite:
    case AttributeType::ColdWhite: return "Intensity";
    case AttributeType::Pan:
    case AttributeType::PanFine: return "Pan";
    case AttributeType::Tilt:
    case AttributeType::TiltFine: return "Tilt";
    case AttributeType::ColorWheel: return "Colour";
    case AttributeType::Shutter: return "Shutter";
    case AttributeType::Gobo:
    case AttributeType::GoboRotation:
    case AttributeType::Gobo2:
    case AttributeType::Gobo2Rotation: return "Gobo";
    case AttributeType::Prism:
    case AttributeType::PrismRotation: return "Prism";
    case AttributeType::Focus:
    case AttributeType::Zoom:
    case AttributeType::Iris:
    case AttributeType::Frost: return "Beam";
    case AttributeType::Speed: return "Speed";
    default: return "Maintenance";
    }
}

const char* qlc_colour(AttributeType a) noexcept {
    switch (a) {
    case AttributeType::Red: return "Red";
    case AttributeType::Green: return "Green";
    case AttributeType::Blue: return "Blue";
    case AttributeType::White: return "White";
    case AttributeType::Amber: return "Amber";
    case AttributeType::UV: return "UV";
    case AttributeType::Cyan: return "Cyan";
    case AttributeType::Magenta: return "Magenta";
    case AttributeType::Yellow: return "Yellow";
    case AttributeType::WarmWhite: return "WarmWhite";
    case AttributeType::ColdWhite: return "ColdWhite";
    default: return nullptr;
    }
}

std::optional<AttributeType> qlc_colour_attr(const std::string& colour) {
    static const std::pair<const char*, AttributeType> table[] = {
        {"red", AttributeType::Red},         {"green", AttributeType::Green},       {"blue", AttributeType::Blue},
        {"white", AttributeType::White},     {"amber", AttributeType::Amber},       {"uv", AttributeType::UV},
        {"cyan", AttributeType::Cyan},       {"magenta", AttributeType::Magenta},   {"yellow", AttributeType::Yellow},
        {"warmwhite", AttributeType::WarmWhite}, {"coldwhite", AttributeType::ColdWhite}};
    const std::string low = to_lower(colour);
    for (const auto& [name, a] : table) {
        if (low == name) return a;
    }
    return std::nullopt;
}

struct QlcChannel {
    std::string name;
    AttributeType attr = AttributeType::Control;
    bool fine = false;
    float def = 0.0f;
    std::vector<core::ChannelSlot> slots;
};

QlcChannel read_qlc_channel(const xml::Node& n) {
    QlcChannel c;
    c.name = n.attr_or("Name");
    const xml::Node* group = n.child("Group");
    const std::string g = to_lower(group ? group->text : std::string{});
    c.fine = group && group->attr_or("Byte") == "1";
    std::string colour = n.child_text("Colour");
    if (colour.empty()) {
        const std::string preset = n.attr_or("Preset");
        if (preset.rfind("Intensity", 0) == 0 && preset.size() > 9) colour = preset.substr(9);
    }
    bool name_fine = false;
    const AttributeType by_name = attr_from_text(c.name, &name_fine);
    if (!c.fine) c.fine = name_fine && (g == "pan" || g == "tilt");
    if (g == "intensity") {
        const auto col = qlc_colour_attr(colour);
        c.attr = col ? *col : (colour.empty() ? AttributeType::Dimmer : by_name);
    } else if (g == "pan") {
        c.attr = AttributeType::Pan;
    } else if (g == "tilt") {
        c.attr = AttributeType::Tilt;
    } else if (g == "colour") {
        c.attr = qlc_colour_attr(colour).value_or(AttributeType::ColorWheel);
    } else if (g == "gobo") {
        c.attr = by_name == AttributeType::GoboRotation || by_name == AttributeType::Gobo2 || by_name == AttributeType::Gobo2Rotation ? by_name : AttributeType::Gobo;
    } else if (g == "shutter") {
        c.attr = AttributeType::Shutter;
    } else if (g == "prism") {
        c.attr = by_name == AttributeType::PrismRotation ? by_name : AttributeType::Prism;
    } else if (g == "speed") {
        c.attr = AttributeType::Speed;
    } else if (g == "beam") {
        c.attr = (by_name == AttributeType::Control) ? AttributeType::Control : by_name;
    } else {
        c.attr = by_name;
    }
    c.def = from_dmx8(to_int(n.attr_or("Default")));
    const bool indexed = c.attr == AttributeType::ColorWheel || c.attr == AttributeType::Gobo || c.attr == AttributeType::Gobo2;
    std::vector<const xml::Node*> caps;
    n.collect("Capability", caps);
    if (indexed && caps.size() > 1) {
        for (const xml::Node* cap : caps) {
            core::ChannelSlot s;
            s.name = cap->text;
            s.from = from_dmx8(to_int(cap->attr_or("Min")));
            s.to = from_dmx8(to_int(cap->attr_or("Max"), 255));
            s.color = hex_to_color(cap->attr_or("Color"));
            c.slots.push_back(std::move(s));
        }
    }
    return c;
}

} // namespace

bool parse_qlc(std::string_view text, Model& out, std::string* error) {
    xml::Node root;
    if (!xml::parse(text, root, error)) return false;
    const xml::Node* def = root.child("FixtureDefinition");
    if (!def) return fail(error, "QLC+: falta <FixtureDefinition>");
    Model model;
    model.manufacturer = def->child_text("Manufacturer");
    model.name = def->child_text("Model");
    if (model.manufacturer.empty()) model.manufacturer = "QLC+";
    if (model.name.empty()) return fail(error, "QLC+: falta <Model>");
    std::map<std::string, QlcChannel> channels;
    for (const xml::Node& c : def->children) {
        if (c.name == "Channel") channels.emplace(c.attr_or("Name"), read_qlc_channel(c));
    }
    for (const xml::Node& m : def->children) {
        if (m.name != "Mode") continue;
        ModelMode mode;
        mode.name = m.attr_or("Name", "Modo " + std::to_string(model.modes.size() + 1));
        std::vector<RawChannel> raw;
        for (const xml::Node& cn : m.children) {
            if (cn.name != "Channel") continue;
            const auto it = channels.find(cn.text);
            if (it == channels.end()) {
                mode.warnings.push_back("canal '" + cn.text + "' no está definido (omitido)");
                continue;
            }
            const QlcChannel& c = it->second;
            raw.push_back({.offset = to_int(cn.attr_or("Number")), .attr = c.attr, .fine = c.fine, .name = c.name, .default_value = c.def, .slots = c.slots});
        }
        if (raw.empty()) continue;
        build_mode(mode, std::move(raw), model.manufacturer, model.name);
        model.modes.push_back(std::move(mode));
    }
    if (model.modes.empty()) return fail(error, "QLC+: ningún modo con canales");
    if (model.modes.size() > 1) {
        for (ModelMode& m : model.modes) m.profile.model = model.name + " (" + m.name + ")";
    }
    out = std::move(model);
    return true;
}

bool serialize_qlc(const Model& model, std::vector<OutputFile>& out) {
    std::vector<FixtureProfile> profiles;
    for (const ModelMode& m : model.modes) profiles.push_back(normalized_for_export(m.profile));
    bool pan = false, tilt = false, color = false;
    for (const auto& p : profiles) {
        for (const auto& c : p.channels) {
            pan |= c.attribute == AttributeType::Pan;
            tilt |= c.attribute == AttributeType::Tilt;
            color |= c.attribute == AttributeType::Red || c.attribute == AttributeType::ColorWheel;
        }
    }
    xml::Writer w;
    w.open("FixtureDefinition", {{"xmlns", "http://www.qlcplus.org/FixtureDefinition"}});
    w.open("Creator");
    w.text("Name", {}, "CueDMX");
    w.text("Version", {}, "1.0.0");
    w.text("Author", {}, "Matías Alejandro Blaiotta");
    w.close();
    w.text("Manufacturer", {}, model.manufacturer);
    w.text("Model", {}, model.name);
    w.text("Type", {}, pan && tilt ? "Moving Head" : color ? "Color Changer" : "Dimmer");

    // Definiciones de canal únicas por nombre; el byte fino de un canal de 16 bits es "<nombre> Fine".
    std::vector<std::string> done;
    const auto emit = [&](const ChannelDefinition& c, const std::string& name, bool fine) {
        if (std::find(done.begin(), done.end(), name) != done.end()) return;
        done.push_back(name);
        w.open("Channel", {{"Name", name}, {"Default", std::to_string(fine ? 0 : to_dmx8(c.default_value))}});
        std::vector<std::pair<std::string, std::string>> group_attrs;
        if (const char* g = qlc_group(c.attribute); std::string(g) == "Pan" || std::string(g) == "Tilt") group_attrs.emplace_back("Byte", fine ? "1" : "0");
        w.text("Group", group_attrs, qlc_group(c.attribute));
        if (const char* colour = qlc_colour(c.attribute)) w.text("Colour", {}, colour);
        if (fine || c.slots.empty()) {
            w.text("Capability", {{"Min", "0"}, {"Max", "255"}}, fine ? name : core::channel_display_name(c));
        } else {
            for (const auto& s : c.slots) {
                xml::Writer::Attrs a{{"Min", std::to_string(to_dmx8(s.from))}, {"Max", std::to_string(to_dmx8(s.to))}};
                if (s.color) a.emplace_back("Color", color_to_hex(s.color));
                w.text("Capability", a, s.name.empty() ? "Slot" : s.name);
            }
        }
        w.close();
    };
    for (const auto& p : profiles) {
        for (const auto& c : p.channels) {
            const std::string name = export_channel_name(c);
            emit(c, name, false);
            if (c.resolution == Resolution::Bit16) emit(c, name + " Fine", true);
        }
    }
    for (std::size_t i = 0; i < profiles.size(); ++i) {
        w.open("Mode", {{"Name", model.modes[i].name}});
        for (const auto& c : profiles[i].channels) {
            const std::string name = export_channel_name(c);
            w.text("Channel", {{"Number", std::to_string(c.offset)}}, name);
            if (c.resolution == Resolution::Bit16) w.text("Channel", {{"Number", std::to_string(c.fine_offset)}}, name + " Fine");
        }
        w.open("Physical");
        w.leaf("Bulb", {{"Type", "LED"}, {"Lumens", "0"}, {"ColourTemperature", "0"}});
        w.leaf("Lens", {{"Name", "Other"}, {"DegreesMin", "0"}, {"DegreesMax", "0"}});
        w.leaf("Focus", {{"Type", "Fixed"}, {"PanMax", "0"}, {"TiltMax", "0"}});
        w.leaf("Layout", {{"Width", "1"}, {"Height", "1"}});
        w.leaf("Dimensions", {{"Weight", "0"}, {"Width", "0"}, {"Height", "0"}, {"Depth", "0"}});
        w.leaf("Power", {{"Consumption", "0"}, {"DmxConnector", "5-pin"}});
        w.close();
        w.close();
    }
    w.close();
    out.push_back({sanitize_filename(model.manufacturer + "_" + model.name) + ".qxf", w.str()});
    return true;
}

// ------------------------------------------------------------------ grandMA2 (.xml)
// Esquema: <MA><FixtureType name manufacturer ...><Modules><Module class><SubChannel index attribute name coarse fine
// default highlight>[<ChannelSet name dmx_from dmx_to color/>]</SubChannel>. coarse/fine son direcciones DMX 1..512 (0 = sin byte
// fino); default/highlight, el valor DMX del byte grueso (0..255); dmx_from/dmx_to, en la misma escala.

namespace {

struct MaName {
    AttributeType type;
    const char* name;
};

const MaName kMaNames[] = {
    {AttributeType::Dimmer, "DIM"},           {AttributeType::Pan, "PAN"},
    {AttributeType::Tilt, "TILT"},            {AttributeType::Red, "COLORRGB1"},
    {AttributeType::Green, "COLORRGB2"},      {AttributeType::Blue, "COLORRGB3"},
    {AttributeType::White, "COLORRGB4"},      {AttributeType::Amber, "COLORADD_A"},
    {AttributeType::UV, "COLORADD_UV"},       {AttributeType::Cyan, "COLORSUB_C"},
    {AttributeType::Magenta, "COLORSUB_M"},   {AttributeType::Yellow, "COLORSUB_Y"},
    {AttributeType::WarmWhite, "COLORADD_WW"}, {AttributeType::ColdWhite, "COLORADD_CW"},
    {AttributeType::ColorWheel, "COLOR1"},    {AttributeType::Shutter, "SHUTTER"},
    {AttributeType::Gobo, "GOBO1"},           {AttributeType::GoboRotation, "GOBO1_POS"},
    {AttributeType::Gobo2, "GOBO2"},          {AttributeType::Gobo2Rotation, "GOBO2_POS"},
    {AttributeType::Prism, "PRISM1"},         {AttributeType::PrismRotation, "PRISM1_POS"},
    {AttributeType::Focus, "FOCUS"},          {AttributeType::Zoom, "ZOOM"},
    {AttributeType::Iris, "IRIS"},            {AttributeType::Frost, "FROST"},
    {AttributeType::Speed, "SPEED"},          {AttributeType::Control, "CTRL"},
    {AttributeType::Dummy, "NOFEATURE"},
};

const char* ma_name(AttributeType t) noexcept {
    for (const auto& m : kMaNames) {
        if (m.type == t) return m.name;
    }
    return "CTRL";
}

AttributeType ma_attr(const std::string& name, bool* fine) {
    const std::string up = [&] {
        std::string s = name;
        for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        return s;
    }();
    for (const auto& m : kMaNames) {
        if (up == m.name) return m.type;
    }
    if (up == "COLORRGB_R" || up == "R") return AttributeType::Red;
    if (up == "COLORRGB_G" || up == "G") return AttributeType::Green;
    if (up == "COLORRGB_B" || up == "B") return AttributeType::Blue;
    if (up == "STROBE") return AttributeType::Shutter;
    return attr_from_text(name, fine);
}

const char* ma_class(AttributeType t) noexcept {
    switch (core::attribute_group(t)) {
    case core::AttributeFamily::Dimmer: return "Dimmer";
    case core::AttributeFamily::Position: return "Position";
    case core::AttributeFamily::Gobo: return "Gobo";
    case core::AttributeFamily::Color: return "Color";
    case core::AttributeFamily::Beam: return "Beam";
    default: return "Control";
    }
}

} // namespace

bool parse_ma2(std::string_view text, Model& out, std::string* error) {
    xml::Node root;
    if (!xml::parse(text, root, error)) return false;
    std::vector<const xml::Node*> types;
    root.collect("FixtureType", types);
    if (types.empty()) return fail(error, "MA2: no hay nodos <FixtureType>");
    Model model;
    model.manufacturer = types.front()->attr_or("manufacturer", "MA2");
    model.name = types.front()->attr_or("long_name");
    if (model.name.empty()) model.name = types.front()->attr_or("name", "Fixture MA2");
    for (const xml::Node* t : types) {
        ModelMode mode;
        mode.name = t->attr_or("mode", t->attr_or("name", "Modo " + std::to_string(model.modes.size() + 1)));
        std::vector<const xml::Node*> subs;
        t->collect("SubChannel", subs);
        std::vector<RawChannel> raw;
        for (const xml::Node* s : subs) {
            bool name_fine = false;
            const std::string attribute = s->attr_or("attribute");
            const AttributeType type = ma_attr(attribute.empty() ? s->attr_or("name") : attribute, &name_fine);
            const int coarse = to_int(s->attr_or("coarse"));
            const int fine = to_int(s->attr_or("fine"));
            if (coarse < 1) continue; // sin dirección DMX
            RawChannel r{.offset = coarse - 1, .attr = type, .name = s->attr_or("name", attribute), .default_value = from_dmx8(to_int(s->attr_or("default"))), .highlight = -1.0f, .slots = {}};
            if (const std::string* h = s->attr("highlight")) r.highlight = from_dmx8(to_int(*h));
            for (const xml::Node& set : s->children) {
                if (set.name != "ChannelSet") continue;
                core::ChannelSlot slot;
                slot.name = set.attr_or("name");
                slot.from = from_dmx8(to_int(set.attr_or("dmx_from")));
                slot.to = from_dmx8(to_int(set.attr_or("dmx_to"), 255));
                slot.color = hex_to_color(set.attr_or("color"));
                r.slots.push_back(std::move(slot));
            }
            raw.push_back(std::move(r));
            if (fine > 0) raw.push_back({.offset = fine - 1, .attr = type, .fine = true, .name = s->attr_or("name") + " Fine", .slots = {}});
        }
        if (raw.empty()) continue;
        build_mode(mode, std::move(raw), model.manufacturer, model.name);
        model.modes.push_back(std::move(mode));
    }
    if (model.modes.empty()) return fail(error, "MA2: ningún <FixtureType> con canales");
    if (model.modes.size() > 1) {
        for (ModelMode& m : model.modes) m.profile.model = model.name + " (" + m.name + ")";
    }
    out = std::move(model);
    return true;
}

bool serialize_ma2(const Model& model, std::vector<OutputFile>& out) {
    xml::Writer w;
    w.open("MA", {{"xmlns", "http://schemas.malighting.de/grandma2/xml/MA"}, {"major_vers", "3"}, {"minor_vers", "9"}, {"stream_vers", "0"}});
    w.leaf("Info", {{"datetime", "2026-01-01T00:00:00"}, {"showfile", "CueDMX 1.0.0"}});
    int index = 0;
    for (const ModelMode& mode : model.modes) {
        const FixtureProfile p = normalized_for_export(mode.profile);
        w.open("FixtureType", {{"index", std::to_string(index++)},
                               {"name", mode.name},
                               {"short_name", model.name.substr(0, 16)},
                               {"long_name", model.name},
                               {"manufacturer", model.manufacturer},
                               {"mode", mode.name},
                               {"channel_count", std::to_string(p.footprint)}});
        w.open("Modules");
        std::vector<const char*> classes;
        for (const auto& c : p.channels) {
            if (std::find_if(classes.begin(), classes.end(), [&](const char* k) { return std::string(k) == ma_class(c.attribute); }) == classes.end()) {
                classes.push_back(ma_class(c.attribute));
            }
        }
        int sub = 0;
        for (const char* cls : classes) {
            w.open("Module", {{"class", cls}});
            for (const auto& c : p.channels) {
                if (std::string(ma_class(c.attribute)) != cls) continue;
                xml::Writer::Attrs a{{"index", std::to_string(sub++)},
                                     {"attribute", ma_name(c.attribute)},
                                     {"name", export_channel_name(c)},
                                     {"coarse", std::to_string(c.offset + 1)},
                                     {"fine", std::to_string(c.resolution == Resolution::Bit16 ? c.fine_offset + 1 : 0)},
                                     {"default", std::to_string(to_dmx8(c.default_value))},
                                     {"highlight", std::to_string(to_dmx8(c.highlight_value))}};
                if (c.slots.empty()) {
                    w.leaf("SubChannel", a);
                } else {
                    w.open("SubChannel", a);
                    for (const auto& s : c.slots) {
                        xml::Writer::Attrs sa{{"name", s.name}, {"dmx_from", std::to_string(to_dmx8(s.from))}, {"dmx_to", std::to_string(to_dmx8(s.to))}};
                        if (s.color) sa.emplace_back("color", color_to_hex(s.color));
                        w.leaf("ChannelSet", sa);
                    }
                    w.close();
                }
            }
            w.close();
        }
        w.close();
        w.close();
    }
    w.close();
    out.push_back({sanitize_filename(model.manufacturer + "_" + model.name) + ".xml", w.str()});
    return true;
}

} // namespace cuedmx::converter
