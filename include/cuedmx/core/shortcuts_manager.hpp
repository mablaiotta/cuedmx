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

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cuedmx::core {

// Acciones de teclado globales de la consola. Las teclas se guardan por nombre (los de Dear ImGui: "S", "Space", "Delete",
// "Pause", "F5"...), con prefijo opcional "Ctrl+", "Alt+" y "Shift+" en ese orden; el core no depende de la GUI.
// IntensityPrefix = "A" (A+A = At Full, A+<n> = At n), ZeroCut = "." (At Zero), ColorPrefix = "C" (C+<n> = paleta de color n).
enum class ShortcutAction : uint8_t { Store, Update, BlindToggle, Highlight, MasterGo, PauseCuelist, Clear, IntensityPrefix, ZeroCut, ColorPrefix };
inline constexpr std::size_t kShortcutActionCount = 10;

// Categorías del catálogo de la ventana de Atajos.
enum class ShortcutCategory : uint8_t { Intensity, Transport, Views, Macros, Syntax };
inline constexpr std::size_t kShortcutCategoryCount = 5;
[[nodiscard]] const char* shortcut_category_label(ShortcutCategory category) noexcept; // "Intensidad", "Transporte"...
[[nodiscard]] ShortcutCategory shortcut_action_category(ShortcutAction action) noexcept;

[[nodiscard]] const char* shortcut_action_id(ShortcutAction action) noexcept;    // "store", "update"... (clave del JSON)
[[nodiscard]] const char* shortcut_action_label(ShortcutAction action) noexcept; // "Store / Record"...
[[nodiscard]] std::optional<ShortcutAction> shortcut_action_from_id(std::string_view id) noexcept;

inline constexpr float kClearLongPressSeconds = 2.0f;

// Forma canónica de una tecla ("s" -> "S", "ctrl+s" -> "Ctrl+S", " space" -> "Space"); vacío si no es válida.
[[nodiscard]] std::string normalize_shortcut_key(std::string_view key);

// Atajo definido por el usuario: una tecla ligada a una Macro, una función nativa o una línea de comandos libre.
struct CustomShortcut {
    enum class Kind : uint8_t { Macro, Native, Command };
    std::string key;   // forma canónica (normalize_shortcut_key)
    Kind kind = Kind::Command;
    std::string value; // Macro: id numérico · Native: id de native_shortcut_functions() · Command: línea de comandos
    std::string label; // nombre opcional para la lista

    // Línea de comandos a ejecutar; vacía si es una función nativa que resuelve la GUI (p. ej. "view_2").
    [[nodiscard]] std::string command() const;
    [[nodiscard]] ShortcutCategory category() const;
};

// Funciones nativas enlazables. `command` vacío = la GUI la resuelve (vistas V1..V5).
struct NativeShortcutFunction {
    const char* id;
    const char* label;
    const char* command;
    ShortcutCategory category;
};
[[nodiscard]] const std::vector<NativeShortcutFunction>& native_shortcut_functions();
[[nodiscard]] const NativeShortcutFunction* find_native_shortcut(std::string_view id);

// Entrada rápida de teclado para la selección actual (máquina de estados sin GUI, probada en tests):
//   A, A (< 300 ms)  -> "At Full"          A, <dígitos>  -> "At <n>" (se aplica con cada dígito; 100 o 3 dígitos cierran)
//   .                -> "At Zero"          C, <dígitos>  -> "C<n>" (paleta de color n)
// Una entrada sin teclas durante 1 s caduca. Cada llamada devuelve la línea de comandos a ejecutar, si la hay.
class QuickEntry {
public:
    static constexpr double kDoublePressSeconds = 0.3;
    static constexpr double kEntryWindowSeconds = 1.0;

    std::optional<std::string> press_intensity_prefix(double now);
    std::optional<std::string> press_color_prefix(double now);
    std::optional<std::string> press_zero();
    std::optional<std::string> press_digit(int digit, double now); // 0..9; nullopt si no hay entrada abierta
    [[nodiscard]] bool active(double now) const noexcept;          // ¿espera dígitos?
    void cancel() noexcept { mode_ = Mode::Idle; }

private:
    enum class Mode : uint8_t { Idle, Intensity, Color };
    Mode mode_ = Mode::Idle;
    double last_ = 0.0;
    int value_ = 0;
    int digits_ = 0;
};

class ShortcutManager {
public:
    enum class AssignResult : uint8_t { Ok, Conflict, Invalid };

    ShortcutManager() { reset_defaults(); }

    // Valores de fábrica: S Store · U Update · B Blind · H Highlight · Space GO · P / Pause Pausa · Delete Clear.
    void reset_defaults();

    [[nodiscard]] const std::vector<std::string>& keys(ShortcutAction action) const noexcept { return keys_[static_cast<std::size_t>(action)]; }
    // Acción que usa la tecla (comparación sin distinguir mayúsculas).
    [[nodiscard]] std::optional<ShortcutAction> owner_of(std::string_view key) const;

    // Sustituye todas las teclas de la acción por `key`. Conflict: otra acción ya la usa (en `conflict`); nada cambia.
    AssignResult assign(ShortcutAction action, std::string_view key, ShortcutAction* conflict = nullptr);
    // Añade una tecla secundaria (máximo 3 por acción). Mismos resultados que assign.
    AssignResult add_key(ShortcutAction action, std::string_view key, ShortcutAction* conflict = nullptr);
    bool remove_key(ShortcutAction action, std::string_view key); // nunca deja la acción sin teclas

    [[nodiscard]] bool is_default() const;

    // Atajos de usuario (guardados en la sección "custom" del JSON). Conflict: la tecla ya es de una acción o de otro atajo.
    [[nodiscard]] const std::vector<CustomShortcut>& customs() const noexcept { return customs_; }
    [[nodiscard]] std::optional<std::size_t> custom_index_of(std::string_view key) const;
    AssignResult add_custom(std::string_view key, CustomShortcut::Kind kind, std::string_view value, std::string_view label = {});
    bool remove_custom(std::size_t index);

    // JSON: {"version": 1, "shortcuts": {"store": ["S"], ...}, "custom": [{"key","kind","value","label"}]}. Lo inválido o repetido se descarta y la acción conserva su valor
    // de fábrica; false si el texto no es un JSON de atajos.
    [[nodiscard]] std::string to_json_text() const;
    bool from_json_text(std::string_view text, std::string* error = nullptr);
    bool save(const std::string& path, std::string* error = nullptr) const;
    // Lee `path`; si no existe lo crea con los valores de fábrica. Un archivo ilegible deja los valores de fábrica sin
    // sobrescribirlo (`error` lo explica) para no perder lo que el usuario tuviera.
    bool load_or_create(const std::string& path, std::string* error = nullptr);

private:
    std::array<std::vector<std::string>, kShortcutActionCount> keys_;
    std::vector<CustomShortcut> customs_;
};

// Linux/macOS: $XDG_CONFIG_HOME o ~/.config + /cuedmx/shortcuts.json · Windows: %APPDATA%/CueDMX/shortcuts.json (copia el archivo anterior de candileja/CandilejaDMX la primera vez).
// Vacío si no se puede determinar el directorio.
[[nodiscard]] std::string default_shortcuts_path();

// Supr / Delete dual sobre CLEAR: toque corto (< 2 s) = un paso de Clear (selección -> valores -> todo); mantenida 2 s =
// Clear All inmediato, sin esperar a soltar. Se alimenta una vez por fotograma.
class HoldTracker {
public:
    enum class Event : uint8_t { None, Tap, LongPress };

    explicit HoldTracker(float long_press_seconds = kClearLongPressSeconds) noexcept : threshold_(long_press_seconds) {}

    Event update(bool down, float dt_seconds) noexcept;
    // 0..1 mientras se mantiene pulsada (para pintar la barra del botón); 0 en reposo o tras cancelar.
    [[nodiscard]] float progress() const noexcept;
    [[nodiscard]] bool holding() const noexcept { return down_; }
    // Ignora la pulsación en curso (otro control la consumió): al soltar no hay Tap ni LongPress.
    void cancel() noexcept { cancelled_ = true; }

private:
    float threshold_;
    float held_ = 0.0f;
    bool down_ = false;
    bool fired_ = false;
    bool cancelled_ = false;
};

} // namespace cuedmx::core
