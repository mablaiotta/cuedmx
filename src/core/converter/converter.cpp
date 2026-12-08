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


#include "cuedmx/converter/converter.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

#include "cuedmx/core/json.hpp"
#include "cuedmx/core/showfile.hpp"
#include "cuedmx/core/sub_fixture.hpp"
#include "common.hpp"

namespace cuedmx::converter {

using core::AttributeType;
using core::ChannelDefinition;
using core::FixtureProfile;
using core::Resolution;

// ------------------------------------------------------------------ utilidades

std::string to_lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

std::string trim(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
    return std::string(s);
}

std::string sanitize_filename(std::string_view s) {
    std::string out;
    for (const char c : s) {
        const bool ok = std::isalnum(static_cast<unsigned char>(c)) && static_cast<unsigned char>(c) < 0x80;
        out.push_back(ok || c == '-' || c == '.' ? c : '_');
    }
    while (!out.empty() && out.front() == '.') out.erase(out.begin());
    return out.empty() ? std::string("fixture") : out;
}

int to_dmx8(float normalized) noexcept { return static_cast<int>(std::lround(std::clamp(normalized, 0.0f, 1.0f) * 255.0f)); }
float from_dmx8(double value) noexcept { return static_cast<float>(std::clamp(value / 255.0, 0.0, 1.0)); }

std::string color_to_hex(uint32_t rgba) {
    if (rgba == 0) return {};
    char buf[8];
    std::snprintf(buf, sizeof buf, "#%02X%02X%02X", (rgba >> 24) & 0xFF, (rgba >> 16) & 0xFF, (rgba >> 8) & 0xFF);
    return buf;
}

uint32_t hex_to_color(std::string_view hex) noexcept {
    if (hex.size() != 7 || hex.front() != '#') return 0;
    uint32_t rgb = 0;
    if (std::from_chars(hex.data() + 1, hex.data() + 7, rgb, 16).ec != std::errc{}) return 0;
    return (rgb << 8) | 0xFFu;
}

AttributeType attr_from_text(std::string_view text, bool* fine) {
    const std::string low = to_lower(text);
    std::vector<std::string> words;
    std::string cur;
    for (const char c : low) {
        if (std::isalnum(static_cast<unsigned char>(c))) {
            cur.push_back(c);
        } else if (!cur.empty()) {
            words.push_back(std::move(cur));
            cur.clear();
        }
    }
    if (!cur.empty()) words.push_back(std::move(cur));
    const auto has = [&](std::string_view w) { return std::find(words.begin(), words.end(), w) != words.end(); };
    const auto starts = [&](std::string_view p) {
        return std::any_of(words.begin(), words.end(), [&](const std::string& w) { return w.rfind(p, 0) == 0; });
    };
    if (fine) *fine = has("fine") || has("lsb") || has("16bit") || starts("fino");
    const bool rot = low.find("rot") != std::string::npos || low.find("spin") != std::string::npos || low.find("index") != std::string::npos || has("pos");
    if (has("pan")) return has("speed") ? AttributeType::Speed : AttributeType::Pan;
    if (has("tilt")) return has("speed") ? AttributeType::Speed : AttributeType::Tilt;
    if (starts("gobo")) {
        const bool second = low.find("gobo2") != std::string::npos || has("2");
        if (second) return rot ? AttributeType::Gobo2Rotation : AttributeType::Gobo2;
        return rot ? AttributeType::GoboRotation : AttributeType::Gobo;
    }
    if (starts("prism")) return rot ? AttributeType::PrismRotation : AttributeType::Prism;
    if (starts("shutter") || starts("strobe") || starts("obturador")) return AttributeType::Shutter;
    if (has("dimmer") || has("intensity") || has("intensidad") || has("dim") || has("master")) return AttributeType::Dimmer;
    if (has("warm") || has("warmwhite")) return AttributeType::WarmWhite;
    if (has("cold") || has("coldwhite") || has("cool")) return AttributeType::ColdWhite;
    if (has("red") || has("rojo") || has("r")) return AttributeType::Red;
    if (has("green") || has("verde") || has("g")) return AttributeType::Green;
    if (has("blue") || has("azul") || has("b")) return AttributeType::Blue;
    if (has("white") || has("blanco") || has("w")) return AttributeType::White;
    if (has("amber") || has("ambar") || has("a")) return AttributeType::Amber;
    if (has("uv") || has("ultraviolet")) return AttributeType::UV;
    if (has("cyan")) return AttributeType::Cyan;
    if (has("magenta")) return AttributeType::Magenta;
    if (has("yellow") || has("amarillo")) return AttributeType::Yellow;
    if (starts("colo") || starts("cct")) return AttributeType::ColorWheel;
    if (has("focus") || has("enfoque")) return AttributeType::Focus;
    if (has("zoom")) return AttributeType::Zoom;
    if (has("iris")) return AttributeType::Iris;
    if (has("frost")) return AttributeType::Frost;
    if (has("speed") || has("velocidad")) return AttributeType::Speed;
    if (const auto known = core::attribute_from_name(low); known && *known != AttributeType::Dummy) return *known;
    return AttributeType::Control;
}

void build_mode(ModelMode& mode, std::vector<RawChannel> raw, const std::string& manufacturer, const std::string& model) {
    std::stable_sort(raw.begin(), raw.end(), [](const RawChannel& a, const RawChannel& b) { return a.offset < b.offset; });
    FixtureProfile& p = mode.profile;
    p.manufacturer = manufacturer;
    p.model = model;
    p.channels.clear();
    for (const RawChannel& r : raw) {
        if (r.offset < 0 || r.offset > 511) {
            mode.warnings.push_back("canal '" + r.name + "' fuera de 1..512 (omitido)");
            continue;
        }
        if (r.fine) {
            auto it = std::find_if(p.channels.rbegin(), p.channels.rend(), [&](const ChannelDefinition& c) {
                return c.attribute == r.attr && c.resolution == Resolution::Bit8;
            });
            if (it != p.channels.rend()) {
                it->resolution = Resolution::Bit16;
                it->fine_offset = static_cast<uint16_t>(r.offset);
                continue;
            }
            mode.warnings.push_back("canal fino '" + r.name + "' sin canal grueso (importado como relleno)");
            ChannelDefinition pad{.attribute = AttributeType::Dummy};
            pad.offset = static_cast<uint16_t>(r.offset);
            pad.fine_offset = pad.offset;
            pad.name = r.name;
            pad.highlight_value = 0.0f;
            p.channels.push_back(std::move(pad));
            continue;
        }
        ChannelDefinition c{.attribute = r.attr};
        c.offset = static_cast<uint16_t>(r.offset);
        c.fine_offset = static_cast<uint16_t>(r.offset + 1);
        c.default_value = std::clamp(r.default_value, 0.0f, 1.0f);
        c.highlight_value = r.highlight >= 0.0f ? r.highlight : (r.attr == AttributeType::Dimmer ? 1.0f : c.default_value);
        c.slots = r.slots;
        if (r.attr == AttributeType::Control || r.attr == AttributeType::Dummy) c.name = r.name;
        p.channels.push_back(std::move(c));
    }
    p.footprint = core::required_footprint(p);
    if (const auto errors = core::validate_profile(p); !errors.empty()) mode.warnings.push_back("Perfil incoherente: " + errors.front());
}

FixtureProfile normalized_for_export(const FixtureProfile& profile) {
    FixtureProfile out = profile;
    std::vector<ChannelDefinition> kept;
    std::vector<ChannelDefinition> fines;
    for (auto& c : out.channels) (c.attribute == AttributeType::PanFine || c.attribute == AttributeType::TiltFine ? fines : kept).push_back(c);
    for (const auto& f : fines) {
        const AttributeType coarse = f.attribute == AttributeType::PanFine ? AttributeType::Pan : AttributeType::Tilt;
        auto it = std::find_if(kept.begin(), kept.end(), [&](const ChannelDefinition& c) {
            return c.attribute == coarse && c.instance == f.instance && c.resolution == Resolution::Bit8;
        });
        if (it != kept.end()) {
            it->resolution = Resolution::Bit16;
            it->fine_offset = f.offset;
        } else {
            kept.push_back(f); // sin canal grueso: se conserva tal cual
        }
    }
    out.channels = std::move(kept);
    std::stable_sort(out.channels.begin(), out.channels.end(), [](const ChannelDefinition& a, const ChannelDefinition& b) { return a.offset < b.offset; });
    return out;
}

std::string export_channel_name(const ChannelDefinition& channel) {
    std::string name = core::channel_display_name(channel);
    if (channel.instance > 0) name += " " + std::to_string(channel.instance);
    return name;
}

// ------------------------------------------------------------------ formatos

const char* format_id(Format f) noexcept {
    switch (f) {
    case Format::CueDMX: return "cdjf";
    case Format::Gdtf: return "gdtf";
    case Format::Ma2: return "ma2";
    case Format::Qlc: return "qlc";
    case Format::Freestyler: return "fxt";
    }
    return "";
}

const char* format_label(Format f) noexcept {
    switch (f) {
    case Format::CueDMX: return "CueDMX (.cdjf)";
    case Format::Gdtf: return "GDTF / MA3 (.gdtf)";
    case Format::Ma2: return "MA2 (.xml)";
    case Format::Qlc: return "QLC+ (.qxf)";
    case Format::Freestyler: return "Freestyler (.fxt)";
    }
    return "";
}

const char* format_extension(Format f) noexcept {
    switch (f) {
    case Format::CueDMX: return ".cdjf";
    case Format::Gdtf: return ".gdtf";
    case Format::Ma2: return ".xml";
    case Format::Qlc: return ".qxf";
    case Format::Freestyler: return ".fxt";
    }
    return "";
}

std::optional<Format> format_from_id(std::string_view id) noexcept {
    std::string s = to_lower(id);
    if (!s.empty() && s.front() == '.') s.erase(s.begin());
    if (s == "cdjf" || s == "cuedmx" || s == "candileja" || s == "json") return Format::CueDMX;
    if (s == "gdtf" || s == "ma3") return Format::Gdtf;
    if (s == "ma2" || s == "xml" || s == "grandma2") return Format::Ma2;
    if (s == "qlc" || s == "qlc+" || s == "qxf") return Format::Qlc;
    if (s == "fxt" || s == "freestyler") return Format::Freestyler;
    return std::nullopt;
}

std::optional<Format> detect_format(std::string_view path) noexcept {
    const auto dot = path.rfind('.');
    if (dot == std::string_view::npos) return std::nullopt;
    return format_from_id(path.substr(dot));
}

// ------------------------------------------------------------------ CueDMX (.cdjf)

namespace {

bool fail(std::string* error, std::string msg) {
    if (error) *error = std::move(msg);
    return false;
}

bool parse_cdjf(std::string_view text, Model& out, std::string* error) {
    std::string parse_error;
    const auto root = core::json::parse(text, &parse_error);
    if (!root) return fail(error, "JSON: " + parse_error);
    FixtureProfile profile;
    // Archivo de librería {"format": "candileja-fixture", "profile": {...}} o perfil suelto.
    const core::json::Value* body = root->is_object() ? root->find("profile") : nullptr;
    if (body && root->find("format") && root->find("format")->as_string() != "candileja-fixture") return fail(error, "no es un perfil de fixture de CueDMX");
    if (!core::profile_from_json(body ? *body : *root, profile, error)) return false;
    Model model;
    model.manufacturer = profile.manufacturer;
    model.name = profile.model;
    ModelMode mode;
    mode.name = "Default";
    mode.profile = std::move(profile);
    model.modes.push_back(std::move(mode));
    out = std::move(model);
    return true;
}

bool serialize_cdjf(const Model& model, std::vector<OutputFile>& out) {
    const bool multi = model.modes.size() > 1;
    for (const ModelMode& mode : model.modes) {
        FixtureProfile p = mode.profile;
        p.manufacturer = model.manufacturer.empty() ? p.manufacturer : model.manufacturer;
        p.model = multi ? model.name + " (" + mode.name + ")" : (model.name.empty() ? p.model : model.name);
        std::string base = p.manufacturer + "_" + p.model;
        core::json::Value root = core::json::Value::object();
        root.set("format", "candileja-fixture");
        root.set("version", 1);
        root.set("profile", core::profile_to_json(p));
        out.push_back({sanitize_filename(base) + ".cdjf", root.dump(2)});
    }
    return !out.empty();
}

// ------------------------------------------------------------------ Freestyler (.fxt, texto plano tipo INI)

struct IniSection {
    std::string name;
    std::vector<std::pair<std::string, std::string>> items;
    [[nodiscard]] std::string get(std::string_view key) const {
        for (const auto& [k, v] : items) {
            if (k == key) return v;
        }
        return {};
    }
};

std::vector<IniSection> parse_ini(std::string_view text) {
    std::vector<IniSection> sections(1);
    std::istringstream in{std::string(text)};
    std::string line;
    while (std::getline(in, line)) {
        line = trim(line);
        if (line.empty() || line.front() == ';' || line.front() == '#') continue;
        if (line.front() == '[' && line.back() == ']') {
            sections.push_back({to_lower(trim(line.substr(1, line.size() - 2))), {}});
            continue;
        }
        const auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        sections.back().items.emplace_back(to_lower(trim(line.substr(0, eq))), trim(line.substr(eq + 1)));
    }
    return sections;
}

int to_int(const std::string& s, int fallback = 0) {
    int v = fallback;
    const std::string t = trim(s);
    if (std::from_chars(t.data(), t.data() + t.size(), v).ec != std::errc{}) return fallback;
    return v;
}

bool parse_fxt(std::string_view text, Model& out, std::string* error) {
    const auto sections = parse_ini(text);
    const IniSection* fixture = nullptr;
    for (const auto& s : sections) {
        if (s.name == "fixture") fixture = &s;
    }
    if (!fixture) return fail(error, "Freestyler: falta la sección [Fixture]");
    Model model;
    model.manufacturer = fixture->get("manufacturer");
    model.name = fixture->get("name");
    if (model.manufacturer.empty()) model.manufacturer = "Freestyler";
    if (model.name.empty()) return fail(error, "Freestyler: falta Name en [Fixture]");

    // channel number (1-based) -> descripción
    struct Entry {
        std::string name, function;
        int fine = 0;
        float def = 0.0f, hl = -1.0f;
        std::vector<core::ChannelSlot> slots;
    };
    std::map<int, Entry> entries;
    for (const auto& [k, v] : fixture->items) { // forma plana: ChannelN=Nombre
        if (k.rfind("channel", 0) == 0 && k.size() > 7 && std::isdigit(static_cast<unsigned char>(k[7]))) entries[to_int(k.substr(7))].name = v;
    }
    for (const auto& s : sections) {
        if (s.name.rfind("channel", 0) != 0 || s.name.size() <= 7) continue;
        const int n = to_int(s.name.substr(7));
        if (n < 1 || n > 512) continue;
        Entry& e = entries[n];
        if (!s.get("name").empty()) e.name = s.get("name");
        e.function = s.get("function");
        e.fine = to_int(s.get("fine"));
        if (!s.get("default").empty()) e.def = from_dmx8(to_int(s.get("default")));
        if (!s.get("highlight").empty()) e.hl = from_dmx8(to_int(s.get("highlight")));
        for (const auto& [k, v] : s.items) {
            if (k.rfind("slot", 0) != 0) continue;
            // "desde-hasta|nombre|#RRGGBB"
            const auto bar1 = v.find('|');
            const auto dash = v.find('-');
            if (dash == std::string::npos || (bar1 != std::string::npos && dash > bar1)) continue;
            core::ChannelSlot slot;
            slot.from = from_dmx8(to_int(v.substr(0, dash)));
            slot.to = from_dmx8(to_int(v.substr(dash + 1, bar1 == std::string::npos ? std::string::npos : bar1 - dash - 1), 255));
            if (bar1 != std::string::npos) {
                const auto bar2 = v.find('|', bar1 + 1);
                slot.name = trim(v.substr(bar1 + 1, bar2 == std::string::npos ? std::string::npos : bar2 - bar1 - 1));
                if (bar2 != std::string::npos) slot.color = hex_to_color(trim(v.substr(bar2 + 1)));
            }
            e.slots.push_back(std::move(slot));
        }
    }
    if (entries.empty()) return fail(error, "Freestyler: ningún canal");

    std::vector<int> consumed;
    for (const auto& [n, e] : entries) {
        if (e.fine > 0) consumed.push_back(e.fine);
    }
    std::vector<RawChannel> raw;
    for (const auto& [n, e] : entries) {
        if (std::find(consumed.begin(), consumed.end(), n) != consumed.end()) continue;
        bool name_fine = false;
        const AttributeType attr = [&] {
            if (!e.function.empty()) {
                if (const auto known = core::attribute_from_name(to_lower(e.function)); known) return *known;
            }
            return attr_from_text(e.function.empty() ? e.name : e.function, &name_fine);
        }();
        [[maybe_unused]] const AttributeType from_name = attr_from_text(e.name, &name_fine);
        RawChannel r{.offset = n - 1, .attr = attr, .fine = name_fine, .name = e.name, .default_value = e.def, .highlight = e.hl, .slots = e.slots};
        raw.push_back(r);
        if (e.fine > 0) raw.push_back({.offset = e.fine - 1, .attr = attr, .fine = true, .name = e.name + " Fine", .slots = {}});
    }
    ModelMode mode;
    mode.name = fixture->get("mode").empty() ? "Default" : fixture->get("mode");
    build_mode(mode, std::move(raw), model.manufacturer, model.name);
    model.modes.push_back(std::move(mode));
    out = std::move(model);
    return true;
}

} // namespace

bool parse_freestyler(std::string_view text, Model& out, std::string* error) { return parse_fxt(text, out, error); }

bool serialize_freestyler(const Model& model, std::vector<OutputFile>& out) {
    const bool multi = model.modes.size() > 1;
    for (const ModelMode& mode : model.modes) {
        const FixtureProfile p = normalized_for_export(mode.profile);
        std::ostringstream o;
        o << "; CueDMX - exportado a Freestyler (.fxt)\n[Fixture]\nManufacturer=" << model.manufacturer << "\nName=" << model.name
          << "\nMode=" << mode.name << "\nChannels=" << p.footprint << "\n";
        for (const ChannelDefinition& c : p.channels) {
            o << "\n[Channel" << c.offset + 1 << "]\nName=" << export_channel_name(c) << "\nFunction=" << core::attribute_name(c.attribute) << "\n";
            if (c.resolution == Resolution::Bit16) o << "Fine=" << c.fine_offset + 1 << "\n";
            o << "Default=" << to_dmx8(c.default_value) << "\nHighlight=" << to_dmx8(c.highlight_value) << "\n";
            int i = 1;
            for (const auto& s : c.slots) {
                o << "Slot" << i++ << "=" << to_dmx8(s.from) << "-" << to_dmx8(s.to) << "|" << s.name;
                if (s.color) o << "|" << color_to_hex(s.color);
                o << "\n";
            }
            if (c.resolution == Resolution::Bit16) o << "\n[Channel" << c.fine_offset + 1 << "]\nName=" << export_channel_name(c) << " Fine\nFunction=" << core::attribute_name(c.attribute) << "\n";
        }
        const std::string base = sanitize_filename(model.manufacturer + "_" + model.name + (multi ? "_" + mode.name : std::string{}));
        out.push_back({base + ".fxt", o.str()});
    }
    return !out.empty();
}

// ------------------------------------------------------------------ API

bool parse_library(std::string_view data, Format format, Model& out, std::string* error) {
    switch (format) {
    case Format::CueDMX: return parse_cdjf(data, out, error);
    case Format::Gdtf: {
        const std::span<const uint8_t> bytes(reinterpret_cast<const uint8_t*>(data.data()), data.size());
        core::gdtf::Import imp;
        if (!core::gdtf::import_archive(bytes, imp, error)) return false;
        out = std::move(imp);
        return true;
    }
    case Format::Ma2: return parse_ma2(data, out, error);
    case Format::Qlc: return parse_qlc(data, out, error);
    case Format::Freestyler: return parse_freestyler(data, out, error);
    }
    return fail(error, "formato desconocido");
}

bool read_library(const std::string& path, Model& out, std::string* error, std::optional<Format> format) {
    const auto fmt = format ? format : detect_format(path);
    if (!fmt) return fail(error, "formato no reconocido: '" + path + "'");
    std::ifstream in(path, std::ios::binary);
    if (!in) return fail(error, "no se pudo abrir '" + path + "'");
    const std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return parse_library(data, *fmt, out, error);
}

bool serialize_library(const Model& model, Format format, std::vector<OutputFile>& out, std::string* error) {
    if (model.modes.empty()) return fail(error, "el aparato no tiene modos DMX");
    Model m = model;
    if (m.name.empty()) m.name = m.modes.front().profile.model.empty() ? "Fixture" : m.modes.front().profile.model;
    if (m.manufacturer.empty()) m.manufacturer = m.modes.front().profile.manufacturer;
    bool ok = false;
    switch (format) {
    case Format::CueDMX: ok = serialize_cdjf(m, out); break;
    case Format::Gdtf: ok = serialize_gdtf(m, out); break;
    case Format::Ma2: ok = serialize_ma2(m, out); break;
    case Format::Qlc: ok = serialize_qlc(m, out); break;
    case Format::Freestyler: ok = serialize_freestyler(m, out); break;
    }
    return ok || fail(error, "no se pudo serializar");
}

bool write_library(const Model& model, Format format, const std::string& dest_dir, std::vector<std::string>* written, std::string* error) {
    std::vector<OutputFile> files;
    if (!serialize_library(model, format, files, error)) return false;
    std::error_code ec;
    std::filesystem::create_directories(dest_dir.empty() ? "." : dest_dir, ec);
    for (const OutputFile& f : files) {
        const auto path = std::filesystem::path(dest_dir.empty() ? "." : dest_dir) / f.name;
        std::ofstream o(path, std::ios::binary | std::ios::trunc);
        if (!o || !o.write(f.content.data(), static_cast<std::streamsize>(f.content.size()))) {
            return fail(error, "no se pudo escribir '" + path.string() + "'");
        }
        if (written) written->push_back(path.string());
    }
    return true;
}

BatchResult convert_path(const std::string& input, Format output, const std::string& dest_dir) {
    namespace fs = std::filesystem;
    BatchResult result;
    std::vector<fs::path> files;
    std::error_code ec;
    if (fs::is_directory(input, ec)) {
        for (const auto& e : fs::recursive_directory_iterator(input, fs::directory_options::skip_permission_denied, ec)) {
            if (e.is_regular_file(ec)) files.push_back(e.path());
        }
        std::sort(files.begin(), files.end());
    } else {
        files.emplace_back(input);
    }
    for (const fs::path& f : files) {
        if (!detect_format(f.string())) {
            ++result.skipped;
            continue;
        }
        Model model;
        std::string error;
        if (!read_library(f.string(), model, &error)) {
            ++result.failed;
            result.messages.push_back(f.string() + ": " + error);
            continue;
        }
        std::vector<std::string> written;
        if (!write_library(model, output, dest_dir, &written, &error)) {
            ++result.failed;
            result.messages.push_back(f.string() + ": " + error);
            continue;
        }
        ++result.converted;
        for (auto& w : written) result.written.push_back(std::move(w));
        for (const ModelMode& m : model.modes) {
            for (const auto& w : m.warnings) result.messages.push_back(f.filename().string() + " [" + m.name + "]: " + w);
        }
    }
    return result;
}

} // namespace cuedmx::converter
