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

#include "cuedmx/engine.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <exception>
#include <thread>

#include "cuedmx/core/demo_show.hpp"
#include "cuedmx/core/json.hpp"
#include "cuedmx/version.hpp"
#include "cuedmx/net/artnet_sender.hpp"
#include "cuedmx/net/discovery.hpp"
#include "cuedmx/net/web_server.hpp"
#include "cuedmx/net/remote_ui.hpp"

namespace cuedmx {

namespace {

using core::AttributeType;
using core::FixtureProfile;
using core::Resolution;

std::shared_ptr<const FixtureProfile> make_dimmer_profile() {
    return std::make_shared<const FixtureProfile>(FixtureProfile{
        "Generic", "Dimmer", 1, {{.attribute = AttributeType::Dimmer, .offset = 0}}});
}

std::shared_ptr<const FixtureProfile> make_rgbw_profile() {
    return std::make_shared<const FixtureProfile>(FixtureProfile{
        "Generic", "LED Par RGBW", 4,
        {
            {.attribute = AttributeType::Red, .offset = 0},
            {.attribute = AttributeType::Green, .offset = 1},
            {.attribute = AttributeType::Blue, .offset = 2},
            {.attribute = AttributeType::White, .offset = 3},
        }});
}

std::shared_ptr<const FixtureProfile> make_moving_head_profile() {
    return std::make_shared<const FixtureProfile>(FixtureProfile{
        "Generic", "Moving Head Basic", 8,
        {
            {.attribute = AttributeType::Pan, .offset = 0, .resolution = Resolution::Bit16, .default_value = 0.5f,
             .highlight_value = 0.5f},
            {.attribute = AttributeType::Tilt, .offset = 2, .resolution = Resolution::Bit16, .default_value = 0.5f,
             .highlight_value = 0.5f},
            {.attribute = AttributeType::Dimmer, .offset = 4},
            {.attribute = AttributeType::Red, .offset = 5},
            {.attribute = AttributeType::Green, .offset = 6},
            {.attribute = AttributeType::Blue, .offset = 7},
        }});
}

std::string to_lower_trimmed(const std::string& s) {
    const auto b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return {};
    const auto e = s.find_last_not_of(" \t\r\n");
    std::string out = s.substr(b, e - b + 1);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

} // namespace

Engine::Engine(EngineConfig config) : config_(std::move(config)) {
    if (config_.demo_patch) {
        patch_.patch_fixture(1, "Dimmer 1", make_dimmer_profile(), 0, 0);
        patch_.patch_fixture(2, "Par RGBW 1", make_rgbw_profile(), 0, 1);
        patch_.patch_fixture(101, "Cabezal 1", make_moving_head_profile(), 0, 10);
    }
    patch_.clear_all(buffer_);
}

Engine::~Engine() { stop(); }

bool Engine::start(std::string* error) {
    if (ticker_) return true;
    try {
        sender_ = config_.network_defaults_file.empty() ? std::make_unique<net::ArtNetSender>(config_.artnet_ip, net::kArtNetPort)
                                                        : std::make_unique<net::ArtNetSender>();
    } catch (const std::exception& e) {
        if (error) *error = e.what();
        return false;
    }
    if (!config_.network_defaults_file.empty() && !load_network_defaults()) {
        // Sin red guardada en este equipo: broadcast de la red 2.x.x.x (estándar Art-Net) al Universo 1.
        set_artnet_nodes({{.name = "Nodo por defecto (Broadcast)", .ip = "2.255.255.255", .universes = {0}}});
    }
    {
        std::lock_guard lock(mutex_);
        settings_.network_nodes = sender_->nodes();
    }
    mark_clean(); // la red inicial no es un cambio del show

    try {
        sacn_ = std::make_unique<net::SacnSender>();
    } catch (const std::exception& ex) {
        std::fprintf(stderr, "sACN no disponible: %s\n", ex.what()); // Art-Net sigue funcionando
    }
    ticker_ = std::make_unique<core::Ticker>(buffer_, *sender_);
    ticker_->set_sacn(sacn_.get());
    usb_ = std::make_unique<net::UsbDmxSender>();
    ticker_->set_usb(usb_.get());
    // Render en el hilo de 40 Hz. Si otro hilo retiene el estado, se reenvía el frame previo y el tiempo
    // se acumula para el siguiente ciclo: el hilo de tiempo real nunca se bloquea.
    ticker_->set_tick_callback([this, pending = 0.0f](float dt) mutable {
        pending += dt;
        if (!output_enabled_.load(std::memory_order_relaxed)) return;
        std::unique_lock lock(mutex_, std::try_to_lock);
        if (!lock.owns_lock()) {
            render_skips_.fetch_add(1, std::memory_order_relaxed);
            return;
        }
        try {
            midi_map_.dispatch_pending(midi_in_.queue(), executors_); // controladoras MIDI -> consola
            executors_.update(pending, buffer_); // ejecutores (incluido el principal) + programador
            // Seguidor escénico: cada cambio del cue en curso (GO, salto del libreto, CLI) se reporta por OSC.
            if (const auto now_cue = playback_.current_cue(); now_cue != osc_last_cue_) {
                osc_last_cue_ = now_cue;
                if (now_cue) osc_.send_active_cue(*now_cue);
            }
            if (midi_out_.is_open()) { // feedback: LEDs y faders motorizados (solo cambios)
                for (const auto& message : midi_fb_.collect(midi_map_.bindings(), midi_map_.exec_offset(), executors_)) midi_out_.send(message);
            }
            // Guiones de botones, del pool de macros y de los CMD de los cues: las esperas (Delay) no bloquean el ciclo.
            macro_due_.clear();
            macro_runner_.update(pending, macro_due_);
            for (const std::string& script : executors_.take_macros()) macro_runner_.start_text(script);
            macro_runner_.update(0.0f, macro_due_);
            for (const std::string& line : macro_due_) {
                if (const auto parsed = core::parse_command(line); parsed.ok) core::execute_command(parsed.command, context_);
            }
        } catch (const std::exception&) {
            // Fallo de asignación al re-evaluar presets: se conserva el frame previo.
        }
        pending = 0.0f;
    });
    output_enabled_.store(true, std::memory_order_relaxed);
    ticker_->start();

    if (config_.enable_web) {
        web_ = std::make_unique<net::WebServer>(config_.http_port);
        web_->set_index_html(net::kRemoteIndexHtml);
        web_->set_status_provider([this] { return status_json(); });
        web_->set_model_provider([this] { return model_json(); });
        web_->set_command_handler([this](std::string_view message) { return remote_message(message); });
        if (!web_->start(&web_error_)) web_.reset();
    }
    // El anuncio es accesorio: si falla, el motor sigue igual (el error queda disponible para la GUI).
    if (config_.enable_discovery && web_) (void)set_discovery_enabled(true);
    return true;
}

void Engine::stop() noexcept {
    {
        std::lock_guard lock(discovery_mutex_);
        if (discovery_) discovery_->stop(); // despedida mDNS antes de cerrar el servidor
        discovery_.reset();
    }
    if (web_) {
        web_->stop();
        web_.reset();
    }
    if (ticker_) {
        output_enabled_.store(false, std::memory_order_relaxed);
        {
            std::lock_guard lock(mutex_);
            patch_.clear_all(buffer_);
        }
        std::this_thread::sleep_for(2 * core::Ticker::kPeriod); // transmitir blackout antes de salir
        ticker_->stop();
    }
    midi_in_.close();
    midi_out_.close();
    if (usb_) usb_->close();
    if (sender_) sender_->close();
}

void Engine::set_midi_page(int page, int page_size) {
    midi_map_.set_exec_offset((std::max(page, 1) - 1) * std::max(page_size, 1));
}

bool Engine::unpatch_fixture(uint32_t id) {
    std::lock_guard lock(mutex_);
    const core::Fixture* f = patch_.get_fixture(id);
    if (!f) return false;
    const uint16_t universe = f->universe;
    const uint16_t address = f->dmx_address;
    const uint16_t footprint = f->profile->footprint;
    patch_.unpatch_fixture(id);
    programmer_.deselect_fixture(id);
    programmer_.set_focus(id, false);
    mark_dirty();
    for (uint16_t i = 0; i < footprint; ++i) buffer_.set_channel(universe, static_cast<uint16_t>(address + i), 0);
    return true;
}

bool Engine::move_fixture(uint32_t id, uint16_t universe, uint16_t dmx_address) {
    std::lock_guard lock(mutex_);
    const core::Fixture* f = patch_.get_fixture(id);
    return f && repatch_locked(id, f->profile, universe, dmx_address);
}

bool Engine::repatch_fixture(uint32_t id, std::shared_ptr<const core::FixtureProfile> profile, uint16_t universe,
                             uint16_t dmx_address) {
    std::lock_guard lock(mutex_);
    return repatch_locked(id, std::move(profile), universe, dmx_address);
}

bool Engine::repatch_locked(uint32_t id, std::shared_ptr<const core::FixtureProfile> profile, uint16_t universe,
                            uint16_t dmx_address) {
    const core::Fixture* f = patch_.get_fixture(id);
    if (!f || !profile) return false;
    const uint16_t old_universe = f->universe;
    const uint16_t old_address = f->dmx_address;
    const uint16_t old_footprint = f->profile->footprint;
    const uint16_t footprint = profile->footprint;
    if (!patch_.repatch_fixture(id, std::move(profile), universe, dmx_address)) return false;
    mark_dirty();
    // Liberar los slots antiguos que no reutiliza la nueva huella; el próximo tick renderiza la nueva.
    for (uint16_t i = 0; i < old_footprint; ++i) {
        const auto slot = static_cast<uint16_t>(old_address + i);
        const bool reused = old_universe == universe && slot >= dmx_address && slot < dmx_address + footprint;
        if (!reused) buffer_.set_channel(old_universe, slot, 0);
    }
    return true;
}

bool Engine::save_backup(const std::string& path, std::string* error) {
    const auto root = with_state([](State& st) {
        return core::serialize_show(st.patch, st.presets, st.cuelist, core::ShowExtras{&st.executors, &st.settings, &st.programmer.fx()});
    });
    return core::write_json_file(path, root, error);
}

void Engine::checkpoint(std::string label, uint8_t scope, std::chrono::milliseconds coalesce, int exec) {
    std::lock_guard lock(mutex_);
    core::Cuelist* list = executors_.cuelist(exec == 0 ? executors_.selected() : exec);
    if (!list) return;
    undo_.checkpoint(std::move(label), scope, programmer_, *list, presets_, patch_, coalesce);
    mark_dirty();
}

void Engine::new_show(bool keep_patch) {
    {
        std::lock_guard lock(mutex_);
        reset_show_locked(keep_patch);
    }
    // Sin archivo de red predeterminada se conserva la red actual; con keep_patch siempre se conserva.
    if (!keep_patch) load_network_defaults();
    mark_clean();
}

void Engine::reset_show_locked(bool keep_patch) {
    if (keep_patch) {
        patch_.reset_all(); // valores base por defecto; el patch (IDs, perfiles, direcciones, layout) no cambia
    } else {
        for (const auto& f : patch_.fixtures()) {
            for (uint16_t i = 0; i < f.profile->footprint; ++i) buffer_.set_channel(f.universe, static_cast<uint16_t>(f.dmx_address + i), 0);
        }
        patch_ = core::PatchManager{};
        presets_.replace_all(core::PresetManager{});
    }
    cuelist_.replace_all(core::Cuelist{});
    executors_.reset();
    macro_runner_.cancel_all();
    programmer_.unpark_all();
    playback_.stop();
    programmer_.deselect_all();
    programmer_.clear_values();
    programmer_.set_highlight(false);
    programmer_.clear_focus();
    programmer_.clear_effects();
    programmer_.fx().clear_custom_defs();
    undo_.clear();
    if (!keep_patch) settings_ = core::ShowSettings{.pro_pin = settings_.pro_pin, .network_nodes = settings_.network_nodes};
}

namespace {

float next_number(const core::Cuelist& list) {
    return list.cues().empty() ? 1.0f : std::floor(list.cues().back().number) + 1.0f;
}

} // namespace

float Engine::next_cue_number(int exec) {
    std::lock_guard lock(mutex_);
    const core::Cuelist* list = executors_.cuelist(exec);
    return list ? next_number(*list) : 1.0f;
}

CommandResult Engine::quick_record(int exec, std::optional<float> number, std::string name, float fade) {
    std::lock_guard lock(mutex_);
    core::Cuelist* list = executors_.cuelist(exec);
    if (!list) return {false, "Error: ejecutor inválido"};
    if (!programmer_.has_recordable()) return {false, "Nada que grabar: mueve algún fader o lanza un efecto primero"};
    const float n = number.value_or(next_number(*list));
    if (!(n > 0.0f)) return {false, "Error: número de cue inválido"};

    char label[64];
    std::snprintf(label, sizeof(label), "Grabar Cue %g en Exec %d", static_cast<double>(n), exec);
    undo_.checkpoint(label, core::kUndoCues, programmer_, *list, presets_, patch_);
    mark_dirty();
    const bool cue_only = !executors_.tracking(exec);
    const core::Cue* cue = list->record_cue(n, programmer_, fade, fade, 0.0f, cue_only, core::RecordMode::Merge);
    if (!cue) return {false, "Error: número de cue inválido"};
    if (!name.empty()) list->set_cue_name(cue->number, std::move(name));

    char msg[160];
    std::snprintf(msg, sizeof(msg), "Cue %g grabado en Exec %d (%s): %zu valor(es), fade %gs%s", static_cast<double>(cue->number),
                  exec, executors_.name(exec).c_str(), cue->value_count(), static_cast<double>(fade), cue_only ? ", cue only" : "");
    return {true, msg};
}

CommandResult Engine::load_cue_to_programmer(int exec, float number) {
    std::lock_guard lock(mutex_);
    core::Cuelist* list = executors_.cuelist(exec);
    if (!list) return {false, "Error: ejecutor inválido"};
    const core::Cue* cue = list->find(number);
    if (!cue) return {false, "Error: el cue no existe"};
    undo_.checkpoint("Cargar Cue a controles", core::kUndoProgrammer, programmer_, *list, presets_, patch_);
    programmer_.deselect_all();
    programmer_.clear_values();
    std::size_t loaded = 0;
    for (const auto& [k, v] : list->playback_look(number)) {
        const uint32_t id = core::key_fixture(k);
        if (!programmer_.set_value(id, core::key_attribute(k), core::ProgrammerValue{v.raw_value, v.is_referenced, v.preset_id})) continue;
        ++loaded;
        if (!programmer_.is_selected(id)) programmer_.select_fixture(id);
    }
    char msg[160];
    std::snprintf(msg, sizeof(msg), "Cue %g cargado a los controles: %zu valor(es) de %zu luminaria(s)", static_cast<double>(cue->number),
                  loaded, programmer_.selection().size());
    return {true, msg};
}

std::size_t Engine::cues_referencing_locked(uint32_t preset_id) const {
    std::size_t n = 0;
    for (const int exec : executors_.ids()) {
        if (const core::Cuelist* list = executors_.cuelist(exec)) n += list->count_cues_referencing(preset_id);
    }
    return n;
}

core::QuickScene* Engine::quick_scene_locked(int slot) noexcept {
    if (slot < 0 || static_cast<std::size_t>(slot) >= settings_.quick_scenes.size()) return nullptr;
    core::QuickScene& scene = settings_.quick_scenes[static_cast<std::size_t>(slot)];
    return scene.empty() ? nullptr : &scene;
}

std::size_t Engine::quick_scene_cue_links(int slot) {
    std::lock_guard lock(mutex_);
    const core::QuickScene* scene = quick_scene_locked(slot);
    return scene && scene->preset_id != 0 ? cues_referencing_locked(scene->preset_id) : 0;
}

CommandResult Engine::store_quick_scene(int slot, std::string name) {
    if (slot < 0 || slot >= core::kQuickSceneCount) return {false, "Error: ranura inválida"};
    std::lock_guard lock(mutex_);
    if (!programmer_.has_values()) return {false, "Nada que guardar: arma la escena en los controles primero"};
    core::QuickScene scene{name.empty() ? "Escena " + std::to_string(slot + 1) : std::move(name), {}};
    // Guardar encima conserva el preset de la escena: los cues vinculados toman los valores nuevos.
    if (const core::QuickScene* old = quick_scene_locked(slot)) scene.preset_id = old->preset_id;
    scene.values.reserve(programmer_.values().size());
    for (const auto& [k, v] : programmer_.values()) {
        const uint32_t id = core::key_fixture(k);
        const core::AttributeType type = core::key_attribute(k);
        const float value = v.is_referenced ? presets_.resolve(v.preset_id, id, type).value_or(v.value) : v.value;
        scene.values.push_back({id, type, value, 0});
    }
    // Orden estable en el archivo (el programador es un mapa sin orden).
    std::sort(scene.values.begin(), scene.values.end(), [](const auto& a, const auto& b) {
        return core::attribute_key(a.fixture, a.type) < core::attribute_key(b.fixture, b.type);
    });
    if (core::Cuelist* list = executors_.cuelist(executors_.selected())) {
        undo_.checkpoint("Guardar Escena " + scene.name, core::kUndoPresets, programmer_, *list, presets_, patch_);
    }
    const uint32_t preset_id = core::link_quick_scene(scene, presets_);
    const std::size_t links = cues_referencing_locked(preset_id);
    auto& scenes = settings_.quick_scenes;
    if (scenes.size() <= static_cast<std::size_t>(slot)) scenes.resize(static_cast<std::size_t>(slot) + 1);
    const std::size_t count = scene.values.size();
    std::string text = "Escena " + std::to_string(slot + 1) + " '" + scene.name + "' guardada (" + std::to_string(count) +
                       " valor(es), Preset " + std::to_string(preset_id) + ")";
    if (links > 0) text += ": " + std::to_string(links) + " cue(s) vinculado(s) actualizado(s)";
    scenes[static_cast<std::size_t>(slot)] = std::move(scene);
    mark_dirty();
    return {true, std::move(text)};
}

CommandResult Engine::recall_quick_scene(int slot) {
    std::lock_guard lock(mutex_);
    if (slot < 0 || static_cast<std::size_t>(slot) >= settings_.quick_scenes.size() ||
        settings_.quick_scenes[static_cast<std::size_t>(slot)].empty()) {
        return {false, "La ranura " + std::to_string(slot + 1) + " está vacía"};
    }
    const core::QuickScene& scene = settings_.quick_scenes[static_cast<std::size_t>(slot)];
    if (core::Cuelist* list = executors_.cuelist(executors_.selected())) {
        undo_.checkpoint("Escena " + scene.name, core::kUndoProgrammer, programmer_, *list, presets_, patch_);
    }
    programmer_.deselect_all();
    programmer_.clear_values();
    std::size_t loaded = 0;
    for (const auto& v : scene.values) {
        // Un preset borrado deja el valor guardado como respaldo.
        const bool referenced = v.preset_id != 0 && presets_.get(v.preset_id) != nullptr;
        if (!programmer_.set_value(v.fixture, v.type, core::ProgrammerValue{v.value, referenced, referenced ? v.preset_id : 0})) continue;
        ++loaded;
        if (!programmer_.is_selected(v.fixture)) programmer_.select_fixture(v.fixture);
    }
    return {true, "Escena '" + scene.name + "' en los controles (" + std::to_string(loaded) + " valor(es))"};
}

bool Engine::rename_quick_scene(int slot, std::string name) {
    std::lock_guard lock(mutex_);
    core::QuickScene* scene = quick_scene_locked(slot);
    if (!scene || name.empty()) return false;
    scene->name = std::move(name);
    if (const core::Preset* preset = presets_.get(scene->preset_id)) {
        core::Preset renamed = *preset;
        renamed.name = scene->name;
        presets_.update(std::move(renamed));
    }
    mark_dirty();
    return true;
}

bool Engine::clear_quick_scene(int slot) {
    std::lock_guard lock(mutex_);
    if (slot < 0 || static_cast<std::size_t>(slot) >= settings_.quick_scenes.size()) return false;
    core::QuickScene& scene = settings_.quick_scenes[static_cast<std::size_t>(slot)];
    // Con cues vinculados el preset queda en el pool: borrarlo los dejaría con el valor de cuando se grabaron.
    if (scene.preset_id != 0 && cues_referencing_locked(scene.preset_id) == 0) presets_.remove(scene.preset_id);
    scene = {};
    mark_dirty();
    return true;
}

void Engine::load_demo_show() {
    new_show(false);
    {
        std::lock_guard lock(mutex_);
        core::build_demo_show(patch_, presets_, cuelist_, settings_);
        patch_.clear_all(buffer_);
    }
    mark_clean();
}

bool Engine::renumber_fixture(uint32_t from, uint32_t to, std::string* error) {
    const auto fail = [&](const char* msg) {
        if (error) *error = msg;
        return false;
    };
    std::lock_guard lock(mutex_);
    if (!patch_.get_fixture(from)) return fail("El fixture no existe");
    if (to == 0 || to > core::kMaxFixtureId) return fail("El ID debe ser un entero positivo (máx. 1048575)");
    if (from == to) return true;
    if (patch_.get_fixture(to)) return fail("Ese Fixture ID ya está en uso");
    if (!patch_.renumber_fixture(from, to)) return fail("No se pudo cambiar el ID");
    programmer_.remap_fixture(from, to);
    presets_.remap_fixture(from, to);
    executors_.remap_fixture(from, to);
    settings_.remap_fixture(from, to);
    undo_.clear(); // las copias del historial usan los IDs anteriores
    mark_dirty();
    return true;
}

bool Engine::rename_fixture(uint32_t id, std::string name) {
    std::lock_guard lock(mutex_);
    if (!patch_.rename_fixture(id, std::move(name))) return false;
    mark_dirty();
    return true;
}

std::string_view network_mode_name(NetworkOutputMode mode) noexcept {
    return mode == NetworkOutputMode::SacnOnly ? "sacn" : mode == NetworkOutputMode::Both ? "both" : "artnet";
}

bool network_mode_from_name(std::string_view name, NetworkOutputMode& out) noexcept {
    for (const auto mode : {NetworkOutputMode::ArtnetOnly, NetworkOutputMode::SacnOnly, NetworkOutputMode::Both}) {
        if (network_mode_name(mode) == name) {
            out = mode;
            return true;
        }
    }
    return false;
}

std::size_t Engine::apply_fx_preset(core::FxPreset preset) {
    std::size_t count = 0;
    {
        std::lock_guard lock(mutex_);
        count = programmer_.apply_fx_preset_to_selected(preset);
    }
    if (count > 0) mark_dirty();
    return count;
}

std::size_t Engine::apply_custom_fx(uint32_t def_id) {
    std::size_t count = 0;
    {
        std::lock_guard lock(mutex_);
        count = programmer_.apply_custom_fx_to_selected(def_id);
    }
    if (count > 0) mark_dirty();
    return count;
}

std::size_t Engine::stomp(core::FxStompScope scope) {
    std::size_t count = 0;
    {
        std::lock_guard lock(mutex_);
        count = programmer_.stomp_selected(scope);
    }
    if (count > 0) mark_dirty();
    return count;
}

void Engine::clear_effects() {
    {
        std::lock_guard lock(mutex_);
        programmer_.clear_effects();
    }
    mark_dirty();
}

bool Engine::set_network_mode(NetworkOutputMode mode) noexcept {
    if (!sender_ || !sacn_) return false;
    network_mode_ = mode;
    sender_->set_enabled(mode != NetworkOutputMode::SacnOnly);
    sacn_->set_enabled(mode != NetworkOutputMode::ArtnetOnly);
    return true;
}

bool Engine::set_sacn_universes(const std::string& range, std::string* error) {
    std::vector<uint16_t> universes;
    if (!net::parse_universe_list(range, universes)) {
        if (error) *error = "universos sACN no válidos: use \"1\", \"1-4\" o \"1, 2\" (1 a 256)";
        return false;
    }
    sacn_universes_ = range;
    if (sacn_) sacn_->set_universe_filter(universes);
    return true;
}

std::vector<net::ArtNetNode> Engine::artnet_nodes() const {
    return sender_ ? sender_->nodes() : std::vector<net::ArtNetNode>{};
}

bool Engine::set_artnet_nodes(std::vector<net::ArtNetNode> nodes, std::string* error) {
    if (!sender_) {
        if (error) *error = "el motor no está iniciado";
        return false;
    }
    if (!sender_->set_nodes(std::move(nodes), error)) return false;
    std::lock_guard lock(mutex_);
    settings_.network_nodes = sender_->nodes();
    mark_dirty();
    return true;
}

std::string Engine::network_defaults_path() const {
    return config_.network_defaults_file.empty() ? std::string(core::kNetworkDefaultsFile) : config_.network_defaults_file;
}

bool Engine::save_network_defaults(std::string* error) {
    if (!sender_) {
        if (error) *error = "el motor no está iniciado";
        return false;
    }
    return core::save_network_defaults(network_defaults_path(), sender_->nodes(), error);
}

bool Engine::load_network_defaults(std::string* error) {
    std::vector<net::ArtNetNode> nodes;
    return core::load_network_defaults(network_defaults_path(), nodes, error) && set_artnet_nodes(std::move(nodes), error);
}

bool Engine::web_running() const noexcept { return web_ && web_->running(); }

bool Engine::set_discovery_enabled(bool enabled, std::string* error) {
    if (!enabled) {
        std::lock_guard lock(discovery_mutex_);
        if (discovery_) discovery_->stop();
        discovery_.reset();
        return true;
    }
    if (!web_running()) {
        if (error) *error = "CueDMX Remote no está en marcha: no hay nada que anunciar";
        return false;
    }
    {
        std::lock_guard lock(discovery_mutex_);
        if (discovery_ && discovery_->running()) return true;
    }
    net::PeerInfo info;
    info.version = kVersionString;
    info.http_port = config_.http_port;
    info.show = show_name(); // toma mutex_ y lo suelta antes de tocar discovery_mutex_
    net::DiscoveryAnnouncer::Options options;
    options.mdns = config_.discovery_mdns;
    auto announcer = std::make_unique<net::DiscoveryAnnouncer>(std::move(info), options);
    const bool ok = announcer->start(error);
    std::lock_guard lock(discovery_mutex_);
    if (ok) discovery_ = std::move(announcer);
    return ok;
}

bool Engine::discovery_running() {
    std::lock_guard lock(discovery_mutex_);
    return discovery_ && discovery_->running();
}

std::string Engine::discovery_summary() {
    std::lock_guard lock(discovery_mutex_);
    if (!discovery_ || !discovery_->running()) return "desactivado";
    const auto st = discovery_->stats();
    std::string text = st.udp_active && st.mdns_active ? "UDP + mDNS" : st.udp_active ? "solo UDP" : "solo mDNS";
    return text + " · " + std::to_string(st.interfaces) + (st.interfaces == 1 ? " interfaz" : " interfaces");
}

EngineStats Engine::stats() const noexcept {
    return {ticker_ ? ticker_->stats() : core::TickerStats{}, render_skips_.load(std::memory_order_relaxed)};
}

CommandResult Engine::execute(std::string_view line, bool remote) {
    const std::string lower = to_lower_trimmed(std::string(line));
    if (lower == "stats") {
        const auto s = stats();
        char buf[200];
        std::snprintf(buf, sizeof(buf), "ticks=%llu overruns=%llu errores=%llu render_omitidos=%llu",
                      static_cast<unsigned long long>(s.ticker.ticks), static_cast<unsigned long long>(s.ticker.overruns),
                      static_cast<unsigned long long>(s.ticker.send_errors),
                      static_cast<unsigned long long>(s.render_skips));
        return {true, buf};
    }
    if (remote && (lower == "exit" || lower == "quit")) return {false, "No permitido desde remoto"};

    const auto result = core::parse_command(line);
    if (!result.ok) return {false, "Error: " + result.error};
    const auto kind = result.command.kind;
    if (remote && (kind == core::Command::Kind::SaveShow || kind == core::Command::Kind::LoadShow) &&
        result.command.name.find_first_of("/\\:") != std::string::npos) {
        return {false, "Error: desde remoto solo se admiten nombres de show sin rutas"};
    }
    std::lock_guard lock(mutex_);
    std::string msg = core::execute_command(result.command, context_);
    const bool ok = !msg.starts_with("Error");
    if (ok) {
        using K = core::Command::Kind;
        switch (kind) {
        case K::SaveShow:
        case K::LoadShow:
            mark_clean();
            show_name_ = result.command.name.empty() ? "show" : result.command.name; // mutex_ ya tomado
            break;
        // Transporte, consultas y modos de salida no cambian el contenido del show.
        case K::Empty:
        case K::ListCues:
        case K::Go:
        case K::Pause:
        case K::Back:
        case K::GotoCue:
        case K::PreviewCue:
        case K::GoExec:
        case K::FlashExec:
        case K::SelectExec:
        case K::SelectGroup:
        case K::EditPreset:
        case K::GrandMaster:
        case K::Blackout:
        case K::Highlight:
        case K::Solo:
        case K::Blind: break;
        default: mark_dirty(); break;
        }
    }
    // Un show con red guardada la aplica al cargarse (el show sin sección "network" conserva la actual).
    if (ok && kind == core::Command::Kind::LoadShow && sender_ && !settings_.network_nodes.empty() &&
        settings_.network_nodes != sender_->nodes()) {
        std::string error;
        if (sender_->set_nodes(settings_.network_nodes, &error)) {
            msg += " · red: " + std::to_string(settings_.network_nodes.size()) + " nodo(s) Art-Net";
        } else {
            msg += " · Aviso: red del show no aplicada (" + error + ")";
            settings_.network_nodes = sender_->nodes();
        }
    }
    return {ok, std::move(msg)};
}

} // namespace cuedmx
