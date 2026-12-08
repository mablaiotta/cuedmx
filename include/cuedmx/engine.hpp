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

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "cuedmx/core/command_parser.hpp"
#include "cuedmx/core/cuelist.hpp"
#include "cuedmx/core/executor.hpp"
#include "cuedmx/core/macro_manager.hpp"
#include "cuedmx/core/patch_manager.hpp"
#include "cuedmx/core/playback_engine.hpp"
#include "cuedmx/core/preset.hpp"
#include "cuedmx/core/programmer.hpp"
#include "cuedmx/core/showfile.hpp"
#include "cuedmx/core/ticker.hpp"
#include "cuedmx/core/undo.hpp"
#include "cuedmx/core/universe_buffer.hpp"
#include "cuedmx/io/midi_input.hpp"
#include "cuedmx/io/midi_mapping.hpp"
#include "cuedmx/net/artnet_sender.hpp"
#include "cuedmx/net/osc_sender.hpp"
#include "cuedmx/net/sacn_sender.hpp"
#include "cuedmx/net/usb_dmx_sender.hpp"

namespace cuedmx {

namespace net {
class WebServer;
class DiscoveryAnnouncer;
} // namespace net

// Qué protocolos de red emite el hilo de 40 Hz (la salida USB DMX es independiente).
enum class NetworkOutputMode : uint8_t { ArtnetOnly, SacnOnly, Both };
[[nodiscard]] std::string_view network_mode_name(NetworkOutputMode mode) noexcept; // "artnet" | "sacn" | "both"
[[nodiscard]] bool network_mode_from_name(std::string_view name, NetworkOutputMode& out) noexcept;

struct EngineConfig {
    std::string artnet_ip = "127.0.0.1";
    uint16_t http_port = 8080;
    bool enable_web = true;
    // Anuncio de presencia en la LAN (baliza/consulta UDP y mDNS) para CueRemote. Solo se activa si CueDMX Remote
    // está en marcha. Corre en su propio hilo: nunca toca el hilo de 40 Hz.
    bool enable_discovery = true;
    bool discovery_mdns = true;
    bool demo_patch = true; // Dimmer (1), Par RGBW (2) y Cabezal (101) en el universo 0
    // Red predeterminada del equipo. Si no está vacío, start() aplica sus nodos en lugar de `artnet_ip`; si el
    // archivo no existe, emite en broadcast 2.255.255.255 al Universo 1.
    std::string network_defaults_file{};
};

struct CommandResult {
    bool ok = false;
    std::string text;
};

struct EngineStats {
    core::TickerStats ticker;
    uint64_t render_skips = 0; // ticks sin render porque otro hilo retenía el estado (se reenvía el frame previo)
};

// Composición del motor en proceso: estado del show + hilo de 40 Hz + Art-Net + CueDMX Remote.
// Compartido por cuedmx-engine (CLI headless) y cuedmx-gui. Debe residir en el heap (buffer de 128 KiB).
class Engine {
public:
    struct State {
        core::PatchManager& patch;
        core::Programmer& programmer;
        core::PresetManager& presets;
        core::Cuelist& cuelist;
        core::PlaybackEngine& playback;
        core::CommandContext& context;
        core::ExecutorPool& executors;
        core::UndoStack& undo;
        core::ShowSettings& settings;
    };

    explicit Engine(EngineConfig config = {});
    ~Engine();

    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    bool start(std::string* error = nullptr);
    void stop() noexcept; // blackout, para web, ticker y red (idempotente)

    // Misma semántica que la CLI. `remote` restringe comandos peligrosos (exit, rutas en Save/Load Show).
    CommandResult execute(std::string_view line, bool remote = false);

    // Acceso exclusivo al estado. El hilo de 40 Hz nunca espera: si el estado está retenido, reenvía el
    // frame previo, así que las secciones críticas deben ser breves (copiar y soltar).
    template <typename Fn>
    decltype(auto) with_state(Fn&& fn) {
        std::lock_guard lock(mutex_);
        return std::forward<Fn>(fn)(state_);
    }

    // Patch en vivo: además de actualizar el PatchManager, pone a 0 los canales DMX que el fixture deja libres
    // (si no, seguirían emitiéndose con su último valor).
    bool unpatch_fixture(uint32_t id);
    bool move_fixture(uint32_t id, uint16_t universe, uint16_t dmx_address);
    // Fixture Swap en caliente: nuevo perfil (y posición) conservando cues, presets y programador (van por atributo).
    bool repatch_fixture(uint32_t id, std::shared_ptr<const core::FixtureProfile> profile, uint16_t universe,
                         uint16_t dmx_address);
    bool rename_fixture(uint32_t id, std::string name);
    // Cambia el Fixture ID conservando perfil, patch, planta y cuanto lo referencia (cues, presets, ejecutores, escenas,
    // programador). false con el motivo en `error` si el nuevo ID es inválido o ya existe. No es deshacible (limpia el historial).
    bool renumber_fixture(uint32_t from, uint32_t to, std::string* error = nullptr);

    // Nodos Art-Net de salida, editables en caliente. Vacío si el motor no está iniciado. Al aplicarse se copian a
    // ShowSettings::network_nodes (se guardan con el show); al cargar un show con sección "network" se aplican.
    [[nodiscard]] std::vector<net::ArtNetNode> artnet_nodes() const;
    bool set_artnet_nodes(std::vector<net::ArtNetNode> nodes, std::string* error = nullptr);
    // Efectos (FX Engine) sobre la selección actual del programador; devuelve cuántos fixtures los reciben.
    // clear_effects() detiene y limpia toda la modulación. Se guardan con el show.
    std::size_t apply_fx_preset(core::FxPreset preset);
    std::size_t apply_custom_fx(uint32_t def_id); // efecto de usuario del pool sobre la selección
    // STOMP: frena los efectos de la selección (por familia de atributos); ver Programmer::stomp_selected.
    std::size_t stomp(core::FxStompScope scope = core::FxStompScope::All);
    void clear_effects();

    // Protocolo de salida de red: Art-Net 4, sACN (E1.31, multicast 239.255.x.x:5568) o ambos. El universo n del motor
    // sale como universo sACN n. Por defecto solo Art-Net; false si el motor no está iniciado.
    bool set_network_mode(NetworkOutputMode mode) noexcept;
    [[nodiscard]] NetworkOutputMode network_mode() const noexcept { return network_mode_; }
    // Universos sACN que se emiten, en base 1 ("1", "1-4", "1, 2"; vacío = todos). Si el texto no es válido no cambia nada.
    bool set_sacn_universes(const std::string& range, std::string* error = nullptr);
    [[nodiscard]] const std::string& sacn_universes() const noexcept { return sacn_universes_; }
    // Salida USB DMX (Enttec Pro / Open DMX) en paralelo a Art-Net y sACN; null si el motor no está iniciado.
    [[nodiscard]] net::UsbDmxSender* usb_dmx() noexcept { return usb_.get(); }
    // Entrada MIDI USB: los mensajes llegan por una cola sin bloqueos y el hilo de 40 Hz los despacha al mapeo
    // (Grand Master, Blackout, ejecutores, cuelist principal).
    [[nodiscard]] io::MidiInput& midi_input() noexcept { return midi_in_; }
    [[nodiscard]] io::MidiMapper& midi_mapper() noexcept { return midi_map_; }
    // Salida MIDI (feedback a LEDs y faders motorizados): refleja el estado de los ejecutores en las superficies asignadas.
    [[nodiscard]] io::MidiOutput& midi_output() noexcept { return midi_out_; }
    // Página de las superficies MIDI (1..): los faders / botones asignados controlan los ejecutores de esa página.
    void set_midi_page(int page, int page_size);
    // Red predeterminada del equipo (EngineConfig::network_defaults_file o kNetworkDefaultsFile).
    bool save_network_defaults(std::string* error = nullptr);
    bool load_network_defaults(std::string* error = nullptr);
    [[nodiscard]] std::string network_defaults_path() const;

    // Show nuevo (conserva el PIN). Con `keep_patch`: vacía cues (y sus notas), ejecutores y programador, y conserva
    // patch, presets, zonas de escenario y la red actual. Sin él: vacía también patch y presets y aplica la red
    // predeterminada. En ambos casos el show queda sin cambios pendientes.
    void new_show(bool keep_patch = false);

    // Cambios sin guardar ("dirty flag"): lo activan las ediciones del show (comandos que modifican, puntos de
    // deshacer de la GUI, patch, red) y lo limpian Save/Load Show y Show nuevo. La GUI marca sus cambios directos.
    [[nodiscard]] bool dirty() const noexcept { return dirty_.load(std::memory_order_relaxed); }
    void mark_dirty() noexcept { dirty_.store(true, std::memory_order_relaxed); }
    void mark_clean() noexcept { dirty_.store(false, std::memory_order_relaxed); }

    // Copia de respaldo (auto-guardado): serializa el show bajo el mutex y escribe el archivo fuera de él. No limpia
    // el dirty flag ni cambia el show en curso. Apta para llamarse desde un hilo en segundo plano.
    bool save_backup(const std::string& path, std::string* error = nullptr);

    // Punto de deshacer para cambios hechos fuera de la CLI (GUI). Con `coalesce`, acciones repetidas con la
    // misma etiqueta (arrastrar un fader) se agrupan en un solo paso. `exec`: cuelist a restaurar (0 = seleccionado).
    void checkpoint(std::string label, uint8_t scope = core::kUndoProgrammer,
                    std::chrono::milliseconds coalesce = std::chrono::milliseconds(800), int exec = 0);

    // Grabación rápida (modo Simple): guarda el programador como cue del ejecutor `exec` (1 = cuelist principal),
    // en `number` o a continuación del último cue, con nombre y fade opcionales. Respeta el modo Tracking / Cue Only del ejecutor.
    // Se puede deshacer con Oops.
    CommandResult quick_record(int exec, std::optional<float> number = std::nullopt, std::string name = {}, float fade = 0.0f);
    // Siguiente número de cue libre de un ejecutor (último + 1, o 1 si está vacío).
    [[nodiscard]] float next_cue_number(int exec);

    // Cargar a controles: el look completo del cue (estado trackeado, con sus referencias a preset) reemplaza los
    // valores del programador y selecciona sus luminarias, para retocarlo y grabarlo. Se puede deshacer con Oops.
    CommandResult load_cue_to_programmer(int exec, float number);

    // Escenas frecuentes (modo Simple, ranuras 0..kQuickSceneCount-1): guardar la foto del programador con nombre o
    // recuperarla (reemplaza los valores del programador y selecciona sus luminarias). Se guardan con el show.
    // Cada escena vive en un preset `All` (core::link_quick_scene): al recuperarla, los controles quedan referenciados
    // a él y los cues grabados guardan la referencia; guardar encima actualiza el preset y con él esos cues.
    CommandResult store_quick_scene(int slot, std::string name);
    CommandResult recall_quick_scene(int slot);
    bool rename_quick_scene(int slot, std::string name);
    // Vacía la ranura; su preset se borra solo si ningún cue lo referencia.
    bool clear_quick_scene(int slot);
    // Cues (de todos los ejecutores) vinculados al preset de la escena; 0 si la ranura está vacía o sin vincular.
    [[nodiscard]] std::size_t quick_scene_cue_links(int slot);

    // Show Demo Escolar (core::build_demo_show) en lugar del show actual, con la red predeterminada.
    void load_demo_show();

    [[nodiscard]] const core::UniverseBuffer& buffer() const noexcept { return buffer_; }
    [[nodiscard]] EngineStats stats() const noexcept;
    // CueDMX Remote. Ambos toman el mutex solo el tiempo de copiar el estado a texto; la red se escribe fuera de él.
    [[nodiscard]] std::string status_json(); // estado vivo (/api/status y WebSocket cada 66 ms)
    [[nodiscard]] std::string model_json();  // modelo estable: show, patch, layouts, cues y ejecutores (WebSocket, si cambia)
    // Mensaje de la interfaz táctil: {"cmd": "..."} u {"op": "fader|press|flash|bpm|tap|deselect|allstop", ...}. Devuelve la respuesta JSON.
    [[nodiscard]] std::string remote_message(std::string_view message);
    // Nombre del show en curso (cabecera del Remote); lo fijan la GUI y Save / Load Show.
    void set_show_name(std::string name);
    [[nodiscard]] std::string show_name();

    [[nodiscard]] const EngineConfig& config() const noexcept { return config_; }
    [[nodiscard]] bool web_running() const noexcept;
    [[nodiscard]] const std::string& web_error() const noexcept { return web_error_; }

    // Anuncio de presencia en red local (UDP 47800 + mDNS `_cuesuite._tcp`). Se puede activar/desactivar en caliente.
    // `error` recibe el motivo si no se pudo abrir ningún canal (o un aviso si solo falló uno); la salida DMX no se ve afectada.
    bool set_discovery_enabled(bool enabled, std::string* error = nullptr);
    [[nodiscard]] bool discovery_running();
    [[nodiscard]] std::string discovery_summary(); // "UDP + mDNS · 2 interfaces" / "desactivado"

private:
    [[nodiscard]] std::string status_json_locked() const;
    [[nodiscard]] std::string model_json_locked() const;
    void reset_show_locked(bool keep_patch = false);
    [[nodiscard]] std::size_t cues_referencing_locked(uint32_t preset_id) const;
    bool repatch_locked(uint32_t id, std::shared_ptr<const core::FixtureProfile> profile, uint16_t universe,
                        uint16_t dmx_address);
    [[nodiscard]] core::QuickScene* quick_scene_locked(int slot) noexcept;

    EngineConfig config_;
    core::UniverseBuffer buffer_;
    core::PatchManager patch_;
    core::Programmer programmer_{patch_};
    core::PresetManager presets_;
    core::Cuelist cuelist_;
    core::PlaybackEngine playback_{cuelist_, presets_, patch_, programmer_};
    core::ExecutorPool executors_{cuelist_, playback_, presets_, patch_, programmer_};
    core::UndoStack undo_;
    core::ShowSettings settings_;
    core::MacroRunner macro_runner_;           // guiones con Delay (macros, botones y CMD de cues)
    std::vector<std::string> macro_due_;       // líneas vencidas en este ciclo (reutilizado)
    core::CommandContext context_{programmer_, &patch_, &presets_, &cuelist_, &playback_, &executors_, &settings_, &undo_};
    State state_{patch_, programmer_, presets_, cuelist_, playback_, context_, executors_, undo_, settings_};

    std::mutex mutex_;
    std::atomic<bool> output_enabled_{false};
    std::atomic<uint64_t> render_skips_{0};
    std::atomic<bool> dirty_{false};
    mutable std::atomic<uint64_t> remote_last_ticks_{0};     // ciclos vistos por el último estado del Remote
    mutable std::atomic<int64_t> remote_last_advance_ms_{0}; // instante (ms, reloj monotónico) en que los ciclos avanzaron por última vez
    std::string show_name_;

    std::unique_ptr<net::ArtNetSender> sender_;
    std::unique_ptr<net::SacnSender> sacn_;
    std::unique_ptr<net::UsbDmxSender> usb_;
    net::OscSender osc_;                        // reporte /cuedmx/active a CueScript / CuePlay
    std::optional<float> osc_last_cue_{};       // último cue notificado (solo el hilo de 40 Hz)
    NetworkOutputMode network_mode_ = NetworkOutputMode::ArtnetOnly;
    std::string sacn_universes_;
    io::MidiInput midi_in_;
    io::MidiMapper midi_map_;
    io::MidiOutput midi_out_;
    io::MidiFeedback midi_fb_;
    std::unique_ptr<core::Ticker> ticker_;
    std::unique_ptr<net::WebServer> web_;
    std::string web_error_;
    std::mutex discovery_mutex_; // protege discovery_; lo toman la GUI/web, jamás el hilo de 40 Hz
    std::unique_ptr<net::DiscoveryAnnouncer> discovery_;
};

} // namespace cuedmx
