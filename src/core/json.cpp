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
#include "cuedmx/core/json.hpp"

#include <charconv>
#include <cmath>
#include <cstdio>

namespace cuedmx::core::json {

const Value* Value::find(std::string_view key) const noexcept {
    if (type_ != Type::Object) return nullptr;
    for (const auto& [k, v] : object_) {
        if (k == key) return &v;
    }
    return nullptr;
}

Value& Value::set(std::string key, Value value) {
    if (type_ == Type::Null) type_ = Type::Object;
    for (auto& [k, v] : object_) {
        if (k == key) return v = std::move(value);
    }
    object_.emplace_back(std::move(key), std::move(value));
    return object_.back().second;
}

Value& Value::push_back(Value value) {
    if (type_ == Type::Null) type_ = Type::Array;
    array_.push_back(std::move(value));
    return array_.back();
}

void escape_string(std::string_view s, std::string& out) {
    out.push_back('"');
    for (const char c : s) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        default:
            if (static_cast<unsigned char>(c) < 0x20) {
                char buf[8];
                std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(c));
                out += buf;
            } else {
                out.push_back(c);
            }
        }
    }
    out.push_back('"');
}

namespace {

void newline(std::string& out, int indent, int depth) {
    if (indent < 0) return;
    out.push_back('\n');
    out.append(static_cast<std::size_t>(indent * depth), ' ');
}

} // namespace

void Value::dump_to(std::string& out, int indent, int depth) const {
    switch (type_) {
    case Type::Null: out += "null"; break;
    case Type::Bool: out += bool_ ? "true" : "false"; break;
    case Type::Number: {
        if (!std::isfinite(number_)) {
            out += "null";
            break;
        }
        char buf[32];
        if (number_ == std::trunc(number_) && std::fabs(number_) < 1e15) {
            std::snprintf(buf, sizeof(buf), "%.0f", number_);
        } else {
            std::snprintf(buf, sizeof(buf), "%.9g", number_); // ida y vuelta exacta para float
        }
        out += buf;
        break;
    }
    case Type::String: escape_string(string_, out); break;
    case Type::Array:
        out.push_back('[');
        for (std::size_t i = 0; i < array_.size(); ++i) {
            if (i) out.push_back(',');
            newline(out, indent, depth + 1);
            array_[i].dump_to(out, indent, depth + 1);
        }
        if (!array_.empty()) newline(out, indent, depth);
        out.push_back(']');
        break;
    case Type::Object:
        out.push_back('{');
        for (std::size_t i = 0; i < object_.size(); ++i) {
            if (i) out.push_back(',');
            newline(out, indent, depth + 1);
            escape_string(object_[i].first, out);
            out += indent < 0 ? ":" : ": ";
            object_[i].second.dump_to(out, indent, depth + 1);
        }
        if (!object_.empty()) newline(out, indent, depth);
        out.push_back('}');
        break;
    }
}

std::string Value::dump(int indent) const {
    std::string out;
    dump_to(out, indent);
    return out;
}

namespace {

constexpr int kMaxDepth = 64;

class Parser {
public:
    explicit Parser(std::string_view text) : s_(text) {}

    std::optional<Value> run(std::string* error) {
        auto v = parse_value(0);
        if (v) {
            skip_ws();
            if (pos_ != s_.size()) v = fail("contenido sobrante");
        }
        if (!v && error) *error = error_ + " (posición " + std::to_string(pos_) + ")";
        return v;
    }

private:
    std::optional<Value> fail(const char* msg) {
        if (error_.empty()) error_ = msg;
        return std::nullopt;
    }

    void skip_ws() noexcept {
        while (pos_ < s_.size() && (s_[pos_] == ' ' || s_[pos_] == '\t' || s_[pos_] == '\n' || s_[pos_] == '\r')) ++pos_;
    }

    bool consume(std::string_view lit) noexcept {
        if (s_.substr(pos_, lit.size()) != lit) return false;
        pos_ += lit.size();
        return true;
    }

    std::optional<Value> parse_value(int depth) {
        if (depth > kMaxDepth) return fail("anidamiento excesivo");
        skip_ws();
        if (pos_ >= s_.size()) return fail("fin inesperado");
        const char c = s_[pos_];
        if (c == '{') return parse_object(depth);
        if (c == '[') return parse_array(depth);
        if (c == '"') {
            std::string str;
            if (!parse_string(str)) return fail("cadena inválida");
            return Value(std::move(str));
        }
        if (consume("true")) return Value(true);
        if (consume("false")) return Value(false);
        if (consume("null")) return Value();
        return parse_number();
    }

    std::optional<Value> parse_number() {
        const std::size_t start = pos_;
        if (pos_ < s_.size() && s_[pos_] == '-') ++pos_;
        while (pos_ < s_.size() && std::string_view("0123456789.eE+-").find(s_[pos_]) != std::string_view::npos) ++pos_;
        double v = 0.0;
        if (pos_ == start || !parse_floating(std::string_view(s_.data() + start, pos_ - start), v)) return fail("número inválido");
        return Value(v);
    }

    static void append_utf8(std::string& out, uint32_t cp) {
        if (cp < 0x80) {
            out.push_back(static_cast<char>(cp));
        } else if (cp < 0x800) {
            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp < 0x10000) {
            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }

    bool parse_hex4(uint32_t& out) noexcept {
        if (pos_ + 4 > s_.size()) return false;
        const auto [ptr, ec] = std::from_chars(s_.data() + pos_, s_.data() + pos_ + 4, out, 16);
        if (ec != std::errc{} || ptr != s_.data() + pos_ + 4) return false;
        pos_ += 4;
        return true;
    }

    bool parse_string(std::string& out) {
        ++pos_; // '"'
        while (pos_ < s_.size()) {
            const char c = s_[pos_++];
            if (c == '"') return true;
            if (static_cast<unsigned char>(c) < 0x20) return false;
            if (c != '\\') {
                out.push_back(c);
                continue;
            }
            if (pos_ >= s_.size()) return false;
            switch (s_[pos_++]) {
            case '"': out.push_back('"'); break;
            case '\\': out.push_back('\\'); break;
            case '/': out.push_back('/'); break;
            case 'b': out.push_back('\b'); break;
            case 'f': out.push_back('\f'); break;
            case 'n': out.push_back('\n'); break;
            case 'r': out.push_back('\r'); break;
            case 't': out.push_back('\t'); break;
            case 'u': {
                uint32_t cp = 0;
                if (!parse_hex4(cp)) return false;
                if (cp >= 0xD800 && cp <= 0xDBFF) { // par sustituto
                    uint32_t low = 0;
                    if (!consume("\\u") || !parse_hex4(low) || low < 0xDC00 || low > 0xDFFF) return false;
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                }
                append_utf8(out, cp);
                break;
            }
            default: return false;
            }
        }
        return false;
    }

    std::optional<Value> parse_array(int depth) {
        ++pos_; // '['
        Value arr = Value::array();
        skip_ws();
        if (consume("]")) return arr;
        while (true) {
            auto v = parse_value(depth + 1);
            if (!v) return std::nullopt;
            arr.push_back(std::move(*v));
            skip_ws();
            if (consume(",")) continue;
            if (consume("]")) return arr;
            return fail("se esperaba ',' o ']'");
        }
    }

    std::optional<Value> parse_object(int depth) {
        ++pos_; // '{'
        Value obj = Value::object();
        skip_ws();
        if (consume("}")) return obj;
        while (true) {
            skip_ws();
            std::string key;
            if (pos_ >= s_.size() || s_[pos_] != '"' || !parse_string(key)) return fail("clave inválida");
            skip_ws();
            if (!consume(":")) return fail("se esperaba ':'");
            auto v = parse_value(depth + 1);
            if (!v) return std::nullopt;
            obj.set(std::move(key), std::move(*v));
            skip_ws();
            if (consume(",")) continue;
            if (consume("}")) return obj;
            return fail("se esperaba ',' o '}'");
        }
    }

    std::string_view s_;
    std::size_t pos_ = 0;
    std::string error_;
};

} // namespace

std::optional<Value> parse(std::string_view text, std::string* error) { return Parser(text).run(error); }

} // namespace cuedmx::core::json
