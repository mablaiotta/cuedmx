// SPDX-FileCopyrightText: 2026 Matías Alejandro Blaiotta <contacto@matiasblaiotta.ar>
// SPDX-License-Identifier: AGPL-3.0-or-later
// Simulación end-to-end de una función de teatro de 90 minutos sobre el motor completo (Engine): montaje y patch de
// 24 luminarias mixtas, renumerado en caliente, grupos, presets con color (Edit -> Update), cues con efectos y STOMP,
// ejecutores de botón con macro, MIDI con feedback, estrés a 40 Hz y comprobación de determinismo y de persistencia.

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

#include "cuedmx/core/executor.hpp"
#include "cuedmx/core/fixture_profile.hpp"
#include "cuedmx/core/group_pool.hpp"
#include "cuedmx/core/shortcuts_manager.hpp"
#include "cuedmx/core/showfile.hpp"
#include "cuedmx/core/universe_buffer.hpp"
#include "cuedmx/engine.hpp"
#include "cuedmx/io/midi_mapping.hpp"

#ifdef CUEDMX_TEST_IMGUI
#include "imgui.h"
#endif

using namespace cuedmx;
using core::AttributeType;

namespace {

int g_failures = 0;

#define CHECK(expr)                                                                \
    do {                                                                           \
        if (!(expr)) {                                                             \
            std::fprintf(stderr, "%s:%d: FALLO: %s\n", __FILE__, __LINE__, #expr); \
            ++g_failures;                                                          \
        }                                                                          \
    } while (0)

constexpr float kDt = 0.025f; // 40 Hz
constexpr int kTicksPerSecond = 40;
constexpr int kShowSeconds = 90 * 60;

std::shared_ptr<const core::FixtureProfile> dimmer_profile() {
    return std::make_shared<const core::FixtureProfile>(
        core::FixtureProfile{"Generic", "Dimmer", 1, {{.attribute = AttributeType::Dimmer, .offset = 0}}});
}

std::shared_ptr<const core::FixtureProfile> mover_profile() {
    return std::make_shared<const core::FixtureProfile>(core::FixtureProfile{
        "Generic",
        "Cabezal 9ch",
        9,
        {{.attribute = AttributeType::Pan, .offset = 0, .resolution = core::Resolution::Bit16},
         {.attribute = AttributeType::Tilt, .offset = 2, .resolution = core::Resolution::Bit16},
         {.attribute = AttributeType::Dimmer, .offset = 4},
         {.attribute = AttributeType::Red, .offset = 5},
         {.attribute = AttributeType::Green, .offset = 6},
         {.attribute = AttributeType::Blue, .offset = 7},
         {.attribute = AttributeType::Gobo, .offset = 8}}});
}

std::shared_ptr<const core::FixtureProfile> bar_profile() {
    return std::make_shared<const core::FixtureProfile>(
        core::FixtureProfile{"Generic",
                             "Barra RGBW",
                             4,
                             {{.attribute = AttributeType::Red, .offset = 0},
                              {.attribute = AttributeType::Green, .offset = 1},
                              {.attribute = AttributeType::Blue, .offset = 2},
                              {.attribute = AttributeType::White, .offset = 3}}});
}

// Consola de pruebas: motor completo sin hilos (el ciclo de 40 Hz se avanza a mano) y la misma vía de comandos que la GUI.
struct Console {
    std::unique_ptr<Engine> engine;
    core::UniverseBuffer buffer;

    Console() {
        EngineConfig config;
        config.enable_web = false;
        config.demo_patch = false;
        engine = std::make_unique<Engine>(config);
    }

    CommandResult run(const std::string& line) {
        const CommandResult result = engine->execute(line);
        if (!result.ok) std::fprintf(stderr, "  '%s' -> %s\n", line.c_str(), result.text.c_str());
        CHECK(result.ok);
        return result;
    }

    // Un ciclo de 40 Hz del motor: macros pendientes de los botones, ejecutores y programador.
    void tick() {
        std::vector<std::string> macros;
        engine->with_state([&](Engine::State& s) {
            s.executors.update(kDt, buffer);
            macros = s.executors.take_macros();
        });
        for (const auto& line : macros) (void)engine->execute(line);
    }

    void tick_seconds(float seconds) {
        for (int i = 0; i < static_cast<int>(seconds * kTicksPerSecond); ++i) tick();
    }

    // Avanza `seconds` llamando a `observe()` después de cada ciclo de 40 Hz.
    template <typename Fn>
    void tick_observe(float seconds, Fn&& observe) {
        for (int i = 0; i < static_cast<int>(seconds * kTicksPerSecond); ++i) {
            tick();
            observe();
        }
    }

    // Mayor peso entre los efectos activos (1.0 = a pleno; 0 = ninguno). Un STOMP de cue deja un efecto saliente por luminaria.
    [[nodiscard]] double fx_weight() {
        return engine->with_state([](Engine::State& s) {
            double peak = 0.0;
            for (const auto& e : s.programmer.fx().effects()) peak = std::max<double>(peak, e.weight);
            return peak;
        });
    }

    [[nodiscard]] int dmx(uint16_t channel) const { return buffer.get_channel(0, channel); }
};

// Direcciones DMX (base 0, universo 0): 8 dimmers 0..7, 8 cabezales 100.., 8 barras 300..
uint16_t dimmer_address(int n) { return static_cast<uint16_t>(n); }
uint16_t mover_address(int n) { return static_cast<uint16_t>(100 + n * 9); }
uint16_t bar_address(int n) { return static_cast<uint16_t>(300 + n * 4); }

bool near_dmx(int actual, double percent, int tolerance = 2) {
    return std::abs(actual - static_cast<int>(std::lround(percent * 2.55))) <= tolerance;
}

// ---------------------------------------------------------------- 1. Montaje, patch y renumerado

void rig(Console& c) {
    c.engine->with_state([&](Engine::State& s) {
        for (int i = 0; i < 8; ++i) {
            CHECK(s.patch.patch_fixture(1 + i, "Frente " + std::to_string(i + 1), dimmer_profile(), 0, dimmer_address(i)));
            CHECK(s.patch.patch_fixture(101 + i, "Móvil " + std::to_string(i + 1), mover_profile(), 0, mover_address(i)));
            CHECK(s.patch.patch_fixture(201 + i, "Barra " + std::to_string(i + 1), bar_profile(), 0, bar_address(i)));
        }
        CHECK(s.patch.fixtures().size() == 24);
        // Colisiones: ID repetido y canales ocupados se rechazan sin alterar el patch.
        CHECK(!s.patch.patch_fixture(1, "Duplicado", dimmer_profile(), 0, 50));
        CHECK(!s.patch.patch_fixture(300, "Solapa", dimmer_profile(), 0, mover_address(2)));
        CHECK(s.patch.fixtures().size() == 24);
    });
}

// ---------------------------------------------------------------- 2. Grupos, presets y cues

void program_show(Console& c) {
    // Grupos: frente, móviles, barras y todo.
    c.run("Fixture 1 Thru 8");
    c.run("Store Group 1 Frente");
    c.run("Fixture 101 Thru 108");
    c.run("Store Group 2 Móviles");
    c.run("Fixture 201 Thru 208");
    c.run("Store Group 3 Barras");
    c.run("Fixture 1 Thru 8 + 101 Thru 108 + 201 Thru 208");
    c.run("Store Group 4 Todo");
    c.run("Color Group 1 #E67E22");
    c.run("Clear");
    c.run("Clear");
    c.engine->with_state([&](Engine::State& s) {
        CHECK(s.settings.groups.size() == 4);
        CHECK(core::find_group(s.settings.groups, 4)->fixtures.size() == 24);
        CHECK(core::find_group(s.settings.groups, 1)->color == 0xE67E22FFu);
    });

    // Presets de intensidad, color y posición.
    c.run("Group 1");
    c.run("Dimmer At 70");
    c.run("Record Preset 1 Type Intensity Frente 70");
    c.run("Clear");
    c.run("Clear");
    c.run("Group 3");
    c.run("Red At 100");
    c.run("Green At 0");
    c.run("Blue At 0");
    c.run("Record Preset 10 Type Color Rojo");
    c.run("Color Preset 10 #FF0000");
    c.run("Red At 0");
    c.run("Blue At 100");
    c.run("Record Preset 11 Type Color Azul");
    c.run("Color Preset 11 #1E50FF");
    c.run("Clear");
    c.run("Clear");
    c.run("Group 2");
    c.run("Pan At 50");
    c.run("Tilt At 40");
    c.run("Record Preset 20 Type Position Centro");
    c.run("Color Preset 20 #3FA34D");
    c.run("Clear");
    c.run("Clear");
    c.engine->with_state([&](Engine::State& s) {
        CHECK(s.presets.get(10)->color == 0xFF0000FFu && s.presets.get(11)->name == "Azul");
        CHECK(s.presets.get(20)->type == core::PresetType::Position);
    });

    // Edit Preset -> Update Preset: el azul pasa a un azul más suave conservando nombre y color.
    c.run("Edit Preset 11");
    c.run("Blue At 60");
    c.run("Update Preset 11");
    c.engine->with_state([&](Engine::State& s) {
        const core::Preset* p = s.presets.get(11);
        CHECK(p->name == "Azul" && p->color == 0x1E50FFFFu);
        CHECK(std::fabs(*p->value(201, AttributeType::Blue) - 0.6f) < 1e-3f);
    });
    c.run("Clear");
    c.run("Clear");

    // Cues del Acto I (fundidos de varios segundos).
    c.run("Group 1");
    c.run("Dimmer At 30");
    c.run("Record Cue 1 Fade 2");
    c.run("Preset 1");
    c.run("Group 3");
    c.run("Preset 10");
    c.run("Group 4");
    c.run("Record Cue 2 Fade 5");
    c.run("Clear");
    c.run("Clear");
    c.run("Group 2");
    c.run("Dimmer At 100");
    c.run("Preset 20");
    c.run("Group 3");
    c.run("Preset 11");
    c.run("Record Cue 3 Fade 4");
    c.run("Clear");
    c.run("Clear");
    // Cue 4: efecto de ola de dimmer en el frente.
    c.run("Group 1");
    c.run("Dimmer At 80");
    CHECK(c.engine->apply_fx_preset(core::FxPreset::DimmerWave) == 8);
    c.run("Record Cue 4 Fade 2");
    c.run("Clear");
    c.run("Clear");
    // Cue 5: STOMP del efecto del cue anterior (el frente vuelve a fijo al 50 %). El efecto tiene que estar en marcha
    // para poder frenarlo, así que se reproduce hasta el Cue 4.
    c.run("Goto Cue 4");
    c.tick_seconds(3);
    c.run("Group 1");
    c.run("Stomp Dimmer");
    c.run("Dimmer At 50");
    c.run("Record Cue 5 Fade 3");
    c.run("Clear");
    c.run("Clear");
    // Cue 6: blackout general.
    c.run("Group 4");
    c.run("Dimmer At 0");
    c.run("Red At 0");
    c.run("Blue At 0");
    c.run("Record Cue 6 Fade 4");
    c.run("Clear");
    c.run("Clear");

    // Cues 7 y 8 con Move In Black: el 7 deja los cabezales a oscuras (intensidad 0) en otra posición / color; el 8 los
    // enciende en un punto distinto, con 1 s de espera. El MIB reposiciona los cabezales apagados antes del Go.
    c.run("Group 2");
    c.run("Dimmer At 0");
    c.run("Pan At 20");
    c.run("Tilt At 20");
    c.run("Gobo At 10");
    c.run("Red At 100");
    c.run("Green At 0");
    c.run("Blue At 0");
    c.run("Record Cue 7 Fade 2");
    c.run("Clear");
    c.run("Clear");
    c.run("Group 2");
    c.run("Dimmer At 100");
    c.run("Pan At 80");
    c.run("Tilt At 70");
    c.run("Gobo At 60");
    c.run("Red At 0");
    c.run("Blue At 100");
    c.run("Record Cue 8 Fade 3 Delay 1");
    c.run("Clear");
    c.run("Clear");

    // Ejecutor 2 (ambiente de las barras, a un botón) y botón 9 con macro.
    c.run("Group 3");
    c.run("Preset 10");
    c.run("Record Exec 2 Fade 1");
    c.run("Clear");
    c.run("Clear");
    c.engine->with_state([&](Engine::State& s) {
        s.executors.set_button_mode(2, core::ButtonMode::Toggle);
        CHECK(s.executors.set_button_target(9, core::ButtonTarget::Macro, 0.0f, "Group 1; Dimmer At 20"));
        s.executors.set_button_mode(9, core::ButtonMode::Go);
    });
    c.run("Select Exec 1");

    c.engine->with_state([&](Engine::State& s) {
        CHECK(s.cuelist.cues().size() == 8);
        CHECK(s.executors.cuelist(2)->cues().size() == 1);
        CHECK(!s.cuelist.find(4)->effects.empty());
        CHECK(!s.cuelist.find(5)->stomps.empty());
    });
}

// ---------------------------------------------------------------- 3. Fases verificables del espectáculo

// Move In Black: los cabezales apagados del Cue 7 se reposicionan hacia el Cue 8 (Pan, Tilt, gobo y color) mientras
// su intensidad sigue en 0; el Go posterior solo sube la intensidad (tras 1 s de espera) sin mover nada.
void check_mib(Console& c) {
    c.engine->with_state([](Engine::State& s) {
        s.cuelist.set_mib(true, 2.0f);
        CHECK(s.cuelist.mib_enabled() && s.cuelist.mib_time() == 2.0f);
    });
    const auto pan = [&](int n) { return c.dmx(mover_address(n)); };
    const auto tilt = [&](int n) { return c.dmx(mover_address(n) + 2); };
    const auto dimmer = [&](int n) { return c.dmx(mover_address(n) + 4); };
    const auto gobo = [&](int n) { return c.dmx(mover_address(n) + 8); };

    c.run("Go"); // Cue 7: fade 2 s hacia Pan 20 % / Tilt 20 % / rojo / gobo 10 %, a oscuras
    bool dark = true;
    c.tick_observe(2.05f, [&] { dark = dark && dimmer(0) == 0 && dimmer(7) == 0; });
    CHECK(dark);
    CHECK(near_dmx(pan(0), 20, 3) && near_dmx(tilt(0), 20, 3) && near_dmx(gobo(0), 10, 3) && near_dmx(c.dmx(mover_address(0) + 5), 100));

    // Espera previa al Go: el MIB mueve los cabezales (a oscuras) hacia las posiciones del Cue 8 durante 2 s.
    c.tick_seconds(1.0f);
    CHECK(pan(0) > static_cast<int>(std::lround(25 * 2.55)) && pan(0) < static_cast<int>(std::lround(75 * 2.55))); // a medio camino
    CHECK(dimmer(0) == 0);
    bool dark_while_moving = true;
    c.tick_observe(3.5f, [&] { dark_while_moving = dark_while_moving && dimmer(0) == 0 && dimmer(5) == 0; });
    CHECK(dark_while_moving);
    for (int n = 0; n < 8; ++n) {
        CHECK(near_dmx(pan(n), 80, 3) && near_dmx(tilt(n), 70, 3) && near_dmx(gobo(n), 60, 3));       // posiciones del Cue 8 ya tomadas
        CHECK(c.dmx(mover_address(n) + 5) == 0 && near_dmx(c.dmx(mover_address(n) + 7), 100, 3));      // color: rojo 0, azul 100
    }

    // Go al Cue 8 (espera 1 s + fade 3 s): solo cambia la intensidad.
    c.run("Go");
    bool still = true;
    int max_pan_drift = 0;
    c.tick_observe(1.0f - 0.05f, [&] { still = still && dimmer(0) == 0; });
    CHECK(still); // durante la espera la intensidad no se mueve
    c.tick_observe(3.3f, [&] { max_pan_drift = std::max({max_pan_drift, std::abs(pan(0) - static_cast<int>(std::lround(80 * 2.55))), std::abs(tilt(3) - static_cast<int>(std::lround(70 * 2.55)))}); });
    CHECK(max_pan_drift <= 3);
    for (int n = 0; n < 8; ++n) CHECK(dimmer(n) == 255);
}

void check_scripted_show(Console& c) {
    c.run("Goto Cue 1");
    c.tick_seconds(3);
    CHECK(near_dmx(c.dmx(dimmer_address(0)), 30) && near_dmx(c.dmx(dimmer_address(7)), 30));
    CHECK(c.dmx(bar_address(0)) == 0 && c.dmx(mover_address(0) + 4) == 0);

    // Cue 2: fundido de 5 s -> frente al 70 %, barras en rojo, Group 4 sin más datos.
    c.run("Go");
    c.tick_seconds(2.5f);
    const int mid = c.dmx(dimmer_address(0));
    CHECK(mid > c.dmx(dimmer_address(0)) - 1 && mid > 76 && mid < 179); // a medio fundido entre el 30 % y el 70 %
    c.tick_seconds(3);
    CHECK(near_dmx(c.dmx(dimmer_address(3)), 70) && near_dmx(c.dmx(bar_address(5)), 100) && c.dmx(bar_address(5) + 2) == 0);

    // Cue 3: cabezales a pleno en posición centro, barras en azul suave.
    c.run("Go");
    c.tick_seconds(5);
    CHECK(near_dmx(c.dmx(mover_address(2) + 4), 100) && near_dmx(c.dmx(bar_address(1) + 2), 60) && c.dmx(bar_address(1)) == 0);
    CHECK(std::abs(c.dmx(mover_address(0)) - 128) <= 1); // Pan al 50 % (byte alto)

    // Cue 4 (fade 2 s): el efecto de ola entra con peso creciente de 0 a 1, sin saltos de un ciclo al siguiente.
    c.run("Go");
    {
        double previous = c.fx_weight(), biggest_step = 0.0;
        bool monotonic = true;
        int previous_dmx = c.dmx(dimmer_address(0)), biggest_jump = 0;
        CHECK(previous < 0.05);
        c.tick_observe(2.2f, [&] {
            const double w = c.fx_weight();
            monotonic = monotonic && w + 1e-6 >= previous;
            biggest_step = std::max(biggest_step, w - previous);
            previous = w;
            biggest_jump = std::max(biggest_jump, std::abs(c.dmx(dimmer_address(0)) - previous_dmx));
            previous_dmx = c.dmx(dimmer_address(0));
        });
        CHECK(monotonic && biggest_step < 0.04 && std::fabs(previous - 1.0) < 1e-6); // smoothstep de 2 s: <= 0.019 por ciclo
        CHECK(biggest_jump < 60);                                                    // la entrada del efecto no es a cuchilla
    }
    // El efecto ya modula el dimmer del frente: ocho focos con fases distintas.
    std::array<int, 16> samples{};
    for (int i = 0; i < 16; ++i) {
        c.tick_seconds(0.1f);
        samples[static_cast<std::size_t>(i)] = c.dmx(dimmer_address(0));
    }
    CHECK(*std::max_element(samples.begin(), samples.end()) > *std::min_element(samples.begin(), samples.end()) + 20);
    {
        std::array<int, 8> lanes{};
        for (int i = 0; i < 8; ++i) lanes[static_cast<std::size_t>(i)] = c.dmx(dimmer_address(i));
        CHECK(*std::max_element(lanes.begin(), lanes.end()) != *std::min_element(lanes.begin(), lanes.end()));
    }

    // Cue 5 (STOMP, fade 3 s): el peso del efecto baja de 1 a 0 de forma continua (fade cruzado) y el frente queda fijo al 50 %.
    c.run("Go");
    {
        double previous = c.fx_weight(), biggest_step = 0.0;
        bool monotonic = true, saw_partial = false;
        int previous_dmx = c.dmx(dimmer_address(0)), biggest_jump = 0;
        CHECK(previous > 0.99);
        c.tick_observe(3.4f, [&] {
            const double w = c.fx_weight();
            monotonic = monotonic && w <= previous + 1e-6;
            biggest_step = std::max(biggest_step, previous - w);
            saw_partial = saw_partial || (w > 0.2 && w < 0.8);
            previous = w;
            biggest_jump = std::max(biggest_jump, std::abs(c.dmx(dimmer_address(0)) - previous_dmx));
            previous_dmx = c.dmx(dimmer_address(0));
        });
        CHECK(monotonic && saw_partial && biggest_step < 0.03 && previous == 0.0); // 3 s: <= 0.0125 por ciclo
        CHECK(biggest_jump < 60);                                                    // sin corte a cuchilla al frenar
    }
    c.tick_seconds(1);
    for (int i = 0; i < 8; ++i) CHECK(near_dmx(c.dmx(dimmer_address(i)), 50));
    c.engine->with_state([&](Engine::State& s) { CHECK(!s.programmer.fx().active()); });

    // Botón del ejecutor 2 (barras en rojo en paralelo) y apagado.
    c.engine->with_state([&](Engine::State& s) { s.executors.press_button(2, true); s.executors.press_button(2, false); });
    c.tick_seconds(2);
    CHECK(near_dmx(c.dmx(bar_address(3)), 100));
    c.engine->with_state([&](Engine::State& s) { s.executors.press_button(2, true); });
    c.tick_seconds(1);
    CHECK(c.dmx(bar_address(3)) == 100 || c.dmx(bar_address(3)) == 0); // Off: la pila vuelve a lo que diga la cuelist principal

    // Cue 6: blackout total.
    c.run("Go");
    c.tick_seconds(5);
    for (int i = 0; i < 8; ++i) CHECK(c.dmx(dimmer_address(i)) == 0);
    for (int i = 0; i < 8; ++i) CHECK(c.dmx(mover_address(i) + 4) == 0 && c.dmx(bar_address(i)) == 0 && c.dmx(bar_address(i) + 2) == 0);

    check_mib(c);
}

// ---------------------------------------------------------------- 4. Renumerado en caliente con la función en marcha

void hot_renumber(Console& c) {
    c.run("Goto Cue 3");
    c.tick_seconds(6);
    std::array<uint8_t, 512> before{};
    for (uint16_t ch = 0; ch < 512; ++ch) before[ch] = static_cast<uint8_t>(c.dmx(ch));
    CHECK(before[mover_address(2) + 4] > 200);

    std::string error;
    CHECK(!c.engine->renumber_fixture(102, 1, &error) && !error.empty());      // ID en uso
    CHECK(!c.engine->renumber_fixture(102, 0, &error) && !error.empty());      // inválido
    CHECK(c.engine->renumber_fixture(102, 302, &error));
    CHECK(c.engine->renumber_fixture(205, 405, &error));
    CHECK(c.engine->renumber_fixture(3, 33, &error));
    c.tick_seconds(1);
    for (uint16_t ch = 0; ch < 512; ++ch) CHECK(c.dmx(ch) == before[ch]); // la salida DMX no cambia

    c.engine->with_state([&](Engine::State& s) {
        CHECK(s.patch.get_fixture(302) && !s.patch.get_fixture(102) && s.patch.get_fixture(405) && s.patch.get_fixture(33));
        CHECK(s.patch.get_fixture(302)->dmx_address == mover_address(1));
        const auto* g2 = core::find_group(s.settings.groups, 2);
        CHECK(std::find(g2->fixtures.begin(), g2->fixtures.end(), 302u) != g2->fixtures.end() &&
              std::find(g2->fixtures.begin(), g2->fixtures.end(), 102u) == g2->fixtures.end());
        const auto* cue3 = s.cuelist.find(3);
        CHECK(cue3->values.contains(302) && !cue3->values.contains(102) && cue3->values.contains(405));
        CHECK(s.presets.get(11)->value(405, AttributeType::Blue).has_value() && s.presets.get(20)->value(302, AttributeType::Pan).has_value());
        CHECK(!s.presets.get(10)->value(205, AttributeType::Red).has_value());
    });
    // Siguen funcionando los comandos con los IDs nuevos y la cuelist se reproduce igual.
    c.run("Fixture 302 Dimmer At 10");
    c.run("Clear");
    c.run("Clear");
    c.run("Goto Cue 5");
    c.tick_seconds(4);
    CHECK(near_dmx(c.dmx(dimmer_address(2)), 50)); // el dimmer renumerado (3 -> 33) sigue en la misma dirección DMX
}

// ---------------------------------------------------------------- 5. Estrés: 90 minutos a 40 Hz

struct Lcg {
    uint32_t state;
    uint32_t next() { return state = state * 1664525u + 1013904223u; }
    uint32_t below(uint32_t n) { return (next() >> 8) % n; }
};

// Devuelve una suma de comprobación de toda la salida DMX a lo largo del espectáculo (para comprobar el determinismo).
uint64_t run_ninety_minutes(Console& c, uint32_t seed) {
    Lcg rng{seed};
    uint64_t checksum = 1469598103934665603ull;
    std::size_t max_effects = 0;
    c.engine->with_state([&](Engine::State& s) {
        io::MidiMapper& map = c.engine->midi_mapper();
        map.set_binding({io::MidiTarget::CueGo, 1, io::MidiSource::Note, 1, 36});
        map.set_binding({io::MidiTarget::CuePause, 1, io::MidiSource::Note, 1, 37});
        map.set_binding({io::MidiTarget::CueOff, 1, io::MidiSource::Note, 1, 38});
        map.set_binding({io::MidiTarget::ExecFader, 2, io::MidiSource::ControlChange, 1, 2});
        map.set_binding({io::MidiTarget::ExecButton, 2, io::MidiSource::Note, 1, 40});
        map.set_binding({io::MidiTarget::GrandMaster, 1, io::MidiSource::ControlChange, 1, 7});
        s.executors.set_blackout(false);
        s.executors.set_grand_master(1.0f);
    });
    io::MidiFeedback feedback;
    std::size_t feedback_messages = 0;

    for (int second = 0; second < kShowSeconds; ++second) {
        // Una acción de operador por segundo en promedio.
        switch (rng.below(24)) {
        case 0: (void)c.engine->execute("Go"); break;
        case 1: (void)c.engine->execute("Back"); break;
        case 2: (void)c.engine->execute("Goto Cue " + std::to_string(1 + rng.below(6))); break;
        case 3: (void)c.engine->execute("Pause"); break;
        case 4: (void)c.engine->execute("Group " + std::to_string(1 + rng.below(4))); break;
        case 5: (void)c.engine->execute("Dimmer At " + std::to_string(rng.below(101))); break;
        case 6: (void)c.engine->execute("Preset " + std::to_string(std::array<int, 3>{10, 11, 20}[rng.below(3)])); break;
        case 7: (void)c.engine->execute("Clear"); (void)c.engine->execute("Clear"); break;
        case 8: (void)c.engine->execute("Oops"); break;
        case 9: (void)c.engine->execute("Stomp"); break;
        case 10: c.engine->with_state([&](Engine::State& s) { s.executors.press_button(2, rng.below(2) == 0); }); break;
        case 11: c.engine->with_state([&](Engine::State& s) { s.executors.press_button(9, true); s.executors.press_button(9, false); }); break;
        case 12: (void)c.engine->apply_fx_preset(static_cast<core::FxPreset>(rng.below(static_cast<uint32_t>(core::FxPreset::Custom)))); break;
        case 13:
            c.engine->with_state([&](Engine::State& s) {
                io::MidiMapper& map = c.engine->midi_mapper();
                map.dispatch({io::MidiType::NoteOn, 1, static_cast<uint8_t>(36 + rng.below(3)), 100}, s.executors);
                map.dispatch({io::MidiType::ControlChange, 1, 2, static_cast<uint16_t>(rng.below(128))}, s.executors);
                map.dispatch({io::MidiType::ControlChange, 1, 7, static_cast<uint16_t>(64 + rng.below(64))}, s.executors);
            });
            break;
        case 14: (void)c.engine->execute("Select Exec " + std::to_string(1 + rng.below(2))); break;
        default: break;
        }
        for (int t = 0; t < kTicksPerSecond; ++t) c.tick();

        std::size_t effects = 0;
        c.engine->with_state([&](Engine::State& s) {
            effects = s.programmer.fx().effects().size();
            feedback_messages += feedback.collect(c.engine->midi_mapper().bindings(), 0, s.executors).size();
        });
        max_effects = std::max(max_effects, effects);
        for (uint16_t ch = 0; ch < 512; ch += 3) checksum = (checksum ^ static_cast<uint8_t>(c.dmx(ch))) * 1099511628211ull;
    }
    CHECK(max_effects <= static_cast<std::size_t>(core::kFxMaxEffects));
    CHECK(feedback_messages > 0);
    // Tras el estrés la consola sigue respondiendo.
    (void)c.engine->execute("Clear");
    (void)c.engine->execute("Clear");
    c.engine->with_state([&](Engine::State& s) { CHECK(s.executors.take_macros().size() <= 64); });
    return checksum;
}

// ---------------------------------------------------------------- 6. Estrés concurrente (hilo de 40 Hz real)

std::unique_ptr<Console> make_console() {
    auto c = std::make_unique<Console>();
    rig(*c);
    program_show(*c);
    return c;
}

// Operador, superficie MIDI y panel de botones/faders actúan a la vez contra el motor con su hilo de 40 Hz real. El hilo
// de tiempo real nunca espera al estado (try_lock); la prueba comprueba que sigue avanzando, que no hay bloqueos y que
// todas las macros encoladas se procesan. (Con -fsanitize=thread se comprueban además las carreras de datos.)
void concurrent_stress() {
    auto c = make_console();
    Engine& engine = *c->engine;
    for (int exec = 3; exec <= 5; ++exec) { // tres ejecutores de botón con una escena cada uno
        c->run("Group 1");
        c->run("Dimmer At " + std::to_string(40 + exec * 10));
        c->run("Record Exec " + std::to_string(exec) + " Fade 1");
        c->run("Clear");
        c->run("Clear");
    }
    engine.with_state([&](Engine::State& s) {
        s.executors.set_button_mode(3, core::ButtonMode::Flash);
        s.executors.set_button_mode(4, core::ButtonMode::Toggle);
        s.executors.set_button_mode(5, core::ButtonMode::Go);
        CHECK(core::store_macro(s.settings.macros, 1, "Mezcla", "Group 3; Preset 10; Group 1; Dimmer At 40; Clear"));
        CHECK(core::store_macro(s.settings.macros, 2, "Frente", "Group 1\nDimmer At 80\nMacro 1")); // 'Macro 1' dentro de un macro se ignora
        CHECK(s.executors.set_button_target(6, core::ButtonTarget::Macro, 0.0f, "Macro 1"));
        s.cuelist.set_mib(true, 1.0f);
        io::MidiMapper& map = engine.midi_mapper();
        map.set_binding({io::MidiTarget::CueGo, 1, io::MidiSource::Note, 1, 36});
        map.set_binding({io::MidiTarget::ExecButton, 3, io::MidiSource::Note, 1, 40});
        map.set_binding({io::MidiTarget::ExecButton, 4, io::MidiSource::Note, 1, 41});
        map.set_binding({io::MidiTarget::ExecFader, 3, io::MidiSource::ControlChange, 1, 3});
        map.set_binding({io::MidiTarget::GrandMaster, 1, io::MidiSource::ControlChange, 1, 7});
    });
    std::string error;
    CHECK(engine.start(&error));
    if (!error.empty()) std::fprintf(stderr, "  start: %s\n", error.c_str());

    std::atomic<bool> stop{false};
    std::atomic<uint64_t> operations{0};
    std::thread operator_thread([&] { // la consola del operador
        const std::array<const char*, 10> lines{"Go", "Group 2", "Preset 20", "Macro 1", "Macro 2", "Goto Cue 3", "Back", "Clear", "Clear", "Pause"};
        std::size_t i = 0;
        while (!stop.load()) {
            (void)engine.execute(lines[i++ % lines.size()]);
            operations.fetch_add(1);
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    });
    std::thread midi_thread([&] { // la controladora (único productor de la cola SPSC)
        uint32_t n = 0;
        while (!stop.load()) {
            auto& queue = engine.midi_input().queue();
            queue.push({io::MidiType::NoteOn, 1, static_cast<uint8_t>(n % 3 == 0 ? 36 : n % 3 == 1 ? 40 : 41), 100});
            queue.push({io::MidiType::NoteOff, 1, 40, 0});
            queue.push({io::MidiType::ControlChange, 1, 3, static_cast<uint16_t>((n * 7) % 128)});
            queue.push({io::MidiType::ControlChange, 1, 7, static_cast<uint16_t>(64 + (n * 5) % 64)});
            ++n;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    });
    std::thread surface_thread([&] { // fader de Master, Cruza Manual y botones Flash / Toggle / Go
        float position = 0.0f, step = 0.02f;
        uint32_t n = 0;
        engine.with_state([&](Engine::State& s) { s.playback.set_manual_crossfade(true, 0.0f); });
        while (!stop.load()) {
            engine.with_state([&](Engine::State& s) {
                position += step;
                if (position >= 1.0f || position <= 0.0f) step = -step;
                position = std::clamp(position, 0.0f, 1.0f);
                (void)s.playback.set_manual_position(position); // Cruza Manual
                s.executors.set_level(2, position);             // fader de ejecutor
                s.executors.set_grand_master(0.5f + 0.5f * position);
                s.executors.press_button(3, n % 2 == 0);        // Flash: pulsar / soltar
                if (n % 4 == 0) s.executors.press_button(4, true); // Toggle
                if (n % 3 == 0) s.executors.press_button(5, true); // Go
                if (n % 5 == 0) s.executors.press_button(6, true); // Macro
                if (n % 7 == 0) s.executors.press_button(9, true); // Macro (botón del montaje)
            });
            ++n;
            std::this_thread::sleep_for(std::chrono::milliseconds(3));
        }
        engine.with_state([&](Engine::State& s) { s.playback.set_manual_crossfade(false, 0.0f); });
    });

    std::this_thread::sleep_for(std::chrono::milliseconds(3000));
    stop.store(true);
    operator_thread.join();
    midi_thread.join();
    surface_thread.join();
    std::this_thread::sleep_for(std::chrono::milliseconds(400)); // el ciclo de 40 Hz drena lo pendiente
    const EngineStats stats = engine.stats();
    const std::size_t pending = engine.with_state([](Engine::State& s) { return s.executors.take_macros().size(); });
    engine.stop();
    std::printf("  concurrencia: %llu ciclos de 40 Hz, %llu sin render por contención, %llu operaciones del operador\n",
                static_cast<unsigned long long>(stats.ticker.ticks), static_cast<unsigned long long>(stats.render_skips),
                static_cast<unsigned long long>(operations.load()));
    CHECK(stats.ticker.ticks >= 80);                 // el hilo de tiempo real siguió corriendo (~3.4 s a 40 Hz)
    CHECK(stats.render_skips < stats.ticker.ticks);  // la mayoría de los ciclos pudo renderizar
    CHECK(operations.load() > 100);
    CHECK(pending == 0);                             // todas las macros encoladas se procesaron
    engine.with_state([&](Engine::State& s) {
        for (const int exec : s.executors.ids()) CHECK(s.executors.level(exec) >= 0.0f && s.executors.level(exec) <= 1.0f);
        CHECK(s.executors.grand_master() >= 0.0f && s.executors.grand_master() <= 1.0f);
    });
}

// ---------------------------------------------------------------- 7. Alternancia de vistas en caliente

// 14 vistas con nombres y colores. Con ImGui disponible, los ajustes son los reales (SaveIniSettingsToMemory) tras situar
// tres ventanas en posiciones distintas por vista.
struct ViewSpec {
    const char* window;
    float x, y, w, h;
};

constexpr std::array<const char*, 3> kViewWindows{"Presets", "Grupos", "Ejecutores"};

ViewSpec view_window(int view, int window) {
    return {kViewWindows[static_cast<std::size_t>(window)], 20.0f + 11.0f * static_cast<float>(view) + 300.0f * static_cast<float>(window),
            30.0f + 7.0f * static_cast<float>(view), 260.0f + static_cast<float>(view), 180.0f + 2.0f * static_cast<float>(view)};
}

#ifdef CUEDMX_TEST_IMGUI
struct HeadlessImGui {
    HeadlessImGui() {
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = ImVec2(1600, 900);
        io.DeltaTime = 1.0f / 40.0f;
        io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
        unsigned char* pixels = nullptr;
        int w = 0, h = 0;
        io.Fonts->GetTexDataAsRGBA32(&pixels, &w, &h);
    }
    ~HeadlessImGui() { ImGui::DestroyContext(); }

    // Un cuadro con las tres ventanas; con `force` se fuerza posición / tamaño de la vista indicada.
    void frame(int forced_view = -1, std::array<ImVec2, 3>* positions = nullptr) {
        ImGui::NewFrame();
        for (int i = 0; i < 3; ++i) {
            if (forced_view >= 0) {
                const ViewSpec v = view_window(forced_view, i);
                ImGui::SetNextWindowPos(ImVec2(v.x, v.y), ImGuiCond_Always);
                ImGui::SetNextWindowSize(ImVec2(v.w, v.h), ImGuiCond_Always);
            }
            ImGui::Begin(kViewWindows[static_cast<std::size_t>(i)]);
            if (positions) (*positions)[static_cast<std::size_t>(i)] = ImGui::GetWindowPos();
            ImGui::TextUnformatted("contenido");
            ImGui::End();
        }
        ImGui::Render();
    }
};
#endif

std::vector<core::SavedView> make_views(int count) {
    std::vector<core::SavedView> views;
#ifdef CUEDMX_TEST_IMGUI
    HeadlessImGui imgui;
    for (int i = 0; i < count; ++i) {
        imgui.frame(i);
        imgui.frame(i); // el segundo cuadro asienta posición y tamaño
        size_t size = 0;
        const char* ini = ImGui::SaveIniSettingsToMemory(&size);
        views.push_back({"Vista " + std::to_string(i + 1), std::string(ini, size), {"Presets", "Grupos", "Ejecutores"}, 0x10203040u + static_cast<uint32_t>(i) * 0x01010100u});
    }
#else
    for (int i = 0; i < count; ++i) {
        views.push_back({"Vista " + std::to_string(i + 1), "[Window][Presets]\nPos=20,30\nSize=300,200\n", {"Presets"}, 0x10203040u + static_cast<uint32_t>(i)});
    }
#endif
    return views;
}

// Dos consolas idénticas avanzan en paralelo con las mismas acciones; en una se cambia de vista cada 0.5 s (Load de los
// ajustes de ImGui + un cuadro de interfaz). La salida DMX y el estado del playback tienen que coincidir ciclo a ciclo.
void view_switching_lockstep() {
    auto a = make_console();
    auto b = make_console();
    for (Console* c : {a.get(), b.get()}) c->engine->with_state([](Engine::State& s) { s.cuelist.set_mib(true, 2.0f); });
    const std::vector<core::SavedView> views = make_views(14);
    CHECK(views.size() == 14);
    a->engine->with_state([&](Engine::State& s) { s.settings.views = views; });

    const auto act = [](Console& c, int second) { // mismas acciones, a la misma hora, en ambas consolas
        if (second % 9 == 0) (void)c.engine->execute("Go");
        if (second % 17 == 5) (void)c.engine->execute("Pause");
        if (second % 17 == 6) (void)c.engine->execute("Go");
        if (second % 29 == 11) (void)c.engine->execute("Goto Cue " + std::to_string(1 + second % 8));
        c.engine->with_state([&](Engine::State& s) {
            if (second % 13 == 3) s.executors.press_button(2, true);
            if (second % 11 == 0) s.executors.press_button(9, true);
        });
    };

#ifdef CUEDMX_TEST_IMGUI
    HeadlessImGui imgui;
    imgui.frame();
#endif
    uint64_t switches = 0;
    bool identical = true, same_state = true;
    for (int second = 0; second < 300; ++second) {
        act(*a, second);
        act(*b, second);
        for (int t = 0; t < kTicksPerSecond; ++t) {
            if (t % 20 == 0) {
#ifdef CUEDMX_TEST_IMGUI
                const int view = static_cast<int>(switches % views.size());
                ImGui::LoadIniSettingsFromMemory(views[static_cast<std::size_t>(view)].ini.c_str(), views[static_cast<std::size_t>(view)].ini.size());
                imgui.frame();
#endif
                ++switches;
            }
            a->tick();
            b->tick();
            for (uint16_t ch = 0; ch < 512; ++ch) identical = identical && a->dmx(ch) == b->dmx(ch);
        }
        const auto snapshot = [](Console& c) {
            return c.engine->with_state([](Engine::State& s) {
                return std::make_tuple(s.playback.current_cue(), s.playback.fading(), static_cast<int>(s.playback.progress() * 1000.0f),
                                       s.programmer.fx().effects().size(), s.executors.running(2));
            });
        };
        same_state = same_state && snapshot(*a) == snapshot(*b);
    }
    CHECK(identical && same_state);
    CHECK(switches >= 500);

#ifdef CUEDMX_TEST_IMGUI
    // Cada vista restaura de verdad la posición de sus ventanas (el Load de los ajustes llega a las ventanas ya abiertas).
    for (int view : {0, 7, 13, 3}) {
        ImGui::LoadIniSettingsFromMemory(views[static_cast<std::size_t>(view)].ini.c_str(), views[static_cast<std::size_t>(view)].ini.size());
        std::array<ImVec2, 3> positions{};
        imgui.frame(-1, &positions);
        imgui.frame(-1, &positions);
        for (int w = 0; w < 3; ++w) {
            const ViewSpec v = view_window(view, w);
            CHECK(std::fabs(positions[static_cast<std::size_t>(w)].x - v.x) < 1.0f && std::fabs(positions[static_cast<std::size_t>(w)].y - v.y) < 1.0f);
        }
    }
#endif
}

// ---------------------------------------------------------------- 8. Integridad del showfile (ida y vuelta)

void populate_all_executors(Console& c, const std::vector<core::SavedView>& views) {
    c.engine->with_state([&](Engine::State& s) {
        const std::array<core::ButtonMode, 4> modes{core::ButtonMode::Toggle, core::ButtonMode::Flash, core::ButtonMode::Temp, core::ButtonMode::Go};
        for (const int e : s.executors.ids()) {
            if (e == 1) continue;
            if (e % 6 == 0) { // algunos con cuelist propia (copia de la principal)
                core::Cuelist copy = s.cuelist;
                s.executors.assign(e, std::move(copy), "Escena " + std::to_string(e), static_cast<float>(e % 11) / 10.0f);
            } else {
                s.executors.set_name(e, "Botón " + std::to_string(e));
                s.executors.set_level(e, static_cast<float>(e % 11) / 10.0f);
            }
            s.executors.set_color(e, 0x112233FFu + static_cast<uint32_t>(e) * 0x01000000u);
            s.executors.set_button_mode(e, modes[static_cast<std::size_t>(e) % modes.size()]);
            if (e % 3 == 0) CHECK(s.executors.set_button_target(e, core::ButtonTarget::Cue, static_cast<float>(1 + e % 8)));
            if (e % 3 == 1) CHECK(s.executors.set_button_target(e, core::ButtonTarget::Macro, 0.0f, "Group " + std::to_string(1 + e % 4) + "; Preset " + std::to_string(10 + e % 2)));
            s.executors.set_tracking(e, e % 5 != 0);
            if (e % 7 == 0) s.executors.set_dimmer_mix_mode(e, core::DimmerMixMode::LTP_Override);
            if (e % 11 == 0) s.executors.set_auto_off_on_overwritten(e, true);
            if (e % 13 == 0) s.executors.set_uses_exec_time(e, true);
            if (e % 17 == 0) s.executors.assign_fx(e, core::FxPreset::DimmerWave, {1, 2, 3});
        }
        for (uint32_t id = 1; id <= 12; ++id) {
            CHECK(core::store_macro(s.settings.macros, id, "Macro " + std::to_string(id), "Group " + std::to_string(1 + id % 4) + "; Dimmer At " + std::to_string(10 * id)));
            s.settings.macros.back().color = 0x40000000u | id;
        }
        s.settings.views = views;
        s.settings.window_themes = {{"Presets", 0x3FA34DFFu}, {"Grupos", 0xE67E22FFu}, {"Ejecutores", 0x3B7DD8FFu}, {"Pool Color", 0u}};
    });
}

std::vector<uint8_t> full_dmx(const Console& c) {
    std::vector<uint8_t> out;
    out.reserve(256 * 512);
    for (uint16_t u = 0; u < 256; ++u) {
        for (uint16_t ch = 0; ch < 512; ++ch) out.push_back(c.buffer.get_channel(u, ch));
    }
    return out;
}

// Estado volátil neutro y una pasada fija de reproducción: lo que debe coincidir antes y después de guardar.
std::vector<uint8_t> replay_cue3(Console& c) {
    c.engine->with_state([&](Engine::State& s) {
        s.executors.set_grand_master(1.0f);
        s.executors.set_blackout(false);
        s.executors.set_level(1, 1.0f);
        s.executors.set_level(2, 1.0f);
        s.executors.off(2);
        s.programmer.clear_effects();
        s.playback.stop();
    });
    for (int i = 0; i < 3; ++i) (void)c.engine->execute("Clear");
    (void)c.engine->execute("Select Exec 1");
    (void)c.engine->execute("Goto Cue 3");
    c.tick_seconds(8);
    return full_dmx(c);
}

std::string read_file(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void final_roundtrip(Console& original, const std::vector<core::SavedView>& views) {
    populate_all_executors(original, views);
    const std::vector<uint8_t> dmx_before = replay_cue3(original);
    CHECK(dmx_before[mover_address(0) + 4] > 200);

    // 1) Volcado a un archivo .candileja.json temporal.
    const auto directory = std::filesystem::temp_directory_path();
    const auto first_path = directory / "cuedmx_theater_a.candileja.json";
    const auto second_path = directory / "cuedmx_theater_b.candileja.json";
    core::json::Value root;
    original.engine->with_state([&](Engine::State& s) {
        root = core::serialize_show(s.patch, s.presets, s.cuelist, core::ShowExtras{&s.executors, &s.settings, &s.programmer.fx()});
    });
    std::string error;
    CHECK(core::write_json_file(first_path.string(), root, &error));
    const std::string text_before = root.dump();

    // 2) Motor nuevo desde cero: no queda nada del show anterior.
    Console reloaded;
    reloaded.engine->with_state([&](Engine::State& s) {
        CHECK(s.patch.fixtures().empty() && s.cuelist.cues().empty() && s.presets.presets().empty());
        CHECK(s.settings.groups.empty() && s.settings.macros.empty() && s.settings.views.empty() && s.settings.window_themes.empty());
        CHECK(s.executors.cuelist(2)->cues().empty() && s.executors.button_target(3) == core::ButtonTarget::Cuelist);
    });
    for (uint8_t b : full_dmx(reloaded)) CHECK(b == 0);

    // 3) Recarga del archivo.
    const auto loaded_root = core::read_json_file(first_path.string(), &error);
    CHECK(loaded_root.has_value());
    if (!loaded_root) {
        std::fprintf(stderr, "  read: %s\n", error.c_str());
        return;
    }
    bool loaded = false;
    reloaded.engine->with_state([&](Engine::State& s) {
        loaded = core::deserialize_show(*loaded_root, s.patch, s.presets, s.cuelist, &error,
                                        core::ShowExtras{&s.executors, &s.settings, &s.programmer.fx()});
    });
    CHECK(loaded);
    if (!loaded) {
        std::fprintf(stderr, "  deserialize: %s\n", error.c_str());
        return;
    }

    // 4) El show vuelve idéntico byte a byte: JSON, archivo y estructuras.
    core::json::Value root_after;
    reloaded.engine->with_state([&](Engine::State& s) {
        root_after = core::serialize_show(s.patch, s.presets, s.cuelist, core::ShowExtras{&s.executors, &s.settings, &s.programmer.fx()});
    });
    {
        const std::string text_after = root_after.dump();
        if (text_after != text_before) {
            std::size_t at = 0;
            while (at < text_after.size() && at < text_before.size() && text_after[at] == text_before[at]) ++at;
            std::fprintf(stderr, "  JSON difiere en %zu: antes '%s' / después '%s'\n", at, text_before.substr(at > 60 ? at - 60 : 0, 140).c_str(),
                         text_after.substr(at > 60 ? at - 60 : 0, 140).c_str());
        }
        CHECK(text_after == text_before);
    }
    CHECK(core::write_json_file(second_path.string(), root_after, &error));
    CHECK(read_file(first_path) == read_file(second_path) && !read_file(first_path).empty());

    original.engine->with_state([&](Engine::State& a) {
        reloaded.engine->with_state([&](Engine::State& b) {
            CHECK(a.patch.fixtures().size() == 24 && b.patch.fixtures().size() == 24);
            for (const auto& f : a.patch.fixtures()) {
                const core::Fixture* g = b.patch.get_fixture(f.id);
                CHECK(g && g->name == f.name && g->universe == f.universe && g->dmx_address == f.dmx_address &&
                      g->profile->footprint == f.profile->footprint && g->layout_color == f.layout_color);
            }
            CHECK(a.settings.groups == b.settings.groups && a.settings.macros == b.settings.macros && a.settings.views == b.settings.views);
            CHECK(a.settings.window_themes == b.settings.window_themes && a.settings.layouts == b.settings.layouts);
            CHECK(a.settings.quick_scenes.size() == b.settings.quick_scenes.size());
            CHECK(b.settings.views.size() == 14 && b.settings.macros.size() == 12 && b.settings.groups.size() == 4);
            CHECK(a.presets.presets().size() == b.presets.presets().size() && a.presets.presets().size() >= 4);
            for (const auto& [id, p] : a.presets.presets()) {
                const core::Preset* q = b.presets.get(id);
                CHECK(q && q->name == p.name && q->type == p.type && q->color == p.color && q->values == p.values);
            }
            CHECK(a.cuelist.cues().size() == 8 && b.cuelist.cues().size() == 8);
            CHECK(a.cuelist.mib_enabled() == b.cuelist.mib_enabled() && a.cuelist.mib_time() == b.cuelist.mib_time());
            for (std::size_t i = 0; i < a.cuelist.cues().size(); ++i) {
                const core::Cue& x = a.cuelist.cues()[i];
                const core::Cue& y = b.cuelist.cues()[i];
                CHECK(x.number == y.number && x.name == y.name && x.fade_in == y.fade_in && x.fade_out == y.fade_out && x.delay == y.delay);
                CHECK(x.values.size() == y.values.size() && x.stomps == y.stomps && x.effects.size() == y.effects.size());
                for (const auto& [fixture, attributes] : x.values) {
                    CHECK(y.values.contains(fixture));
                    for (const auto& [attribute, value] : attributes) {
                        const auto it = y.values.at(fixture).find(attribute);
                        CHECK(it != y.values.at(fixture).end() && it->second.raw_value == value.raw_value && it->second.is_referenced == value.is_referenced &&
                              it->second.preset_id == value.preset_id);
                    }
                }
            }
            CHECK(!b.cuelist.find(5)->stomps.empty() && !b.cuelist.find(4)->effects.empty());
            // Ejecutores 1..96, uno por uno.
            CHECK(a.executors.ids() == b.executors.ids());
            for (const int e : a.executors.ids()) {
                CHECK(a.executors.name(e) == b.executors.name(e) && a.executors.level(e) == b.executors.level(e));
                CHECK(a.executors.color(e) == b.executors.color(e) && a.executors.button_mode(e) == b.executors.button_mode(e));
                CHECK(a.executors.button_target(e) == b.executors.button_target(e) && a.executors.button_cue(e) == b.executors.button_cue(e) &&
                      a.executors.button_macro(e) == b.executors.button_macro(e));
                CHECK(a.executors.tracking(e) == b.executors.tracking(e) && a.executors.dimmer_mix_mode(e) == b.executors.dimmer_mix_mode(e) &&
                      a.executors.auto_off_on_overwritten(e) == b.executors.auto_off_on_overwritten(e) &&
                      a.executors.uses_exec_time(e) == b.executors.uses_exec_time(e));
                CHECK((a.executors.fx(e) == nullptr) == (b.executors.fx(e) == nullptr));
                if (a.executors.fx(e)) CHECK(*a.executors.fx(e) == *b.executors.fx(e));
                CHECK(a.executors.cuelist(e)->cues().size() == b.executors.cuelist(e)->cues().size());
            }
            CHECK(b.executors.cuelist(6)->cues().size() == 8 && b.executors.button_target(9) == core::ButtonTarget::Cue);
        });
    });

    // 5) Misma reproducción: cada canal de cada universo coincide con el estado previo al guardado.
    const std::vector<uint8_t> dmx_after = replay_cue3(reloaded);
    CHECK(dmx_after.size() == dmx_before.size());
    std::size_t differences = 0;
    for (std::size_t i = 0; i < dmx_before.size() && i < dmx_after.size(); ++i) differences += dmx_before[i] != dmx_after[i] ? 1 : 0;
    CHECK(differences == 0);

    std::error_code ignored;
    std::filesystem::remove(first_path, ignored);
    std::filesystem::remove(second_path, ignored);
}

// ---------------------------------------------------------------- Auditoría: «Función Estreno en Sala Principal»
// 12 dimmers (frente 1-6, contra 7-12) + 6 cabezales 9ch (Pan/Tilt 16 bits, RGB, gobo), 4 paletas de color, 3 de posición,
// cuelist de 10 cues y operación en vivo: GO / Pausa / Atrás, entrada rápida, Blackout, Flash GM y edición de paleta en caliente.
void audit_estreno() {
    Console c;
    const auto dim = [&](int n) { return c.dmx(static_cast<uint16_t>(n)); };                    // dimmer n (0..11)
    const auto mover = [&](int n, int off) { return c.dmx(static_cast<uint16_t>(200 + n * 9 + off)); }; // cabezal n (0..5)
    const auto all_dark = [&] {
        for (int n = 0; n < 12; ++n) if (dim(n) != 0) return false; // Blackout corta toda la intensidad
        for (int n = 0; n < 6; ++n) if (mover(n, 4) != 0) return false;
        return true;
    };

    // 1) Parcheo, universos y colisiones.
    c.engine->with_state([&](Engine::State& st) {
        for (int i = 0; i < 12; ++i) CHECK(st.patch.patch_fixture(1 + i, "Dimmer " + std::to_string(i + 1), dimmer_profile(), 0, static_cast<uint16_t>(i)));
        for (int i = 0; i < 6; ++i) CHECK(st.patch.patch_fixture(101 + i, "Cabezal " + std::to_string(i + 1), mover_profile(), 0, static_cast<uint16_t>(200 + i * 9)));
        CHECK(st.patch.fixtures().size() == 18);
        CHECK(!st.patch.patch_fixture(50, "Choca con dimmer 3", dimmer_profile(), 0, 2));        // canal ocupado
        CHECK(!st.patch.patch_fixture(51, "Choca con cabezal 2", dimmer_profile(), 0, 212));     // dentro de un cabezal
        CHECK(!st.patch.patch_fixture(1, "ID repetido", dimmer_profile(), 0, 100));
        CHECK(st.patch.patch_fixture(60, "Otro universo", dimmer_profile(), 1, 2));              // mismo canal, otro universo: válido
        CHECK(st.patch.fixtures().size() == 19);
    });

    // 2) Grupos y paletas.
    const auto clear = [&] { c.run("Clear"); c.run("Clear"); };
    c.run("Fixture 1 Thru 6"); c.run("Store Group 1 Frente");
    c.run("Fixture 7 Thru 12"); c.run("Store Group 2 Contra");
    c.run("Fixture 101 Thru 106"); c.run("Store Group 3 Cabezales");
    clear();
    const auto color_preset = [&](int id, const char* name, int r, int g, int b) {
        c.run("Group 3");
        c.run("Red At " + std::to_string(r)); c.run("Green At " + std::to_string(g)); c.run("Blue At " + std::to_string(b));
        c.run(std::string("Record Preset ") + std::to_string(id) + " Type Color " + name);
        clear();
    };
    color_preset(1, "Rojo", 100, 0, 0);
    color_preset(2, "Azul Noche", 5, 10, 60);
    color_preset(3, "Ámbar Cálido", 100, 55, 5);
    color_preset(4, "Blanco Frío", 85, 95, 100);
    const auto pos_preset = [&](int id, const char* name, int pan, int tilt) {
        c.run("Group 3");
        c.run("Pan At " + std::to_string(pan)); c.run("Tilt At " + std::to_string(tilt));
        c.run(std::string("Record Preset ") + std::to_string(id) + " Type Position " + name);
        clear();
    };
    pos_preset(21, "Frente Escenario", 50, 25);
    pos_preset(22, "Centro Actores", 50, 50);
    pos_preset(23, "Cenital", 50, 90);
    c.engine->with_state([&](Engine::State& st) { CHECK(st.presets.presets().size() >= 7); });

    // 3) Cuelist de 10 cues; las paletas se aplican por referencia.
    c.run("Group 1"); c.run("Group 2"); c.run("Fixture 1 Thru 12"); c.run("Dimmer At 15"); c.run("Record Cue 1 Fade 4"); clear();                                  // sala
    c.run("Fixture 1 Thru 6"); c.run("Dimmer At 80"); c.run("Fixture 7 Thru 12"); c.run("Dimmer At 40");
    c.run("Group 3"); c.run("Preset 3"); c.run("Preset 22"); c.run("Dimmer At 60"); c.run("Record Cue 2 Fade 2"); clear();                                         // general cálido
    c.run("Fixture 1 Thru 6"); c.run("Dimmer At 0"); c.run("Group 3"); c.run("Preset 23"); c.run("Preset 4"); c.run("Dimmer At 100"); c.run("Record Cue 3 Fade 1"); clear(); // monólogo
    c.run("Fixture 7 Thru 12"); c.run("Dimmer At 60"); c.run("Group 3"); c.run("Preset 2"); c.run("Preset 21"); c.run("Dimmer At 70"); c.run("Record Cue 4 Fade 3"); clear(); // noche
    c.run("Fixture 1 Thru 6"); c.run("Dimmer At 50"); c.run("Fixture 7 Thru 12"); c.run("Dimmer At 40");
    CHECK(c.engine->apply_fx_preset(core::FxPreset::DimmerWave) == 6);
    c.run("Record Cue 5 Fade 2"); clear();                                                                                                                         // ola en contra
    c.run("Goto Cue 5"); c.tick_seconds(3);
    c.run("Fixture 7 Thru 12"); c.run("Stomp Dimmer"); c.run("Dimmer At 30"); c.run("Record Cue 6 Fade 2"); clear();                                               // STOMP
    c.run("Fixture 1 Thru 6"); c.run("Dimmer At 70"); c.run("Group 3"); c.run("Preset 1"); c.run("Preset 22"); c.run("Dimmer At 90"); c.run("Record Cue 7 Fade 2"); clear();
    c.run("Fixture 1 Thru 6"); c.run("Dimmer At 20"); c.run("Group 3"); c.run("Preset 4"); c.run("Record Cue 8 Fade 2"); clear();
    c.run("Fixture 7 Thru 12"); c.run("Dimmer At 90"); c.run("Group 3"); c.run("Preset 3"); c.run("Record Cue 9 Fade 2"); clear();
    c.run("Fixture 1 Thru 12"); c.run("Dimmer At 0"); c.run("Group 3"); c.run("Dimmer At 0"); c.run("Record Cue 10 Fade 4"); clear();
    c.engine->with_state([&](Engine::State& st) {
        CHECK(st.cuelist.cues().size() == 10);
        for (const float n : {5.0f, 6.0f, 7.0f, 8.0f, 9.0f}) CHECK(st.cuelist.set_cue_times(n, 2.0f, 4.0f, 0.0f)); // Split Fade: In 2 s / Out 4 s
        CHECK(st.cuelist.set_cue_trigger(8, core::TriggerType::Follow));
        CHECK(st.cuelist.set_cue_trigger(9, core::TriggerType::Time, 1.0f));
        // Las paletas están referenciadas (sin valores crudos estáticos) en los cues de color.
        for (const float n : {2.0f, 3.0f, 4.0f, 7.0f, 8.0f, 9.0f}) {
            bool referenced = false;
            for (const auto& [fixture, attrs] : st.cuelist.find(n)->values)
                for (const auto& [attr, v] : attrs) referenced = referenced || (v.is_referenced && v.preset_id != 0);
            CHECK(referenced);
        }
    });

    // 4) Reproducción en vivo.
    c.run("Goto Cue 1"); c.tick_seconds(4.2f);                                           // Cue 1
    CHECK(near_dmx(dim(0), 15) && near_dmx(dim(11), 15));
    c.run("Go"); c.tick_seconds(2.2f);                                                    // Cue 2
    CHECK(near_dmx(dim(0), 80) && near_dmx(dim(8), 40) && near_dmx(mover(0, 5), 100) && near_dmx(mover(3, 6), 55, 3));
    c.run("Go"); c.tick_seconds(0.5f);                                                    // Cue 3, congelado a mitad
    c.run("Pause");
    const int frozen = dim(0);
    CHECK(frozen > 0 && frozen < static_cast<int>(std::lround(80 * 2.55)));
    bool stable = true;
    c.tick_observe(1.0f, [&] { stable = stable && dim(0) == frozen; });
    CHECK(stable);
    c.run("Go"); c.tick_seconds(1.5f);                                                    // reanuda sin saltos
    CHECK(dim(0) == 0 && near_dmx(mover(0, 4), 100) && near_dmx(mover(0, 2), 90, 3) && near_dmx(mover(0, 7), 100, 4)); // frente fuera, cenital, blanco frío
    c.run("Back"); c.tick_seconds(2.5f);                                                  // vuelve al Cue 2 (HTP/LTP)
    CHECK(near_dmx(dim(0), 80) && near_dmx(mover(0, 2), 50, 3) && near_dmx(mover(0, 6), 55, 3));
    c.run("Go"); c.tick_seconds(1.2f); c.run("Go"); c.tick_seconds(3.2f);                 // Cues 3 y 4: noche
    CHECK(near_dmx(mover(1, 7), 60, 3) && near_dmx(dim(9), 60) && near_dmx(mover(1, 2), 25, 3));

    // Edición en caliente de la paleta «Azul Noche»: el cue vinculado cambia sin reiniciar la cuelist.
    c.run("Group 3"); c.run("Edit Preset 2"); c.run("Blue At 30"); c.run("Update Preset 2"); clear();
    c.tick_seconds(0.3f);
    CHECK(near_dmx(mover(1, 7), 30, 3));

    // Entrada rápida durante la escena.
    core::QuickEntry quick;
    double now = 10.0;
    c.run("Fixture 1 Thru 12");
    const auto exec = [&](const std::optional<std::string>& line) { if (line) c.run(*line); c.tick(); };
    exec(quick.press_intensity_prefix(now)); exec(quick.press_intensity_prefix(now + 0.1));   // A+A = Full
    CHECK(near_dmx(dim(0), 100) && near_dmx(dim(11), 100));
    now += 2.0;
    exec(quick.press_intensity_prefix(now)); exec(quick.press_digit(5, now + 0.1)); exec(quick.press_digit(0, now + 0.2)); // A50
    CHECK(near_dmx(dim(0), 50));
    exec(quick.press_zero());                                                                // .
    CHECK(dim(0) == 0);
    now += 2.0;
    c.run("Group 3");
    exec(quick.press_color_prefix(now)); exec(quick.press_digit(1, now + 0.1));              // C1 (paleta de color 1)
    clear();

    // Blackout de emergencia y recuperación; Flash GM al 100 % con el Grand Master bajo.
    c.run("Goto Cue 2"); c.tick_seconds(2.5f);
    c.run("Blackout On"); c.tick_seconds(0.2f);
    CHECK(all_dark());
    c.run("Blackout Off"); c.tick_seconds(0.2f);
    CHECK(near_dmx(dim(0), 80));
    c.engine->with_state([&](Engine::State& st) { st.executors.set_grand_master(0.25f); });
    c.tick_seconds(0.2f);
    CHECK(near_dmx(dim(0), 20, 3));
    c.engine->with_state([&](Engine::State& st) { st.executors.set_grand_master(1.0f); });  // FLASH GM mantenido
    c.tick_seconds(0.2f);
    CHECK(near_dmx(dim(0), 80));

    // Hasta el final de la obra: Cue 10 apaga todo.
    c.run("Goto Cue 9"); c.tick_seconds(3); c.run("Go"); c.tick_seconds(4.5f);
    CHECK(dim(0) == 0 && dim(11) == 0 && mover(0, 4) == 0);
}

} // namespace

int main() {
    audit_estreno();
    Console c;
    rig(c);
    program_show(c);
    check_scripted_show(c);
    hot_renumber(c);

    // 90 minutos de estrés, dos veces con la misma semilla: salida idéntica (determinismo del motor).
    const uint64_t first = run_ninety_minutes(c, 0xC0FFEEu);
    Console again;
    rig(again);
    program_show(again);
    check_scripted_show(again);
    hot_renumber(again);
    const uint64_t second = run_ninety_minutes(again, 0xC0FFEEu);
    CHECK(first == second);

    concurrent_stress();
    view_switching_lockstep();
    final_roundtrip(c, make_views(14));

    if (g_failures) {
        std::fprintf(stderr, "%d fallo(s)\n", g_failures);
        return EXIT_FAILURE;
    }
    std::puts("test_theater_simulation: OK");
    return EXIT_SUCCESS;
}
