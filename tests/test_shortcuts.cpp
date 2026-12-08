// CueDMX - Lighting Control System
// Copyright (C) 2026 Matías Alejandro Blaiotta <contacto@matiasblaiotta.ar>
// Licencia GNU AGPL v3.
//
// Gestor de atajos de teclado (persistencia, colisiones) y Supr/Delete dual de CLEAR.

#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <sstream>

#include "cuedmx/core/shortcuts_manager.hpp"

using namespace cuedmx::core;

namespace {

int g_failures = 0;

#define CHECK(expr)                                                                \
    do {                                                                           \
        if (!(expr)) {                                                             \
            std::fprintf(stderr, "%s:%d: FALLO: %s\n", __FILE__, __LINE__, #expr); \
            ++g_failures;                                                          \
        }                                                                          \
    } while (0)

void test_defaults_and_assign() {
    ShortcutManager m;
    CHECK(m.is_default());
    CHECK(m.keys(ShortcutAction::Store) == std::vector<std::string>{"S"});
    CHECK(m.keys(ShortcutAction::MasterGo) == std::vector<std::string>{"Space"});
    CHECK((m.keys(ShortcutAction::PauseCuelist) == std::vector<std::string>{"P", "Pause"}));
    CHECK(m.keys(ShortcutAction::Clear) == std::vector<std::string>{"Delete"});
    CHECK(m.owner_of("u") == ShortcutAction::Update && m.owner_of("PAUSE") == ShortcutAction::PauseCuelist && !m.owner_of("Z"));

    ShortcutAction conflict{};
    CHECK(m.assign(ShortcutAction::Store, "U", &conflict) == ShortcutManager::AssignResult::Conflict && conflict == ShortcutAction::Update);
    CHECK(m.keys(ShortcutAction::Store)[0] == "S"); // sin cambios
    CHECK(m.assign(ShortcutAction::Store, "q") == ShortcutManager::AssignResult::Ok && m.keys(ShortcutAction::Store)[0] == "Q");
    CHECK(m.assign(ShortcutAction::Store, "Q") == ShortcutManager::AssignResult::Ok); // su propia tecla no es colisión
    CHECK(m.assign(ShortcutAction::Highlight, "ctrl+h") == ShortcutManager::AssignResult::Ok && m.keys(ShortcutAction::Highlight)[0] == "Ctrl+H");
    CHECK(m.assign(ShortcutAction::Highlight, "  ") == ShortcutManager::AssignResult::Invalid);
    CHECK(m.add_key(ShortcutAction::Clear, "Backspace") == ShortcutManager::AssignResult::Ok && m.keys(ShortcutAction::Clear).size() == 2);
    CHECK(m.add_key(ShortcutAction::Clear, "U", &conflict) == ShortcutManager::AssignResult::Conflict && conflict == ShortcutAction::Update);
    CHECK(m.remove_key(ShortcutAction::Clear, "Backspace") && !m.remove_key(ShortcutAction::Clear, "Delete")); // siempre queda una
    CHECK(!m.is_default());
    m.reset_defaults();
    CHECK(m.is_default());
}

void test_persistence() {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "cuedmx_shortcuts_test";
    { std::error_code rm_ec; fs::remove_all(dir, rm_ec); }
    const std::string path = (dir / "cfg" / "shortcuts.json").string();

    ShortcutManager m;
    std::string error;
    CHECK(m.load_or_create(path, &error)); // crea carpeta y archivo con los valores de fábrica
    CHECK(fs::exists(path));
    CHECK(m.is_default());

    CHECK(m.assign(ShortcutAction::Update, "F5") == ShortcutManager::AssignResult::Ok);
    CHECK(m.save(path, &error));
    ShortcutManager again;
    CHECK(again.load_or_create(path, &error) && again.keys(ShortcutAction::Update)[0] == "F5" && again.keys(ShortcutAction::Store)[0] == "S");

    // Archivo editado a mano: tecla repetida entre acciones, claves desconocidas y tipos erróneos.
    {
        std::ofstream out(path);
        out << R"({"shortcuts": {"store": ["X"], "update": ["x", "Y"], "go": 5, "bogus": ["Z"], "clear": []}})";
    }
    ShortcutManager edited;
    CHECK(edited.load_or_create(path, &error));
    CHECK(edited.keys(ShortcutAction::Store)[0] == "X");
    CHECK(edited.keys(ShortcutAction::Update) == std::vector<std::string>{"Y"}); // la X repetida se descarta
    CHECK(edited.keys(ShortcutAction::MasterGo) == std::vector<std::string>{"Space"});
    CHECK(edited.keys(ShortcutAction::Clear) == std::vector<std::string>{"Delete"});

    // Archivo corrupto: valores de fábrica en memoria y el archivo del usuario no se toca.
    {
        std::ofstream out(path);
        out << "{no es json";
    }
    ShortcutManager broken;
    CHECK(!broken.load_or_create(path, &error) && broken.is_default() && !error.empty());
    std::ifstream in(path);
    std::stringstream content;
    content << in.rdbuf();
    CHECK(content.str() == "{no es json");
    { std::error_code rm_ec; fs::remove_all(dir, rm_ec); }

    CHECK(shortcut_action_from_id("pause") == ShortcutAction::PauseCuelist && !shortcut_action_from_id("nope"));
    const std::string def = default_shortcuts_path();
    CHECK(def.empty() || def.find("shortcuts.json") != std::string::npos);
}

void test_hold_tracker() {
    HoldTracker h;
    // Toque corto (< 2 s): un Tap al soltar.
    CHECK(h.update(true, 0.1f) == HoldTracker::Event::None && h.holding());
    CHECK(h.update(true, 0.5f) == HoldTracker::Event::None);
    CHECK(h.progress() > 0.29f && h.progress() < 0.31f);
    CHECK(h.update(false, 0.016f) == HoldTracker::Event::Tap && h.progress() == 0.0f);
    CHECK(h.update(false, 0.016f) == HoldTracker::Event::None);

    // Pulsación larga: LongPress al llegar a 2 s sin esperar a soltar; al soltar no hay Tap.
    int long_presses = 0, taps = 0;
    for (int i = 0; i < 90; ++i) { // 90 fotogramas de 25 ms = 2,25 s
        const auto e = h.update(true, 0.025f);
        long_presses += e == HoldTracker::Event::LongPress;
        taps += e == HoldTracker::Event::Tap;
    }
    CHECK(long_presses == 1 && taps == 0 && h.progress() == 1.0f);
    CHECK(h.update(false, 0.016f) == HoldTracker::Event::None);

    // Justo por debajo del umbral sigue siendo un toque; cancelar descarta la pulsación.
    CHECK(h.update(true, 1.99f) == HoldTracker::Event::None && h.update(false, 0.016f) == HoldTracker::Event::Tap);
    h.update(true, 0.2f);
    h.cancel();
    CHECK(h.progress() == 0.0f && h.update(false, 0.016f) == HoldTracker::Event::None);
    CHECK(h.update(true, 2.5f) == HoldTracker::Event::LongPress); // una pulsación nueva vuelve a contar
}

void test_quick_entry() {
    QuickEntry q;
    // A + A (< 300 ms) = At Full
    CHECK(!q.press_intensity_prefix(10.0));
    CHECK(q.press_intensity_prefix(10.2) == std::optional<std::string>("At Full"));
    // A + A lento (> 300 ms) no es doble toque: reabre la entrada
    CHECK(!q.press_intensity_prefix(20.0) && !q.press_intensity_prefix(20.5));
    // A + 5 = At 5; A + 5 + 0 = At 5 luego At 50
    q.cancel();
    CHECK(!q.press_intensity_prefix(30.0));
    CHECK(q.press_digit(5, 30.1) == std::optional<std::string>("At 5"));
    CHECK(q.press_digit(0, 30.3) == std::optional<std::string>("At 50"));
    // 1,0,0 = Full y la entrada se cierra
    CHECK(!q.press_intensity_prefix(40.0));
    q.press_digit(1, 40.1);
    q.press_digit(0, 40.2);
    CHECK(q.press_digit(0, 40.3) == std::optional<std::string>("At Full") && !q.press_digit(5, 40.4));
    // caducidad de 1 s y dígitos sin prefijo
    CHECK(!q.press_intensity_prefix(50.0) && !q.press_digit(7, 51.5));
    CHECK(!q.press_digit(7, 52.0));
    // corte a cero y paletas de color
    CHECK(q.press_zero() == std::optional<std::string>("At Zero"));
    CHECK(!q.press_color_prefix(60.0));
    CHECK(q.press_digit(2, 60.1) == std::optional<std::string>("C2"));
}

void test_custom_shortcuts() {
    namespace fs = std::filesystem;
    ShortcutManager m;
    CHECK(m.keys(ShortcutAction::IntensityPrefix) == std::vector<std::string>{"A"});
    CHECK(m.add_custom("F5", CustomShortcut::Kind::Macro, "9003", "Estrobo") == ShortcutManager::AssignResult::Ok);
    CHECK(m.add_custom("F6", CustomShortcut::Kind::Native, "view_2") == ShortcutManager::AssignResult::Ok);
    CHECK(m.add_custom("F7", CustomShortcut::Kind::Command, "Fixture 1 Thru 4 @ 30") == ShortcutManager::AssignResult::Ok);
    CHECK(m.add_custom("f5", CustomShortcut::Kind::Command, "Clear") == ShortcutManager::AssignResult::Conflict); // repetida
    CHECK(m.add_custom("S", CustomShortcut::Kind::Command, "Clear") == ShortcutManager::AssignResult::Conflict);  // de una acción
    CHECK(m.add_custom("F8", CustomShortcut::Kind::Native, "no_existe") == ShortcutManager::AssignResult::Invalid);
    CHECK(m.add_custom("F8", CustomShortcut::Kind::Macro, "abc") == ShortcutManager::AssignResult::Invalid);
    CHECK(m.assign(ShortcutAction::Store, "F6") == ShortcutManager::AssignResult::Conflict); // la usa un atajo de usuario
    CHECK(m.customs().size() == 3 && m.customs()[0].command() == "Macro 9003" && m.customs()[1].command().empty());
    CHECK(m.customs()[0].category() == ShortcutCategory::Macros && m.customs()[1].category() == ShortcutCategory::Views);
    CHECK(!m.is_default());

    const fs::path dir = fs::temp_directory_path() / "cuedmx_shortcuts_custom_test";
    { std::error_code rm_ec; fs::remove_all(dir, rm_ec); }
    const std::string path = (dir / "shortcuts.json").string();
    CHECK(m.save(path));
    ShortcutManager n;
    CHECK(n.load_or_create(path) && n.customs().size() == 3 && n.customs()[2].value == "Fixture 1 Thru 4 @ 30" && n.customs()[0].label == "Estrobo");
    CHECK(n.remove_custom(0) && n.customs().size() == 2 && !n.remove_custom(9));
    n.reset_defaults();
    CHECK(n.is_default() && n.customs().empty());
    { std::error_code rm_ec; fs::remove_all(dir, rm_ec); }
}

} // namespace

// Con 0xc0000409 (abort sin mensaje) el último "-> test_x" impreso delata qué prueba terminó el proceso.
#define TRACE_TEST(fn)                         \
    do {                                       \
        std::fprintf(stderr, "-> " #fn "\n"); \
        std::fflush(stderr);                   \
        fn();                                  \
    } while (0)

int main() try {
    TRACE_TEST(test_quick_entry);
    TRACE_TEST(test_custom_shortcuts);
    TRACE_TEST(test_defaults_and_assign);
    TRACE_TEST(test_persistence);
    TRACE_TEST(test_hold_tracker);
    if (g_failures) {
        std::fprintf(stderr, "%d fallo(s)\n", g_failures);
        return EXIT_FAILURE;
    }
    std::puts("test_shortcuts: OK");
    return EXIT_SUCCESS;
} catch (const std::exception& e) { // una excepción sin capturar acabaría en abort() (0xc0000409 en Windows): se informa el motivo
    std::fprintf(stderr, "excepción no controlada: %s\n", e.what());
    return EXIT_FAILURE;
}
