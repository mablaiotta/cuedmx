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


#pragma once

// XML mínimo del conversor (a diferencia del lector de GDTF conserva el texto de los nodos) y escritor con sangría.

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cuedmx::converter::xml {

struct Node {
    std::string name;
    std::vector<std::pair<std::string, std::string>> attributes;
    std::vector<Node> children;
    std::string text; // texto directo del nodo, sin espacios en los extremos

    [[nodiscard]] const std::string* attr(std::string_view key) const noexcept;
    [[nodiscard]] std::string attr_or(std::string_view key, std::string fallback = {}) const;
    [[nodiscard]] const Node* child(std::string_view tag) const noexcept;
    [[nodiscard]] std::string child_text(std::string_view tag) const; // texto del primer hijo `tag`
    // Descendientes (en profundidad, orden del documento) con ese nombre.
    void collect(std::string_view tag, std::vector<const Node*>& out) const;
};

// Elementos, atributos y texto (entidades y CDATA). Sin DTD ni espacios de nombres (los prefijos se conservan).
bool parse(std::string_view text, Node& root, std::string* error = nullptr);

[[nodiscard]] std::string escape(std::string_view raw);

class Writer {
public:
    using Attrs = std::vector<std::pair<std::string, std::string>>;
    Writer();
    void open(std::string_view name, const Attrs& attrs = {});
    void leaf(std::string_view name, const Attrs& attrs = {});
    void text(std::string_view name, const Attrs& attrs, std::string_view content);
    void close();
    [[nodiscard]] std::string str() const { return out_; }

private:
    void indent();
    std::string out_;
    std::vector<std::string> stack_;
};

} // namespace cuedmx::converter::xml
