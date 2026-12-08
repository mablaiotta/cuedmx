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

#include "cuedmx/core/number_parse.hpp"
#include "cuedmx/core/gdtf.hpp"

#include "cuedmx/core/sub_fixture.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <utility>

namespace cuedmx::core::gdtf {

namespace {

bool fail(std::string* error, std::string msg) {
    if (error) *error = std::move(msg);
    return false;
}

// ------------------------------------------------------------------ DEFLATE (RFC 1951)

class BitReader {
public:
    explicit BitReader(std::span<const uint8_t> data) noexcept : data_(data) {}

    // Lee `n` bits (LSB primero). false si se acaban los datos.
    bool bits(int n, uint32_t& out) noexcept {
        while (count_ < n) {
            if (pos_ >= data_.size()) return false;
            buffer_ |= static_cast<uint32_t>(data_[pos_++]) << count_;
            count_ += 8;
        }
        out = buffer_ & ((1u << n) - 1u);
        buffer_ >>= n;
        count_ -= n;
        return true;
    }

    void align() noexcept {
        buffer_ = 0;
        count_ = 0;
    }

    bool bytes(std::size_t n, std::span<const uint8_t>& out) noexcept {
        if (data_.size() - pos_ < n) return false;
        out = data_.subspan(pos_, n);
        pos_ += n;
        return true;
    }

private:
    std::span<const uint8_t> data_;
    std::size_t pos_ = 0;
    uint32_t buffer_ = 0;
    int count_ = 0;
};

// Huffman canónico (como puff.c de zlib): cuenta de códigos por longitud y símbolos ordenados.
struct Huffman {
    std::array<uint16_t, 16> count{};
    std::array<uint16_t, 320> symbol{};

    // false si el código está sobresuscrito (incompleto se admite, como zlib, para un único código de distancia).
    bool build(const uint8_t* lengths, int n) noexcept {
        count.fill(0);
        for (int i = 0; i < n; ++i) ++count[lengths[i]];
        if (count[0] == n) return true;
        int left = 1;
        for (int len = 1; len < 16; ++len) {
            left <<= 1;
            left -= count[static_cast<std::size_t>(len)];
            if (left < 0) return false;
        }
        std::array<uint16_t, 16> offs{};
        for (int len = 1; len < 15; ++len) {
            offs[static_cast<std::size_t>(len + 1)] = static_cast<uint16_t>(offs[static_cast<std::size_t>(len)] + count[static_cast<std::size_t>(len)]);
        }
        for (int sym = 0; sym < n; ++sym) {
            if (lengths[sym]) symbol[offs[lengths[sym]]++] = static_cast<uint16_t>(sym);
        }
        return true;
    }

    // Símbolo siguiente o -1 si los datos son inválidos.
    int decode(BitReader& in) const noexcept {
        int code = 0, first = 0, index = 0;
        for (int len = 1; len < 16; ++len) {
            uint32_t bit = 0;
            if (!in.bits(1, bit)) return -1;
            code |= static_cast<int>(bit);
            const int n = count[static_cast<std::size_t>(len)];
            if (code - n < first) return symbol[static_cast<std::size_t>(index + (code - first))];
            index += n;
            first += n;
            first <<= 1;
            code <<= 1;
        }
        return -1;
    }
};

constexpr std::array<uint16_t, 29> kLengthBase{3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                               31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
constexpr std::array<uint8_t, 29> kLengthExtra{0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                               2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
constexpr std::array<uint16_t, 30> kDistBase{1,   2,   3,   4,   5,   7,    9,    13,   17,   25,   33,   49,   65,    97,    129,
                                             193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
constexpr std::array<uint8_t, 30> kDistExtra{0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6,
                                             6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

bool inflate_codes(BitReader& in, const Huffman& lit, const Huffman& dist, std::vector<uint8_t>& out, std::size_t max_out,
                   std::string* error) {
    for (;;) {
        const int sym = lit.decode(in);
        if (sym < 0) return fail(error, "DEFLATE: código inválido");
        if (sym < 256) {
            if (out.size() >= max_out) return fail(error, "DEFLATE: el contenido supera el tamaño máximo");
            out.push_back(static_cast<uint8_t>(sym));
            continue;
        }
        if (sym == 256) return true;
        const int li = sym - 257;
        if (li >= 29) return fail(error, "DEFLATE: longitud inválida");
        uint32_t extra = 0;
        if (!in.bits(kLengthExtra[static_cast<std::size_t>(li)], extra)) return fail(error, "DEFLATE: datos truncados");
        const std::size_t length = kLengthBase[static_cast<std::size_t>(li)] + extra;
        const int di = dist.decode(in);
        if (di < 0 || di >= 30) return fail(error, "DEFLATE: distancia inválida");
        if (!in.bits(kDistExtra[static_cast<std::size_t>(di)], extra)) return fail(error, "DEFLATE: datos truncados");
        const std::size_t distance = kDistBase[static_cast<std::size_t>(di)] + extra;
        if (distance > out.size()) return fail(error, "DEFLATE: distancia fuera de la ventana");
        if (out.size() + length > max_out) return fail(error, "DEFLATE: el contenido supera el tamaño máximo");
        const std::size_t from = out.size() - distance;
        for (std::size_t i = 0; i < length; ++i) out.push_back(out[from + i]); // puede solapar: byte a byte
    }
}

bool inflate_dynamic(BitReader& in, std::vector<uint8_t>& out, std::size_t max_out, std::string* error) {
    uint32_t hlit = 0, hdist = 0, hclen = 0;
    if (!in.bits(5, hlit) || !in.bits(5, hdist) || !in.bits(4, hclen)) return fail(error, "DEFLATE: datos truncados");
    const int nlen = static_cast<int>(hlit) + 257, ndist = static_cast<int>(hdist) + 1, ncode = static_cast<int>(hclen) + 4;
    if (nlen > 286 || ndist > 30) return fail(error, "DEFLATE: cabecera dinámica inválida");
    static constexpr std::array<uint8_t, 19> kOrder{16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    std::array<uint8_t, 320> lengths{};
    for (int i = 0; i < ncode; ++i) {
        uint32_t v = 0;
        if (!in.bits(3, v)) return fail(error, "DEFLATE: datos truncados");
        lengths[kOrder[static_cast<std::size_t>(i)]] = static_cast<uint8_t>(v);
    }
    Huffman code_lengths;
    if (!code_lengths.build(lengths.data(), 19)) return fail(error, "DEFLATE: tabla de longitudes inválida");
    lengths.fill(0);
    for (int index = 0; index < nlen + ndist;) {
        const int sym = code_lengths.decode(in);
        if (sym < 0) return fail(error, "DEFLATE: código de longitud inválido");
        if (sym < 16) {
            lengths[static_cast<std::size_t>(index++)] = static_cast<uint8_t>(sym);
            continue;
        }
        uint8_t value = 0;
        uint32_t repeat = 0;
        if (sym == 16) {
            if (index == 0) return fail(error, "DEFLATE: repetición sin longitud previa");
            value = lengths[static_cast<std::size_t>(index - 1)];
            if (!in.bits(2, repeat)) return fail(error, "DEFLATE: datos truncados");
            repeat += 3;
        } else if (sym == 17) {
            if (!in.bits(3, repeat)) return fail(error, "DEFLATE: datos truncados");
            repeat += 3;
        } else {
            if (!in.bits(7, repeat)) return fail(error, "DEFLATE: datos truncados");
            repeat += 11;
        }
        if (index + static_cast<int>(repeat) > nlen + ndist) return fail(error, "DEFLATE: demasiadas longitudes");
        while (repeat--) lengths[static_cast<std::size_t>(index++)] = value;
    }
    if (lengths[256] == 0) return fail(error, "DEFLATE: falta el código de fin de bloque");
    Huffman lit, dist;
    if (!lit.build(lengths.data(), nlen) || !dist.build(lengths.data() + nlen, ndist)) {
        return fail(error, "DEFLATE: tablas Huffman inválidas");
    }
    return inflate_codes(in, lit, dist, out, max_out, error);
}

const std::pair<Huffman, Huffman>& fixed_tables() {
    static const auto tables = [] {
        std::array<uint8_t, 320> lengths{};
        int i = 0;
        for (; i < 144; ++i) lengths[static_cast<std::size_t>(i)] = 8;
        for (; i < 256; ++i) lengths[static_cast<std::size_t>(i)] = 9;
        for (; i < 280; ++i) lengths[static_cast<std::size_t>(i)] = 7;
        for (; i < 288; ++i) lengths[static_cast<std::size_t>(i)] = 8;
        std::pair<Huffman, Huffman> t;
        t.first.build(lengths.data(), 288);
        std::array<uint8_t, 30> dist{};
        dist.fill(5);
        t.second.build(dist.data(), 30);
        return t;
    }();
    return tables;
}

// ------------------------------------------------------------------ ZIP

uint16_t le16(std::span<const uint8_t> d, std::size_t at) noexcept {
    return static_cast<uint16_t>(d[at] | (d[at + 1] << 8));
}
uint32_t le32(std::span<const uint8_t> d, std::size_t at) noexcept {
    return static_cast<uint32_t>(d[at]) | (static_cast<uint32_t>(d[at + 1]) << 8) | (static_cast<uint32_t>(d[at + 2]) << 16) |
           (static_cast<uint32_t>(d[at + 3]) << 24);
}

// ------------------------------------------------------------------ XML mínimo

struct XmlNode {
    std::string name;
    std::vector<std::pair<std::string, std::string>> attributes;
    std::vector<XmlNode> children;

    [[nodiscard]] const std::string* attr(std::string_view key) const noexcept {
        for (const auto& [k, v] : attributes) {
            if (k == key) return &v;
        }
        return nullptr;
    }
    [[nodiscard]] std::string attr_or(std::string_view key, std::string fallback = {}) const {
        const std::string* v = attr(key);
        return v ? *v : std::move(fallback);
    }
    [[nodiscard]] const XmlNode* child(std::string_view tag) const noexcept {
        for (const auto& c : children) {
            if (c.name == tag) return &c;
        }
        return nullptr;
    }
};

std::string decode_entities(std::string_view raw) {
    std::string out;
    out.reserve(raw.size());
    for (std::size_t i = 0; i < raw.size(); ++i) {
        if (raw[i] != '&') {
            out.push_back(raw[i]);
            continue;
        }
        const auto end = raw.find(';', i);
        if (end == std::string_view::npos) {
            out.push_back('&');
            continue;
        }
        const std::string_view entity = raw.substr(i + 1, end - i - 1);
        if (entity == "amp") out.push_back('&');
        else if (entity == "lt") out.push_back('<');
        else if (entity == "gt") out.push_back('>');
        else if (entity == "quot") out.push_back('"');
        else if (entity == "apos") out.push_back('\'');
        else if (!entity.empty() && entity.front() == '#') {
            unsigned long cp = 0;
            const bool hex = entity.size() > 1 && (entity[1] == 'x' || entity[1] == 'X');
            const std::string_view digits = entity.substr(hex ? 2 : 1);
            std::from_chars(digits.data(), digits.data() + digits.size(), cp, hex ? 16 : 10);
            // UTF-8.
            if (cp < 0x80) {
                out.push_back(static_cast<char>(cp));
            } else if (cp < 0x800) {
                out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
                out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            } else if (cp < 0x10000) {
                out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
                out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            } else if (cp < 0x110000) {
                out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
                out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            }
        } else {
            out.append(raw.substr(i, end - i + 1)); // entidad desconocida: se deja tal cual
        }
        i = end;
    }
    return out;
}

// Parser de elementos y atributos (sin DTD ni espacios de nombres). El texto de los nodos se descarta.
bool parse_xml(std::string_view text, XmlNode& root, std::string* error) {
    constexpr std::size_t kMaxDepth = 256;
    if (text.starts_with("\xEF\xBB\xBF")) text.remove_prefix(3);
    root = XmlNode{};
    std::vector<XmlNode*> stack{&root};
    std::size_t i = 0;
    const auto is_name = [](char c) {
        return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' || c == '.' || c == ':' ||
               static_cast<unsigned char>(c) >= 0x80;
    };
    const auto skip_space = [&] {
        while (i < text.size() && std::isspace(static_cast<unsigned char>(text[i]))) ++i;
    };
    const auto skip_past = [&](std::string_view token) {
        const auto at = text.find(token, i);
        if (at == std::string_view::npos) return false;
        i = at + token.size();
        return true;
    };
    while (i < text.size()) {
        const auto lt = text.find('<', i);
        if (lt == std::string_view::npos) break;
        i = lt;
        if (text.substr(i, 4) == "<!--") {
            if (!skip_past("-->")) return fail(error, "XML: comentario sin cerrar");
            continue;
        }
        if (text.substr(i, 9) == "<![CDATA[") {
            if (!skip_past("]]>")) return fail(error, "XML: CDATA sin cerrar");
            continue;
        }
        if (text.substr(i, 2) == "<?" ) {
            if (!skip_past("?>")) return fail(error, "XML: instrucción sin cerrar");
            continue;
        }
        if (text.substr(i, 2) == "<!") {
            if (!skip_past(">")) return fail(error, "XML: declaración sin cerrar");
            continue;
        }
        if (text.substr(i, 2) == "</") {
            i += 2;
            const std::size_t start = i;
            while (i < text.size() && is_name(text[i])) ++i;
            const std::string_view name = text.substr(start, i - start);
            if (stack.size() < 2 || stack.back()->name != name) return fail(error, "XML: cierre inesperado </" + std::string(name) + ">");
            stack.pop_back();
            if (!skip_past(">")) return fail(error, "XML: etiqueta sin cerrar");
            continue;
        }
        ++i;
        const std::size_t start = i;
        while (i < text.size() && is_name(text[i])) ++i;
        if (i == start) return fail(error, "XML: nombre de elemento inválido");
        if (stack.size() > kMaxDepth) return fail(error, "XML: anidamiento excesivo");
        XmlNode& node = stack.back()->children.emplace_back();
        node.name = std::string(text.substr(start, i - start));
        bool closed = false;
        for (;;) {
            skip_space();
            if (i >= text.size()) return fail(error, "XML: elemento <" + node.name + "> sin cerrar");
            if (text[i] == '/') {
                if (text.substr(i, 2) != "/>") return fail(error, "XML: '/' inesperado en <" + node.name + ">");
                i += 2;
                closed = true;
                break;
            }
            if (text[i] == '>') {
                ++i;
                break;
            }
            const std::size_t an = i;
            while (i < text.size() && is_name(text[i])) ++i;
            if (i == an) return fail(error, "XML: atributo inválido en <" + node.name + ">");
            std::string key(text.substr(an, i - an));
            skip_space();
            if (i >= text.size() || text[i] != '=') return fail(error, "XML: falta '=' en el atributo " + key);
            ++i;
            skip_space();
            if (i >= text.size() || (text[i] != '"' && text[i] != '\'')) return fail(error, "XML: valor sin comillas en " + key);
            const char quote = text[i++];
            const auto end = text.find(quote, i);
            if (end == std::string_view::npos) return fail(error, "XML: valor sin cerrar en " + key);
            node.attributes.emplace_back(std::move(key), decode_entities(text.substr(i, end - i)));
            i = end + 1;
        }
        if (!closed) stack.push_back(&node);
    }
    if (stack.size() != 1) return fail(error, "XML: elemento <" + stack.back()->name + "> sin cerrar");
    return true;
}

// ------------------------------------------------------------------ GDTF

// "32768/2" -> 32768 / 65535; "128" (sin bytes) se interpreta con la resolución del canal.
std::optional<float> dmx_value(std::string_view text, int channel_bytes) {
    if (text.empty() || text == "None") return std::nullopt;
    const auto slash = text.find('/');
    uint64_t value = 0;
    int bytes = channel_bytes;
    const std::string_view number = text.substr(0, slash);
    if (std::from_chars(number.data(), number.data() + number.size(), value).ec != std::errc{}) return std::nullopt;
    if (slash != std::string_view::npos) {
        const std::string_view b = text.substr(slash + 1);
        if (std::from_chars(b.data(), b.data() + b.size(), bytes).ec != std::errc{} || bytes < 1 || bytes > 4) return std::nullopt;
    }
    const double max = std::pow(256.0, bytes) - 1.0;
    return static_cast<float>(std::clamp(static_cast<double>(value) / max, 0.0, 1.0));
}

std::vector<int> parse_offsets(std::string_view text) {
    std::vector<int> out;
    while (!text.empty()) {
        const auto comma = text.find(',');
        const std::string_view part = text.substr(0, comma);
        int v = 0;
        if (std::from_chars(part.data(), part.data() + part.size(), v).ec != std::errc{}) return {};
        out.push_back(v);
        if (comma == std::string_view::npos) break;
        text.remove_prefix(comma + 1);
    }
    return out;
}

// Geometría -> geometría de primer nivel que la contiene (las GeometryReference apuntan a esas).
void index_geometries(const XmlNode& node, const std::string& top, std::map<std::string, std::string>& owner,
                      std::map<std::string, std::vector<int>>& references) {
    for (const auto& g : node.children) {
        const std::string name = g.attr_or("Name");
        const std::string& root = top.empty() ? name : top;
        if (g.name == "GeometryReference") {
            // Instancia de una geometría de primer nivel con su desplazamiento DMX (Break 1).
            int offset = 1;
            for (const auto& b : g.children) {
                if (b.name != "Break" || b.attr_or("DMXBreak", "1") != "1") continue;
                const auto offsets = parse_offsets(b.attr_or("DMXOffset", "1"));
                if (!offsets.empty()) offset = offsets.front();
            }
            references[g.attr_or("Geometry")].push_back(offset);
            continue;
        }
        if (!name.empty()) owner.emplace(name, root);
        index_geometries(g, root, owner, references);
    }
}

// Ruedas (<Wheels>): nombre -> slots (nombre y color sRGB 0xRRGGBBAA; 0 si el slot no declara color).
using WheelMap = std::map<std::string, std::vector<std::pair<std::string, uint32_t>>>;

// Color CIE 1931 "x,y,Y" -> sRGB opaco a brillo pleno (se descarta Y: interesa el tono del filtro).
uint32_t cie_to_rgba(std::string_view text) {
    const auto comma = text.find(',');
    if (comma == std::string_view::npos) return 0;
    float x = 0.0f, y = 0.0f;
    const std::string_view xs = text.substr(0, comma), ys = text.substr(comma + 1, text.find(',', comma + 1) - comma - 1);
    if (parse_floating_prefix(xs, x) == 0 || parse_floating_prefix(ys, y) == 0 || y <= 0.0f) {
        return 0;
    }
    const float X = x / y, Z = (1.0f - x - y) / y; // Y = 1
    float rgb[3] = {3.2406f * X - 1.5372f - 0.4986f * Z, -0.9689f * X + 1.8758f + 0.0415f * Z, 0.0557f * X - 0.2040f + 1.0570f * Z};
    const float peak = std::max({rgb[0], rgb[1], rgb[2]});
    if (peak <= 0.0f) return 0;
    uint32_t out = 0xFFu;
    for (int i = 0; i < 3; ++i) {
        const float c = std::max(rgb[i], 0.0f) / peak;
        const float srgb = c <= 0.0031308f ? 12.92f * c : 1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f;
        out |= static_cast<uint32_t>(std::lround(std::clamp(srgb, 0.0f, 1.0f) * 255.0f)) << (24 - 8 * i);
    }
    return out;
}

WheelMap read_wheels(const XmlNode& fixture) {
    WheelMap wheels;
    const XmlNode* list = fixture.child("Wheels");
    if (!list) return wheels;
    for (const auto& wheel : list->children) {
        if (wheel.name != "Wheel") continue;
        auto& slots = wheels[wheel.attr_or("Name")];
        for (const auto& slot : wheel.children) {
            if (slot.name == "Slot") slots.emplace_back(slot.attr_or("Name"), cie_to_rgba(slot.attr_or("Color")));
        }
    }
    return wheels;
}

// Tramos indexados de una rueda: los ChannelSet con WheelSlotIndex (un slot de la rueda), cada uno hasta el siguiente
// ChannelSet o ChannelFunction del canal. Los tramos de giro (sin WheelSlotIndex) no se listan.
std::vector<ChannelSlot> read_slots(const XmlNode& logical, const WheelMap& wheels, int bytes) {
    std::vector<float> bounds;
    std::vector<ChannelSlot> slots;
    for (const auto& fn : logical.children) {
        if (fn.name != "ChannelFunction") continue;
        bounds.push_back(dmx_value(fn.attr_or("DMXFrom", "0/1"), bytes).value_or(0.0f));
        const auto wheel = wheels.find(fn.attr_or("Wheel"));
        for (const auto& set : fn.children) {
            if (set.name != "ChannelSet") continue;
            const auto from = dmx_value(set.attr_or("DMXFrom"), bytes);
            if (!from) continue;
            bounds.push_back(*from);
            const std::string index_text = set.attr_or("WheelSlotIndex");
            int index = 0;
            if (std::from_chars(index_text.data(), index_text.data() + index_text.size(), index).ec != std::errc{} || index <= 0) continue;
            ChannelSlot slot{.name = set.attr_or("Name"), .from = *from};
            if (wheel != wheels.end() && static_cast<std::size_t>(index) <= wheel->second.size()) {
                const auto& [name, color] = wheel->second[static_cast<std::size_t>(index - 1)];
                if (slot.name.empty()) slot.name = name;
                slot.color = color;
            }
            if (slot.name.empty()) slot.name = std::to_string(index);
            slots.push_back(std::move(slot));
        }
    }
    std::sort(bounds.begin(), bounds.end());
    const float step = static_cast<float>(1.0 / (std::pow(256.0, bytes) - 1.0));
    for (auto& slot : slots) {
        const auto next = std::upper_bound(bounds.begin(), bounds.end(), slot.from);
        slot.to = next == bounds.end() ? 1.0f : std::max(slot.from, *next - step);
    }
    std::sort(slots.begin(), slots.end(), [](const ChannelSlot& a, const ChannelSlot& b) { return a.from < b.from; });
    return slots;
}

void read_mode(const XmlNode& mode_node, const std::map<std::string, std::string>& owner,
               const std::map<std::string, std::vector<int>>& references, const WheelMap& wheels, Mode& mode) {
    const XmlNode* channels = mode_node.child("DMXChannels");
    if (!channels) return;

    // Celdas / píxeles: cada GeometryReference distinta del modo es una sub-instancia (1..N), numerada por su posición
    // DMX. Con una sola referencia no hay celdas que direccionar por separado y todo queda en el Master.
    const auto references_of = [&](const XmlNode& ch) -> const std::vector<int>* {
        const auto o = owner.find(ch.attr_or("Geometry"));
        if (o == owner.end()) return nullptr;
        const auto r = references.find(o->second);
        return r != references.end() && !r->second.empty() ? &r->second : nullptr;
    };
    std::vector<int> cell_bases;
    for (const auto& ch : channels->children) {
        if (ch.name != "DMXChannel") continue;
        if (const auto* refs = references_of(ch)) cell_bases.insert(cell_bases.end(), refs->begin(), refs->end());
    }
    std::sort(cell_bases.begin(), cell_bases.end());
    cell_bases.erase(std::unique(cell_bases.begin(), cell_bases.end()), cell_bases.end());
    const bool has_cells = cell_bases.size() >= 2 && cell_bases.size() <= static_cast<std::size_t>(kMaxInstances);

    for (const auto& ch : channels->children) {
        if (ch.name != "DMXChannel") continue;
        const XmlNode* logical = ch.child("LogicalChannel");
        const std::string attribute = logical ? logical->attr_or("Attribute") : std::string();
        const std::string geometry = ch.attr_or("Geometry");
        const std::string label = geometry + "_" + attribute;
        if (ch.attr_or("DMXBreak", "1") != "1") {
            mode.warnings.push_back(label + ": DMXBreak distinto de 1 (omitido)");
            continue;
        }
        const std::vector<int> offsets = parse_offsets(ch.attr_or("Offset", "None"));
        if (offsets.empty()) continue; // canal virtual (Offset="None")
        bool known = true;
        const AttributeType type = map_attribute(attribute, &known);
        if (!known) mode.warnings.push_back(label + ": atributo '" + attribute + "' sin equivalente (importado como Dummy)");

        // Default: DMXChannel@Default (GDTF 1.0) o el de la función inicial (1.1+). Highlight: DMXChannel@Highlight.
        const int bytes = static_cast<int>(std::min<std::size_t>(offsets.size(), 4));
        std::optional<float> def = dmx_value(ch.attr_or("Default"), bytes);
        if (!def && logical) {
            const std::string initial = ch.attr_or("InitialFunction");
            const std::string initial_name = initial.substr(initial.rfind('.') == std::string::npos ? 0 : initial.rfind('.') + 1);
            const XmlNode* chosen = nullptr;
            for (const auto& fn : logical->children) {
                if (fn.name != "ChannelFunction") continue;
                if (!chosen || fn.attr_or("Name") == initial_name) chosen = &fn;
                if (fn.attr_or("Name") == initial_name) break;
            }
            if (chosen) def = dmx_value(chosen->attr_or("Default"), bytes);
        }
        const float default_value = def.value_or(0.0f);
        const std::optional<float> highlight = dmx_value(ch.attr_or("Highlight"), bytes);
        const bool indexed = type == AttributeType::ColorWheel || type == AttributeType::Gobo || type == AttributeType::Gobo2;
        const std::vector<ChannelSlot> slots = indexed && logical ? read_slots(*logical, wheels, bytes) : std::vector<ChannelSlot>{};
        // Canales de control/relleno: la función GDTF ("Reset", "Macro FX"...) o, sin ella, el atributo da la etiqueta.
        std::string channel_name;
        if (type == AttributeType::Control || type == AttributeType::Dummy) {
            if (logical) {
                if (const XmlNode* fn = logical->child("ChannelFunction")) channel_name = fn->attr_or("Name");
            }
            if (channel_name.empty() || channel_name == "NoFeature") channel_name = attribute;
        }

        // Canal de una geometría referenciada (multi-celda): una copia por cada GeometryReference.
        std::vector<int> bases{1};
        if (const auto o = owner.find(geometry); o != owner.end()) {
            if (const auto r = references.find(o->second); r != references.end() && !r->second.empty()) bases = r->second;
        }
        for (const int base : bases) {
            ChannelDefinition def_ch{.attribute = type};
            def_ch.offset = static_cast<uint16_t>(std::clamp(offsets[0] + base - 2, 0, 511));
            def_ch.default_value = default_value;
            def_ch.highlight_value = highlight.value_or(type == AttributeType::Dimmer ? 1.0f : default_value);
            def_ch.slots = slots;
            def_ch.name = channel_name;
            if (has_cells && references_of(ch)) {
                const auto rank = std::lower_bound(cell_bases.begin(), cell_bases.end(), base) - cell_bases.begin();
                def_ch.instance = static_cast<uint16_t>(rank + 1);
            }
            if (offsets.size() >= 2) {
                def_ch.resolution = Resolution::Bit16;
                def_ch.fine_offset = static_cast<uint16_t>(std::clamp(offsets[1] + base - 2, 0, 511));
            }
            mode.profile.channels.push_back(def_ch);
            // 24/32 bits: los bytes extra se reservan como Dummy (CueDMX emite hasta 16 bits).
            for (std::size_t extra = 2; extra < offsets.size(); ++extra) {
                ChannelDefinition pad{.attribute = AttributeType::Dummy};
                pad.offset = static_cast<uint16_t>(std::clamp(offsets[extra] + base - 2, 0, 511));
                pad.highlight_value = 0.0f;
                pad.instance = def_ch.instance;
                mode.profile.channels.push_back(pad);
            }
        }
    }
    mode.profile.footprint = required_footprint(mode.profile);
}

} // namespace

bool inflate(std::span<const uint8_t> in, std::vector<uint8_t>& out, std::size_t max_out, std::string* error) {
    out.clear();
    BitReader reader(in);
    for (;;) {
        uint32_t last = 0, type = 0;
        if (!reader.bits(1, last) || !reader.bits(2, type)) return fail(error, "DEFLATE: datos truncados");
        if (type == 0) {
            reader.align();
            std::span<const uint8_t> header;
            if (!reader.bytes(4, header)) return fail(error, "DEFLATE: datos truncados");
            const uint16_t len = le16(header, 0), nlen = le16(header, 2);
            if (static_cast<uint16_t>(~nlen) != len) return fail(error, "DEFLATE: bloque almacenado corrupto");
            std::span<const uint8_t> data;
            if (!reader.bytes(len, data)) return fail(error, "DEFLATE: datos truncados");
            if (out.size() + len > max_out) return fail(error, "DEFLATE: el contenido supera el tamaño máximo");
            out.insert(out.end(), data.begin(), data.end());
        } else if (type == 1) {
            const auto& [lit, dist] = fixed_tables();
            if (!inflate_codes(reader, lit, dist, out, max_out, error)) return false;
        } else if (type == 2) {
            if (!inflate_dynamic(reader, out, max_out, error)) return false;
        } else {
            return fail(error, "DEFLATE: tipo de bloque inválido");
        }
        if (last) return true;
    }
}

bool zip_extract(std::span<const uint8_t> archive, std::string_view name, std::vector<uint8_t>& out, std::string* error) {
    constexpr uint32_t kEndSignature = 0x06054b50, kCentralSignature = 0x02014b50, kLocalSignature = 0x04034b50;
    if (archive.size() < 22) return fail(error, "ZIP: archivo demasiado corto");
    // Fin del directorio central: últimos 22 bytes + comentario de hasta 64 KiB.
    std::size_t end = archive.size() - 22;
    const std::size_t lowest = archive.size() > 22 + 65535 ? archive.size() - 22 - 65535 : 0;
    while (le32(archive, end) != kEndSignature) {
        if (end == lowest) return fail(error, "ZIP: no se encontró el directorio central");
        --end;
    }
    const uint16_t entries = le16(archive, end + 10);
    std::size_t at = le32(archive, end + 16);
    for (uint16_t e = 0; e < entries; ++e) {
        if (at + 46 > archive.size() || le32(archive, at) != kCentralSignature) return fail(error, "ZIP: directorio central corrupto");
        const uint16_t flags = le16(archive, at + 8);
        const uint16_t method = le16(archive, at + 10);
        const uint32_t compressed = le32(archive, at + 20);
        const uint32_t size = le32(archive, at + 24);
        const uint16_t name_len = le16(archive, at + 28);
        const std::size_t next = at + 46 + name_len + le16(archive, at + 30) + le16(archive, at + 32);
        const uint32_t local = le32(archive, at + 42);
        if (at + 46 + name_len > archive.size()) return fail(error, "ZIP: directorio central corrupto");
        const std::string_view entry(reinterpret_cast<const char*>(archive.data() + at + 46), name_len);
        // Comparación sin distinguir mayúsculas: algunos exportadores escriben "Description.xml".
        const bool match = entry.size() == name.size() && std::equal(entry.begin(), entry.end(), name.begin(), [](char a, char b) {
                               return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
                           });
        if (!match) {
            at = next;
            continue;
        }
        if (flags & 1u) return fail(error, "ZIP: archivo cifrado no soportado");
        if (compressed == 0xFFFFFFFFu || size == 0xFFFFFFFFu) return fail(error, "ZIP64 no soportado");
        if (size > kMaxDescriptionSize) return fail(error, "ZIP: '" + std::string(name) + "' es demasiado grande");
        if (std::size_t{local} + 30 > archive.size() || le32(archive, local) != kLocalSignature) return fail(error, "ZIP: cabecera local corrupta");
        const std::size_t data = std::size_t{local} + 30 + le16(archive, local + 26) + le16(archive, local + 28);
        if (data + compressed > archive.size()) return fail(error, "ZIP: datos truncados");
        const auto payload = archive.subspan(data, compressed);
        if (method == 0) {
            out.assign(payload.begin(), payload.end());
            return true;
        }
        if (method != 8) return fail(error, "ZIP: método de compresión " + std::to_string(method) + " no soportado");
        if (!inflate(payload, out, std::max<std::size_t>(size, 1), error)) return false;
        if (out.size() != size) return fail(error, "ZIP: tamaño descomprimido incorrecto");
        return true;
    }
    return fail(error, "ZIP: no contiene '" + std::string(name) + "'");
}

AttributeType map_attribute(std::string_view a, bool* known) noexcept {
    if (known) *known = true;
    struct Rule {
        std::string_view name;
        AttributeType type;
    };
    static constexpr Rule kExact[] = {
        {"Dimmer", AttributeType::Dimmer},           {"Pan", AttributeType::Pan},
        {"Tilt", AttributeType::Tilt},               {"ColorAdd_R", AttributeType::Red},
        {"ColorAdd_G", AttributeType::Green},        {"ColorAdd_B", AttributeType::Blue},
        {"ColorAdd_W", AttributeType::White},        {"ColorAdd_WW", AttributeType::WarmWhite},
        {"ColorAdd_CW", AttributeType::ColdWhite},   {"ColorAdd_A", AttributeType::Amber},
        {"ColorAdd_RY", AttributeType::Amber},       {"ColorAdd_UV", AttributeType::UV},
        {"ColorAdd_C", AttributeType::Cyan},         {"ColorAdd_M", AttributeType::Magenta},
        {"ColorAdd_Y", AttributeType::Yellow},       {"ColorRGB_Red", AttributeType::Red},
        {"ColorRGB_Green", AttributeType::Green},    {"ColorRGB_Blue", AttributeType::Blue},
        {"ColorSub_C", AttributeType::Cyan},         {"ColorSub_M", AttributeType::Magenta},
        {"ColorSub_Y", AttributeType::Yellow},       {"Zoom", AttributeType::Zoom},
        {"Iris", AttributeType::Iris},               {"PanTiltSpeed", AttributeType::Speed},
        {"PositionMSpeed", AttributeType::Speed},    {"Gobo1", AttributeType::Gobo},
        {"Gobo2", AttributeType::Gobo2},
    };
    for (const auto& r : kExact) {
        if (a == r.name) return r.type;
    }
    // Prefijos (GDTF numera las ruedas y módulos: Gobo1Pos, Prism1PosRotate, Shutter1Strobe...).
    static constexpr Rule kPrefix[] = {
        {"Gobo1Pos", AttributeType::GoboRotation},  {"Gobo1WheelSpin", AttributeType::GoboRotation},
        {"Gobo2Pos", AttributeType::Gobo2Rotation}, {"Gobo2WheelSpin", AttributeType::Gobo2Rotation},
        {"Gobo1", AttributeType::Gobo},             {"Gobo2", AttributeType::Gobo2},
        {"Prism1Pos", AttributeType::PrismRotation}, {"Prism2Pos", AttributeType::PrismRotation},
        {"PrismPos", AttributeType::PrismRotation},
        {"Prism", AttributeType::Prism},            {"Color1", AttributeType::ColorWheel},
        {"Color2", AttributeType::ColorWheel},      {"ColorMacro", AttributeType::ColorWheel},
        {"Shutter", AttributeType::Shutter},        {"Strobe", AttributeType::Shutter},
        {"Focus", AttributeType::Focus},            {"Frost", AttributeType::Frost},
        {"Iris", AttributeType::Iris},              {"Zoom", AttributeType::Zoom},
        {"Effects", AttributeType::Control},        {"Animation", AttributeType::Control},
        {"Control", AttributeType::Control},        {"FixtureGlobalReset", AttributeType::Control},
        {"LampControl", AttributeType::Control},    {"DimmerMode", AttributeType::Control},
        {"FixtureMode", AttributeType::Control},    {"Function", AttributeType::Control},
        {"Dimmer", AttributeType::Dimmer},          {"Pan", AttributeType::Pan},
        {"Tilt", AttributeType::Tilt},
    };
    for (const auto& r : kPrefix) {
        if (a.starts_with(r.name)) return r.type;
    }
    if (a.find("Speed") != std::string_view::npos || a.find("Rate") != std::string_view::npos) return AttributeType::Speed;
    if (known) *known = false;
    return AttributeType::Dummy;
}

bool parse_description(std::string_view xml, Import& out, std::string* error) {
    XmlNode root;
    if (!parse_xml(xml, root, error)) return false;
    const XmlNode* gdtf = root.child("GDTF");
    const XmlNode* fixture = gdtf ? gdtf->child("FixtureType") : nullptr;
    if (!fixture) return fail(error, "GDTF: falta <GDTF><FixtureType>");
    Import result;
    result.manufacturer = fixture->attr_or("Manufacturer", "GDTF");
    result.name = fixture->attr_or("LongName");
    if (result.name.empty()) result.name = fixture->attr_or("Name", "Fixture GDTF");

    std::map<std::string, std::string> owner;
    std::map<std::string, std::vector<int>> references;
    if (const XmlNode* geometries = fixture->child("Geometries")) index_geometries(*geometries, {}, owner, references);
    const WheelMap wheels = read_wheels(*fixture);

    const XmlNode* modes = fixture->child("DMXModes");
    if (!modes) return fail(error, "GDTF: el fixture no tiene modos DMX");
    for (const auto& m : modes->children) {
        if (m.name != "DMXMode") continue;
        Mode mode;
        mode.name = m.attr_or("Name", "Modo " + std::to_string(result.modes.size() + 1));
        mode.profile.manufacturer = result.manufacturer;
        read_mode(m, owner, references, wheels, mode);
        if (mode.profile.channels.empty()) continue;
        if (const auto errors = validate_profile(mode.profile); !errors.empty()) {
            mode.warnings.insert(mode.warnings.begin(), "Perfil incoherente: " + errors.front());
        }
        result.modes.push_back(std::move(mode));
    }
    if (result.modes.empty()) return fail(error, "GDTF: ningún modo DMX tiene canales");
    for (auto& mode : result.modes) {
        mode.profile.model = result.modes.size() > 1 ? result.name + " (" + mode.name + ")" : result.name;
    }
    out = std::move(result);
    return true;
}

bool import_archive(std::span<const uint8_t> archive, Import& out, std::string* error) {
    std::vector<uint8_t> xml;
    if (!zip_extract(archive, "description.xml", xml, error)) return false;
    return parse_description(std::string_view(reinterpret_cast<const char*>(xml.data()), xml.size()), out, error);
}

bool import_file(const std::string& path, Import& out, std::string* error) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return fail(error, "no se pudo abrir '" + path + "'");
    const std::vector<uint8_t> data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return import_archive(data, out, error);
}

} // namespace cuedmx::core::gdtf
