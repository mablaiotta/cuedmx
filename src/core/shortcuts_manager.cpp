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

#include "cuedmx/core/shortcuts_manager.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <string>

#include "cuedmx/core/json.hpp"
#include "cuedmx/core/showfile.hpp"

namespace cuedmx::core {

namespace {

struct ActionInfo {
    const char* id;
    const char* label;
    std::vector<std::string> defaults;
};

const std::array<ActionInfo, kShortcutActionCount>& actions() {
    static const std::array<ActionInfo, kShortcutActionCount> table{{
        {"store", "Store / Record", {"S"}},
        {"update", "Update Cue", {"U"}},
        {"blind", "Blind (alternar)", {"B"}},
        {"highlight", "Highlight", {"H"}},
        {"go", "Master GO", {"Space"}},
        {"pause", "Pausar cuelist", {"P", "Pause"}},
        {"clear", "CLEAR (toque corto / 2 s = Clear All)", {"Delete"}},
        {"intensity_prefix", "Prefijo de intensidad (A+A = Full, A+n = At n)", {"A"}},
        {"zero_cut", "Corte a cero (At Zero)", {"Period", "KeypadDecimal"}},
        {"color_prefix", "Paleta de color (C+n)", {"C"}},
    }};
    return table;
}

constexpr std::size_t kMaxKeysPerAction = 3;
constexpr std::size_t kMaxCustomShortcuts = 64;

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

} // namespace

const char* shortcut_action_id(ShortcutAction action) noexcept { return actions()[static_cast<std::size_t>(action)].id; }
const char* shortcut_action_label(ShortcutAction action) noexcept { return actions()[static_cast<std::size_t>(action)].label; }

std::optional<ShortcutAction> shortcut_action_from_id(std::string_view id) noexcept {
    for (std::size_t i = 0; i < kShortcutActionCount; ++i) {
        if (id == actions()[i].id) return static_cast<ShortcutAction>(i);
    }
    return std::nullopt;
}

std::string normalize_shortcut_key(std::string_view key) {
    const auto trim = [](std::string_view v) {
        while (!v.empty() && std::isspace(static_cast<unsigned char>(v.front()))) v.remove_prefix(1);
        while (!v.empty() && std::isspace(static_cast<unsigned char>(v.back()))) v.remove_suffix(1);
        return v;
    };
    std::string_view rest = trim(key);
    std::string prefix;
    for (const char* mod : {"ctrl+", "alt+", "shift+"}) {
        const std::size_t n = std::char_traits<char>::length(mod);
        if (rest.size() > n && lower(rest.substr(0, n)) == mod) {
            prefix += std::string(1, static_cast<char>(std::toupper(static_cast<unsigned char>(mod[0])))) + std::string(mod + 1);
            rest.remove_prefix(n);
        }
    }
    rest = trim(rest);
    if (rest.empty() || rest.size() > 24) return {};
    for (const char c : rest) {
        if (static_cast<unsigned char>(c) < 0x20 || c == '"' || c == '\\') return {};
    }
    std::string name(rest);
    // Primera letra en mayúscula ("s" -> "S", "space" -> "Space"); el resto conserva el nombre de la tecla ("F5", "Keypad 0").
    name[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
    return prefix + name;
}

const char* shortcut_category_label(ShortcutCategory category) noexcept {
    switch (category) {
    case ShortcutCategory::Intensity: return "Intensidad";
    case ShortcutCategory::Transport: return "Transporte";
    case ShortcutCategory::Views: return "Vistas";
    case ShortcutCategory::Macros: return "Macros";
    case ShortcutCategory::Syntax: return "Sintaxis";
    }
    return "";
}

ShortcutCategory shortcut_action_category(ShortcutAction action) noexcept {
    switch (action) {
    case ShortcutAction::IntensityPrefix:
    case ShortcutAction::ZeroCut: return ShortcutCategory::Intensity;
    case ShortcutAction::MasterGo:
    case ShortcutAction::PauseCuelist: return ShortcutCategory::Transport;
    default: return ShortcutCategory::Syntax;
    }
}

const std::vector<NativeShortcutFunction>& native_shortcut_functions() {
    using C = ShortcutCategory;
    static const std::vector<NativeShortcutFunction> table = {
        {"at_full", "Intensidad Full (At Full)", "At Full", C::Intensity},
        {"at_zero", "Intensidad Cero (At Zero)", "At Zero", C::Intensity},
        {"gm_full", "Grand Master 100 %", "GrandMaster At Full", C::Intensity},
        {"gm_zero", "Grand Master 0 %", "GrandMaster At Zero", C::Intensity},
        {"blackout_on", "Blackout activar", "Blackout On", C::Intensity},
        {"blackout_off", "Blackout desactivar", "Blackout Off", C::Intensity},
        {"go", "GO (cuelist principal)", "Go", C::Transport},
        {"pause", "Pausa (cuelist principal)", "Pause", C::Transport},
        {"back", "Atrás (cuelist principal)", "Back", C::Transport},
        {"view_1", "Vista V1", "", C::Views},
        {"view_2", "Vista V2", "", C::Views},
        {"view_3", "Vista V3", "", C::Views},
        {"view_4", "Vista V4", "", C::Views},
        {"view_5", "Vista V5", "", C::Views},
        {"clear_all", "Clear All", "Clear All", C::Syntax},
    };
    return table;
}

const NativeShortcutFunction* find_native_shortcut(std::string_view id) {
    for (const auto& f : native_shortcut_functions()) {
        if (id == f.id) return &f;
    }
    return nullptr;
}

std::string CustomShortcut::command() const {
    switch (kind) {
    case Kind::Macro: return "Macro " + value;
    case Kind::Native: {
        const auto* f = find_native_shortcut(value);
        return f ? f->command : std::string{};
    }
    case Kind::Command: return value;
    }
    return {};
}

ShortcutCategory CustomShortcut::category() const {
    if (kind == Kind::Macro) return ShortcutCategory::Macros;
    if (kind == Kind::Native) {
        if (const auto* f = find_native_shortcut(value)) return f->category;
    }
    return ShortcutCategory::Syntax;
}

std::optional<std::string> QuickEntry::press_intensity_prefix(double now) {
    if (mode_ == Mode::Intensity && digits_ == 0 && now - last_ <= kDoublePressSeconds) {
        mode_ = Mode::Idle;
        return std::string("At Full");
    }
    mode_ = Mode::Intensity;
    value_ = digits_ = 0;
    last_ = now;
    return std::nullopt;
}

std::optional<std::string> QuickEntry::press_color_prefix(double now) {
    mode_ = Mode::Color;
    value_ = digits_ = 0;
    last_ = now;
    return std::nullopt;
}

std::optional<std::string> QuickEntry::press_zero() {
    mode_ = Mode::Idle;
    return std::string("At Zero");
}

bool QuickEntry::active(double now) const noexcept { return mode_ != Mode::Idle && now - last_ <= kEntryWindowSeconds; }

std::optional<std::string> QuickEntry::press_digit(int digit, double now) {
    if (digit < 0 || digit > 9 || !active(now)) {
        mode_ = Mode::Idle;
        return std::nullopt;
    }
    last_ = now;
    value_ = value_ * 10 + digit;
    ++digits_;
    if (mode_ == Mode::Color) {
        if (digits_ >= 3) mode_ = Mode::Idle;
        return "C" + std::to_string(value_);
    }
    if (value_ >= 100 || digits_ >= 3) {
        const bool full = value_ >= 100;
        mode_ = Mode::Idle;
        return full ? std::string("At Full") : "At " + std::to_string(value_);
    }
    return "At " + std::to_string(value_);
}

void ShortcutManager::reset_defaults() {
    for (std::size_t i = 0; i < kShortcutActionCount; ++i) keys_[i] = actions()[i].defaults;
    customs_.clear();
}

std::optional<std::size_t> ShortcutManager::custom_index_of(std::string_view key) const {
    const std::string wanted = lower(normalize_shortcut_key(key));
    if (wanted.empty()) return std::nullopt;
    for (std::size_t i = 0; i < customs_.size(); ++i) {
        if (lower(customs_[i].key) == wanted) return i;
    }
    return std::nullopt;
}

ShortcutManager::AssignResult ShortcutManager::add_custom(std::string_view key, CustomShortcut::Kind kind, std::string_view value,
                                                          std::string_view label) {
    const std::string name = normalize_shortcut_key(key);
    std::string val(value);
    while (!val.empty() && std::isspace(static_cast<unsigned char>(val.back()))) val.pop_back();
    while (!val.empty() && std::isspace(static_cast<unsigned char>(val.front()))) val.erase(val.begin());
    if (name.empty() || val.empty() || val.size() > 200 || customs_.size() >= kMaxCustomShortcuts) return AssignResult::Invalid;
    if (kind == CustomShortcut::Kind::Native && !find_native_shortcut(val)) return AssignResult::Invalid;
    if (kind == CustomShortcut::Kind::Macro && !std::all_of(val.begin(), val.end(), [](unsigned char c) { return std::isdigit(c); })) {
        return AssignResult::Invalid;
    }
    if (owner_of(name) || custom_index_of(name)) return AssignResult::Conflict;
    customs_.push_back({name, kind, std::move(val), std::string(label)});
    return AssignResult::Ok;
}

bool ShortcutManager::remove_custom(std::size_t index) {
    if (index >= customs_.size()) return false;
    customs_.erase(customs_.begin() + static_cast<std::ptrdiff_t>(index));
    return true;
}

std::optional<ShortcutAction> ShortcutManager::owner_of(std::string_view key) const {
    const std::string wanted = lower(normalize_shortcut_key(key));
    if (wanted.empty()) return std::nullopt;
    for (std::size_t i = 0; i < kShortcutActionCount; ++i) {
        for (const std::string& k : keys_[i]) {
            if (lower(k) == wanted) return static_cast<ShortcutAction>(i);
        }
    }
    return std::nullopt;
}

ShortcutManager::AssignResult ShortcutManager::assign(ShortcutAction action, std::string_view key, ShortcutAction* conflict) {
    const std::string name = normalize_shortcut_key(key);
    if (name.empty()) return AssignResult::Invalid;
    if (const auto owner = owner_of(name); owner && *owner != action) {
        if (conflict) *conflict = *owner;
        return AssignResult::Conflict;
    }
    if (custom_index_of(name)) return AssignResult::Conflict; // la usa un atajo de usuario
    keys_[static_cast<std::size_t>(action)] = {name};
    return AssignResult::Ok;
}

ShortcutManager::AssignResult ShortcutManager::add_key(ShortcutAction action, std::string_view key, ShortcutAction* conflict) {
    const std::string name = normalize_shortcut_key(key);
    if (name.empty()) return AssignResult::Invalid;
    if (const auto owner = owner_of(name)) {
        if (*owner != action) {
            if (conflict) *conflict = *owner;
            return AssignResult::Conflict;
        }
        return AssignResult::Ok; // ya la tenía
    }
    if (custom_index_of(name)) return AssignResult::Conflict;
    auto& list = keys_[static_cast<std::size_t>(action)];
    if (list.size() >= kMaxKeysPerAction) return AssignResult::Invalid;
    list.push_back(name);
    return AssignResult::Ok;
}

bool ShortcutManager::remove_key(ShortcutAction action, std::string_view key) {
    auto& list = keys_[static_cast<std::size_t>(action)];
    if (list.size() <= 1) return false;
    const std::string wanted = lower(key);
    return std::erase_if(list, [&](const std::string& k) { return lower(k) == wanted; }) != 0;
}

bool ShortcutManager::is_default() const {
    for (std::size_t i = 0; i < kShortcutActionCount; ++i) {
        if (keys_[i] != actions()[i].defaults) return false;
    }
    return customs_.empty();
}

std::string ShortcutManager::to_json_text() const {
    json::Value shortcuts = json::Value::object();
    for (std::size_t i = 0; i < kShortcutActionCount; ++i) {
        json::Value list = json::Value::array();
        for (const std::string& k : keys_[i]) list.push_back(k);
        shortcuts.set(actions()[i].id, std::move(list));
    }
    json::Value root = json::Value::object();
    root.set("format", "candileja-shortcuts");
    root.set("version", 1);
    root.set("shortcuts", std::move(shortcuts));
    json::Value custom = json::Value::array();
    for (const CustomShortcut& c : customs_) {
        json::Value entry = json::Value::object();
        entry.set("key", c.key);
        entry.set("kind", c.kind == CustomShortcut::Kind::Macro ? "macro" : c.kind == CustomShortcut::Kind::Native ? "native" : "command");
        entry.set("value", c.value);
        entry.set("label", c.label);
        custom.push_back(std::move(entry));
    }
    root.set("custom", std::move(custom));
    return root.dump(2);
}

bool ShortcutManager::from_json_text(std::string_view text, std::string* error) {
    std::string parse_error;
    const auto root = json::parse(text, &parse_error);
    const json::Value* shortcuts = root && root->is_object() ? root->find("shortcuts") : nullptr;
    if (!shortcuts || !shortcuts->is_object()) {
        if (error) *error = root ? "falta la sección \"shortcuts\"" : parse_error;
        return false;
    }
    ShortcutManager loaded; // valores de fábrica; solo se sustituye lo válido y sin colisiones
    for (std::size_t i = 0; i < kShortcutActionCount; ++i) {
        const json::Value* list = shortcuts->find(actions()[i].id);
        if (!list || !list->is_array()) continue;
        std::vector<std::string> keys;
        for (const json::Value& v : list->as_array()) {
            const std::string name = v.is_string() ? normalize_shortcut_key(v.as_string()) : std::string{};
            if (!name.empty() && keys.size() < kMaxKeysPerAction &&
                std::none_of(keys.begin(), keys.end(), [&](const std::string& k) { return lower(k) == lower(name); })) {
                keys.push_back(name);
            }
        }
        if (!keys.empty()) loaded.keys_[i] = std::move(keys);
    }
    // Una tecla repetida entre acciones (archivo editado a mano) se quita de la segunda; si se queda sin teclas, vuelve a la de fábrica.
    for (std::size_t i = 0; i < kShortcutActionCount; ++i) {
        for (std::size_t j = 0; j < i; ++j) {
            for (const std::string& k : loaded.keys_[j]) {
                std::erase_if(loaded.keys_[i], [&](const std::string& other) { return lower(other) == lower(k); });
            }
        }
        if (loaded.keys_[i].empty()) loaded.keys_[i] = actions()[i].defaults;
    }
    // Atajos de usuario: se descartan los inválidos o con la tecla repetida (acciones u otros atajos).
    if (const json::Value* custom = root->find("custom"); custom && custom->is_array()) {
        for (const json::Value& v : custom->as_array()) {
            if (!v.is_object()) continue;
            const auto str = [&](const char* k) {
                const json::Value* f = v.find(k);
                return f && f->is_string() ? f->as_string() : std::string{};
            };
            const std::string kind = str("kind");
            const auto k = kind == "macro" ? CustomShortcut::Kind::Macro : kind == "native" ? CustomShortcut::Kind::Native : CustomShortcut::Kind::Command;
            if (kind != "macro" && kind != "native" && kind != "command") continue;
            loaded.add_custom(str("key"), k, str("value"), str("label"));
        }
    }
    *this = std::move(loaded);
    return true;
}

bool ShortcutManager::save(const std::string& path, std::string* error) const {
    std::error_code ec;
    if (const auto parent = std::filesystem::path(path).parent_path(); !parent.empty()) std::filesystem::create_directories(parent, ec);
    auto root = json::parse(to_json_text());
    return root && write_json_file(path, *root, error);
}

bool ShortcutManager::load_or_create(const std::string& path, std::string* error) {
    std::error_code ec;
    if (path.empty()) {
        reset_defaults();
        return false;
    }
    if (!std::filesystem::exists(path, ec)) {
        reset_defaults();
        return save(path, error);
    }
    const auto root = read_json_file(path, error);
    if (!root || !from_json_text(root->dump(), error)) {
        reset_defaults(); // no se sobrescribe el archivo del usuario
        return false;
    }
    return true;
}

namespace {
// Directorio de configuración local: cuedmx (nuevo) o candileja (instalaciones anteriores, solo lectura).
#ifdef _WIN32
// _dupenv_s: getenv es obsoleta en MSVC (C4996) y su puntero puede invalidarse con otro setenv.
std::string env_value(const char* name) {
    char* raw = nullptr;
    std::size_t len = 0;
    std::string value;
    if (_dupenv_s(&raw, &len, name) == 0 && raw) {
        value = raw;
        std::free(raw);
    }
    return value;
}
#endif

std::filesystem::path config_root() {
#ifdef _WIN32
    // %APPDATA% -> %USERPROFILE%\AppData\Roaming -> carpeta temporal (entornos virtuales de CI sin perfil de usuario).
    if (const std::string appdata = env_value("APPDATA"); !appdata.empty()) return std::filesystem::path(appdata);
    if (const std::string profile = env_value("USERPROFILE"); !profile.empty())
        return std::filesystem::path(profile) / "AppData" / "Roaming";
    std::error_code ec;
    return std::filesystem::temp_directory_path(ec);
#else
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg && *xdg) return xdg;
    const char* home = std::getenv("HOME");
    return home && *home ? std::filesystem::path(home) / ".config" : std::filesystem::path();
#endif
}
} // namespace

std::string default_shortcuts_path() {
    const auto root = config_root();
    if (root.empty()) return {};
#ifdef _WIN32
    const auto current = root / "CueDMX" / "shortcuts.json";
    const auto legacy = root / "CandilejaDMX" / "shortcuts.json";
#else
    const auto current = root / "cuedmx" / "shortcuts.json";
    const auto legacy = root / "candileja" / "shortcuts.json";
#endif
    // Migración transparente: si solo existe el archivo anterior se copia una vez al directorio nuevo.
    std::error_code ec;
    if (!std::filesystem::exists(current, ec) && std::filesystem::exists(legacy, ec)) {
        std::filesystem::create_directories(current.parent_path(), ec);
        std::filesystem::copy_file(legacy, current, ec);
        if (ec) return legacy.string();
    }
    return current.string();
}

HoldTracker::Event HoldTracker::update(bool down, float dt_seconds) noexcept {
    if (down) {
        if (!down_) {
            down_ = true;
            held_ = 0.0f;
            fired_ = false;
            cancelled_ = false;
        }
        held_ += dt_seconds;
        if (!fired_ && !cancelled_ && held_ >= threshold_) {
            fired_ = true;
            return Event::LongPress;
        }
        return Event::None;
    }
    if (!down_) return Event::None;
    down_ = false;
    const bool tap = !fired_ && !cancelled_;
    held_ = 0.0f;
    return tap ? Event::Tap : Event::None;
}

float HoldTracker::progress() const noexcept {
    if (!down_ || cancelled_ || threshold_ <= 0.0f) return 0.0f;
    return std::min(held_ / threshold_, 1.0f);
}

} // namespace cuedmx::core
