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


#include "xml.hpp"

#include <cctype>
#include <charconv>

namespace cuedmx::converter::xml {

const std::string* Node::attr(std::string_view key) const noexcept {
    for (const auto& [k, v] : attributes) {
        if (k == key) return &v;
    }
    return nullptr;
}

std::string Node::attr_or(std::string_view key, std::string fallback) const {
    const std::string* v = attr(key);
    return v ? *v : std::move(fallback);
}

const Node* Node::child(std::string_view tag) const noexcept {
    for (const auto& c : children) {
        if (c.name == tag) return &c;
    }
    return nullptr;
}

std::string Node::child_text(std::string_view tag) const {
    const Node* c = child(tag);
    return c ? c->text : std::string{};
}

void Node::collect(std::string_view tag, std::vector<const Node*>& out) const {
    for (const auto& c : children) {
        if (c.name == tag) out.push_back(&c);
        c.collect(tag, out);
    }
}

namespace {

bool fail(std::string* error, std::string msg) {
    if (error) *error = std::move(msg);
    return false;
}

void append_utf8(std::string& out, unsigned long cp) {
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
}

std::string decode(std::string_view raw) {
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
        const std::string_view e = raw.substr(i + 1, end - i - 1);
        if (e == "amp") out.push_back('&');
        else if (e == "lt") out.push_back('<');
        else if (e == "gt") out.push_back('>');
        else if (e == "quot") out.push_back('"');
        else if (e == "apos") out.push_back('\'');
        else if (!e.empty() && e.front() == '#') {
            unsigned long cp = 0;
            const bool hex = e.size() > 1 && (e[1] == 'x' || e[1] == 'X');
            const std::string_view digits = e.substr(hex ? 2 : 1);
            std::from_chars(digits.data(), digits.data() + digits.size(), cp, hex ? 16 : 10);
            append_utf8(out, cp);
        } else {
            out.append(raw.substr(i, end - i + 1));
        }
        i = end;
    }
    return out;
}

std::string trimmed(std::string s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
    std::size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    return s.substr(a);
}

} // namespace

bool parse(std::string_view text, Node& root, std::string* error) {
    constexpr std::size_t kMaxDepth = 256;
    if (text.starts_with("\xEF\xBB\xBF")) text.remove_prefix(3);
    root = Node{};
    std::vector<Node*> stack{&root};
    std::size_t i = 0;
    const auto is_name = [](char c) {
        return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' || c == '.' || c == ':' || static_cast<unsigned char>(c) >= 0x80;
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
        const std::size_t text_end = lt == std::string_view::npos ? text.size() : lt;
        if (text_end > i && stack.size() > 1) stack.back()->text += decode(text.substr(i, text_end - i));
        if (lt == std::string_view::npos) break;
        i = lt;
        if (text.substr(i, 4) == "<!--") {
            if (!skip_past("-->")) return fail(error, "XML: comentario sin cerrar");
            continue;
        }
        if (text.substr(i, 9) == "<![CDATA[") {
            const auto end = text.find("]]>", i);
            if (end == std::string_view::npos) return fail(error, "XML: CDATA sin cerrar");
            if (stack.size() > 1) stack.back()->text.append(text.substr(i + 9, end - i - 9));
            i = end + 3;
            continue;
        }
        if (text.substr(i, 2) == "<?") {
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
            stack.back()->text = trimmed(std::move(stack.back()->text));
            stack.pop_back();
            if (!skip_past(">")) return fail(error, "XML: etiqueta sin cerrar");
            continue;
        }
        ++i;
        const std::size_t start = i;
        while (i < text.size() && is_name(text[i])) ++i;
        if (i == start) return fail(error, "XML: nombre de elemento inválido");
        if (stack.size() > kMaxDepth) return fail(error, "XML: anidamiento excesivo");
        Node& node = stack.back()->children.emplace_back();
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
            node.attributes.emplace_back(std::move(key), decode(text.substr(i, end - i)));
            i = end + 1;
        }
        if (!closed) stack.push_back(&node);
    }
    if (stack.size() != 1) return fail(error, "XML: elemento <" + stack.back()->name + "> sin cerrar");
    return true;
}

std::string escape(std::string_view raw) {
    std::string out;
    out.reserve(raw.size());
    for (const char c : raw) {
        switch (c) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        default:
            if (static_cast<unsigned char>(c) >= 0x20 || c == '\n' || c == '\t') out.push_back(c);
        }
    }
    return out;
}

Writer::Writer() : out_("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"no\" ?>\n") {}

void Writer::indent() { out_.append(stack_.size() * 2, ' '); }

namespace {
void write_attrs(std::string& out, const Writer::Attrs& attrs) {
    for (const auto& [k, v] : attrs) out += " " + k + "=\"" + escape(v) + "\"";
}
} // namespace

void Writer::open(std::string_view name, const Attrs& attrs) {
    indent();
    out_ += "<" + std::string(name);
    write_attrs(out_, attrs);
    out_ += ">\n";
    stack_.emplace_back(name);
}

void Writer::leaf(std::string_view name, const Attrs& attrs) {
    indent();
    out_ += "<" + std::string(name);
    write_attrs(out_, attrs);
    out_ += "/>\n";
}

void Writer::text(std::string_view name, const Attrs& attrs, std::string_view content) {
    indent();
    out_ += "<" + std::string(name);
    write_attrs(out_, attrs);
    out_ += ">" + escape(content) + "</" + std::string(name) + ">\n";
}

void Writer::close() {
    if (stack_.empty()) return;
    const std::string name = stack_.back();
    stack_.pop_back();
    indent();
    out_ += "</" + name + ">\n";
}

} // namespace cuedmx::converter::xml
