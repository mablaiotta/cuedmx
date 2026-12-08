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


// CueDMX Remote (puerto 8080): estado rápido, modelo lento y operaciones táctiles.
//
// Aislamiento de tiempo real: el hilo de 40 Hz toma el estado con try_lock y, si otro hilo lo retiene, reenvía el frame previo.
// Por eso todo lo de aquí es una sección crítica corta: se copia el estado a texto JSON con anexos sobre un único std::string
// (sin árboles de objetos) y la red se escribe siempre fuera del mutex, en el hilo del servidor web.
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>

#include "cuedmx/core/json.hpp"
#include "cuedmx/core/sub_fixture.hpp"
#include "cuedmx/engine.hpp"

#include "cuedmx/net/discovery.hpp"
#include "cuedmx/net/artnet_sender.hpp"
#include "cuedmx/net/usb_dmx_sender.hpp"

namespace cuedmx {

namespace {

// Escritor JSON mínimo: sin asignaciones salvo el crecimiento de la cadena de salida.
class Json {
public:
    explicit Json(std::string& out) : out_(out) {}
    Json& obj() { return open('{'); }
    Json& end_obj() { return close('}'); }
    Json& arr() { return open('['); }
    Json& end_arr() { return close(']'); }
    Json& key(std::string_view k) {
        comma();
        core::json::escape_string(k, out_);
        out_ += ':';
        after_key_ = true;
        return *this;
    }
    Json& str(std::string_view s) {
        comma();
        core::json::escape_string(s, out_);
        return *this;
    }
    Json& num(double v) {
        comma();
        char buf[32];
        if (!std::isfinite(v)) v = 0.0;
        if (v == std::trunc(v) && std::fabs(v) < 1e15) std::snprintf(buf, sizeof buf, "%.0f", v);
        else std::snprintf(buf, sizeof buf, "%.4g", v);
        out_ += buf;
        return *this;
    }
    Json& boolean(bool v) {
        comma();
        out_ += v ? "true" : "false";
        return *this;
    }
    Json& null() {
        comma();
        out_ += "null";
        return *this;
    }
    // Atajos clave + valor.
    Json& kv(std::string_view k, double v) { return key(k).num(v); }
    Json& kv(std::string_view k, std::string_view v) { return key(k).str(v); }
    Json& kb(std::string_view k, bool v) { return key(k).boolean(v); }

private:
    void comma() {
        if (after_key_) {
            after_key_ = false;
            return;
        }
        if (need_comma_ & 1u) out_ += ',';
        need_comma_ |= 1u;
    }
    Json& open(char c) {
        comma();
        out_ += c;
        need_comma_ <<= 1; // nivel nuevo, sin coma pendiente
        return *this;
    }
    Json& close(char c) {
        need_comma_ >>= 1;
        need_comma_ |= 1u; // el contenedor cerrado cuenta como valor del nivel padre
        out_ += c;
        return *this;
    }
    std::string& out_;
    uint64_t need_comma_ = 0;
    bool after_key_ = false;
};

constexpr std::size_t kMaxRemoteFixtures = 2048; // un patch gigante no puede monopolizar el mutex ni el ancho de banda
constexpr std::size_t kMaxRemoteCues = 600;

std::string hex_color(uint32_t rgba) { return core::format_color_hex(rgba); }

struct FixtureLook {
    float intensity = 0.0f; // 0..1 (dimmer, o el canal de color más alto si no tiene)
    bool has_color = false;
    int rgb[3] = {0, 0, 0}; // color real de salida: ya escalado por el dimmer
};

// Intensidad y color de un conjunto de canales (un aparato entero o una celda). `master_scale`: dimmer Master de un
// aparato con celdas (las celdas se atenúan con él).
FixtureLook look_of(const core::Fixture& f, const core::UniverseBuffer& buffer, int instance, float master_scale) {
    FixtureLook look;
    float dimmer = -1.0f;
    int rgb[3] = {-1, -1, -1};
    int white = 0;
    for (const auto& ch : f.profile->channels) {
        if (static_cast<int>(ch.instance) != instance) continue;
        const int v = buffer.get_channel(f.universe, static_cast<uint16_t>(f.dmx_address + ch.offset));
        switch (ch.attribute) {
        case core::AttributeType::Dimmer: dimmer = static_cast<float>(v) / 255.0f; break;
        case core::AttributeType::Red: rgb[0] = v; break;
        case core::AttributeType::Green: rgb[1] = v; break;
        case core::AttributeType::Blue: rgb[2] = v; break;
        case core::AttributeType::White: white = v; break;
        default: break;
        }
    }
    look.has_color = rgb[0] >= 0 && rgb[1] >= 0 && rgb[2] >= 0;
    const float scale = (dimmer >= 0.0f ? dimmer : 1.0f) * master_scale;
    if (look.has_color) {
        for (int i = 0; i < 3; ++i) look.rgb[i] = std::clamp(static_cast<int>(std::lround(static_cast<float>(std::min(255, rgb[i] + white)) * scale)), 0, 255);
    }
    const float base = dimmer >= 0.0f ? dimmer : (look.has_color ? static_cast<float>(std::max({rgb[0], rgb[1], rgb[2], white})) / 255.0f : 0.0f);
    look.intensity = std::clamp(base * master_scale, 0.0f, 1.0f);
    return look;
}

void write_cue(Json& j, const core::Cue* cue) {
    if (!cue) {
        j.null();
        return;
    }
    j.obj().kv("number", cue->number).kv("name", cue->name).end_obj();
}

} // namespace

std::string Engine::status_json() {
    std::string out;
    {
        std::lock_guard lock(mutex_);
        out = status_json_locked();
    }
    return out; // la red se escribe fuera del mutex
}

std::string Engine::model_json() {
    std::string out;
    {
        std::lock_guard lock(mutex_);
        out = model_json_locked();
    }
    return out;
}

void Engine::set_show_name(std::string name) {
    {
        std::lock_guard lock(mutex_);
        show_name_ = name;
    }
    // Copia liviana al anunciador de red, fuera de mutex_ (el hilo de 40 Hz solo hace try_lock sobre mutex_).
    std::lock_guard lock(discovery_mutex_);
    if (discovery_) discovery_->set_show_name(std::move(name));
}

std::string Engine::show_name() {
    std::lock_guard lock(mutex_);
    return show_name_;
}

// Estado vivo (cada 66 ms, solo si cambia): transporte, cues, banderas, masters, salida DMX y valores de salida por aparato.
std::string Engine::status_json_locked() const {
    static constexpr const char* kTransport[] = {"Stopped", "Playing", "Paused"};
    // El Remote sigue al ejecutor seleccionado (destino de Go/Back).
    const int sel = executors_.selected();
    const core::Cuelist& list = *executors_.cuelist(sel);
    const core::PlaybackEngine& pb = *executors_.playback(sel);

    std::string out;
    out.reserve(4096 + patch_.fixtures().size() * 40);
    Json j(out);
    j.obj().kv("type", "status");
    j.kv("transport", kTransport[static_cast<int>(pb.state())]);
    const auto current = pb.current_cue();
    j.key("cue");
    write_cue(j, current ? list.find(*current) : nullptr);
    j.key("next");
    write_cue(j, list.next_after(current));
    j.kb("awaiting_restart", pb.awaiting_restart()).kb("fading", pb.fading()).kv("progress", pb.progress());
    j.kv("cue_count", static_cast<double>(list.cues().size()));
    j.kb("highlight", programmer_.highlight()).kb("solo", programmer_.solo()).kb("blind", programmer_.blind());
    j.kv("exec", sel).kv("grand_master", executors_.grand_master()).kb("blackout", executors_.blackout());
    j.key("selection").arr();
    for (const uint32_t id : programmer_.selection()) j.num(id);
    j.end_arr();

    // Salida: motor vivo (los ciclos avanzan), nodos de red activos y USB.
    const uint64_t ticks = ticker_ ? ticker_->stats().ticks : 0;
    // DMX ON: los ciclos avanzaron en el último cuarto de segundo (evita parpadeos entre dos lecturas muy seguidas).
    const auto now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    if (ticks != remote_last_ticks_.exchange(ticks, std::memory_order_relaxed)) remote_last_advance_ms_.store(now_ms, std::memory_order_relaxed);
    const bool alive = now_ms - remote_last_advance_ms_.load(std::memory_order_relaxed) < 250;
    bool any_node = false;
    for (const auto& n : sender_ ? sender_->nodes() : std::vector<net::ArtNetNode>{}) any_node = any_node || n.enabled;
    j.key("dmx").obj();
    j.kb("on", alive && (any_node || (usb_ && usb_->is_open())));
    j.kv("net", network_mode_name(network_mode_));
    j.kb("nodes", any_node);
    j.kb("usb", usb_ && usb_->is_open() && usb_->enabled());
    j.end_obj();

    // Masters especiales y de velocidad.
    j.key("masters").obj();
    j.key("prog_time").arr().boolean(programmer_.program_time_enabled()).num(programmer_.program_time()).end_arr();
    j.key("exec_time").arr().boolean(executors_.exec_time_enabled()).num(executors_.exec_time()).end_arr();
    j.kv("rate", executors_.rate_master());
    j.key("bpm").arr();
    for (std::size_t i = 0; i < core::FxEngine::kSpeedMasterCount; ++i) j.num(programmer_.fx().speed(i).bpm());
    j.end_arr().end_obj();

    // Ejecutores con algo que mostrar (en marcha, con el fader movido o en flash); el resto está en su estado de fábrica.
    // [número interno, nivel 0..1, estado 0 parado / 1 en marcha / 2 en pausa, flash, efecto activo]
    j.key("ex").arr();
    for (const int id : executors_.ids()) {
        const auto state = executors_.playback(id)->state();
        const float level = executors_.level(id);
        const bool flash = executors_.flash(id);
        const bool fx_on = executors_.fx(id) != nullptr && executors_.fx_running(id);
        if (state == core::TransportState::Stopped && level == 1.0f && !flash && !fx_on) continue;
        j.arr().num(id).num(level).num(static_cast<int>(state)).num(flash ? 1 : 0).num(fx_on ? 1 : 0).end_arr();
    }
    j.end_arr();

    // Salida real por aparato (y por celda) para la vista de layout.
    j.key("fixtures").arr();
    std::size_t count = 0;
    for (const auto& f : patch_.fixtures()) {
        if (++count > kMaxRemoteFixtures) break;
        const int cells = f.profile->instance_count();
        float master = 1.0f;
        if (cells > 0) { // el dimmer Master escala a las celdas
            const auto m = std::find_if(f.profile->channels.begin(), f.profile->channels.end(),
                                        [](const auto& ch) { return ch.instance == 0 && ch.attribute == core::AttributeType::Dimmer; });
            if (m != f.profile->channels.end()) master = static_cast<float>(buffer_.get_channel(f.universe, static_cast<uint16_t>(f.dmx_address + m->offset))) / 255.0f;
        }
        const FixtureLook main_look = look_of(f, buffer_, 0, 1.0f);
        j.obj().kv("id", f.id).kv("intensity", main_look.intensity);
        if (main_look.has_color) j.key("color").arr().num(main_look.rgb[0]).num(main_look.rgb[1]).num(main_look.rgb[2]).end_arr();
        if (cells > 0) {
            j.key("cells").arr();
            for (int k = 1; k <= cells; ++k) {
                const FixtureLook cell = look_of(f, buffer_, k, master);
                j.arr().num(std::round(cell.intensity * 100.0f) / 100.0f);
                if (cell.has_color) j.num(cell.rgb[0]).num(cell.rgb[1]).num(cell.rgb[2]);
                j.end_arr();
            }
            j.end_arr();
        }
        j.end_obj();
    }
    j.end_arr().end_obj();
    return out;
}

// Modelo estable (se reenvía solo si cambia): show, patch, layouts, cues del ejecutor seleccionado y ejecutores personalizados.
std::string Engine::model_json_locked() const {
    const int sel = executors_.selected();
    const core::Cuelist& list = *executors_.cuelist(sel);

    std::string out;
    out.reserve(8192 + patch_.fixtures().size() * 80);
    Json j(out);
    j.obj().kv("type", "model").kv("show", show_name_).kb("dirty", dirty());
    j.kv("exec", sel).kv("exec_name", executors_.name(sel));
    j.key("pages").arr();
    for (const uint8_t blocks : executors_.layout()) j.num(blocks);
    j.end_arr();

    j.key("fixtures").arr();
    std::size_t count = 0;
    for (const auto& f : patch_.fixtures()) {
        if (++count > kMaxRemoteFixtures) break;
        j.obj().kv("id", f.id).kv("name", f.name).kv("model", f.profile->model).kv("u", f.universe + 1).kv("a", f.dmx_address + 1);
        if (const int cells = f.profile->instance_count(); cells > 0) j.kv("cells", cells);
        j.end_obj();
    }
    j.end_arr();

    // Layouts: posiciones (sin posición propia, el cliente ubica el aparato en rejilla) y objetos del mapa.
    j.key("layouts").arr();
    for (const auto& layout : settings_.layouts) {
        j.obj().kv("id", layout.id).kv("name", layout.name).kb("auto", layout.auto_place);
        j.key("pos").obj();
        for (const auto& [id, p] : layout.positions) {
            char key[16];
            std::snprintf(key, sizeof key, "%u", id);
            j.key(key).arr().num(p.x).num(p.y).end_arr();
        }
        j.end_obj();
        j.key("objs").arr();
        for (const auto& o : layout.objects) {
            j.obj().kv("k", core::layout_object_kind_name(o.kind)).kv("t", o.text).kv("x", o.x).kv("y", o.y).kv("w", o.w).kv("h", o.h);
            j.kv("c", hex_color(o.color));
            if (o.kind == core::LayoutObjectKind::PresetButton) j.kv("p", o.preset_id);
            if (o.kind == core::LayoutObjectKind::GroupButton) {
                j.key("f").arr();
                for (const uint32_t id : o.fixtures) j.num(id);
                j.end_arr();
            }
            j.end_obj();
        }
        j.end_arr().end_obj();
    }
    j.end_arr();

    // Lista de cues del ejecutor seleccionado, con tiempos y notas.
    j.key("cues").arr();
    std::size_t cues = 0;
    for (const auto& c : list.cues()) {
        if (++cues > kMaxRemoteCues) break;
        j.obj().kv("n", c.number).kv("name", c.name).kv("fi", c.fade_in).kv("fo", c.fade_out).kv("d", c.delay);
        j.kv("tr", core::trigger_type_name(c.trigger_type));
        if (c.trigger_type == core::TriggerType::Time) j.kv("tt", c.trigger_time);
        if (!c.notes.empty()) j.kv("notes", c.notes);
        if (!c.prompt_text.empty()) j.kv("pr", c.prompt_text);
        j.end_obj();
    }
    j.end_arr();

    // Solo los ejecutores con nombre, cues, color, modo o destino propios; los demás son «Exec n» / «Sin asignar».
    j.key("execs").arr();
    for (const int id : executors_.ids()) {
        const bool button = core::executor_is_button(id);
        const std::size_t cue_count = executors_.cuelist(id)->cues().size();
        const core::ExecutorFx* fx = executors_.fx(id);
        const bool custom = id == 1 || executors_.name(id) != core::ExecutorPool::default_name(id) || cue_count > 0 ||
                            executors_.color(id) != core::kNoExecutorColor || executors_.button_mode(id) != core::ButtonMode::Toggle ||
                            executors_.button_target(id) != core::ButtonTarget::Cuelist || executors_.mode(id) != core::ExecutorMode::Playback ||
                            fx != nullptr || executors_.get_speed_master_link(id) != 0;
        if (!custom) continue;
        j.obj().kv("id", id).kv("name", executors_.name(id)).kv("cc", static_cast<double>(cue_count));
        if (executors_.color(id) != core::kNoExecutorColor) j.kv("col", hex_color(executors_.color(id)));
        if (button) {
            j.kv("bm", core::button_mode_name(executors_.button_mode(id)));
            if (executors_.button_target(id) != core::ButtonTarget::Cuelist) {
                j.kv("bt", core::button_target_name(executors_.button_target(id)));
                if (executors_.button_target(id) == core::ButtonTarget::Cue) j.kv("bc", executors_.button_cue(id));
                if (executors_.button_target(id) == core::ButtonTarget::Macro) j.kv("bx", executors_.button_macro(id));
            }
        }
        if (executors_.mode(id) != core::ExecutorMode::Playback) j.kv("mode", core::executor_mode_name(executors_.mode(id)));
        if (fx) j.kv("fx", core::fx_preset_label(fx->preset));
        j.end_obj();
    }
    j.end_arr().end_obj();
    return out;
}

// Mensajes de la interfaz táctil: {"cmd": "..."} (línea del parser) u {"op": ...} para lo que la consola no expresa
// (faders analógicos, pulsar / soltar, BPM). Todo es una sección crítica corta bajo el mutex del estado.
std::string Engine::remote_message(std::string_view message) {
    const auto fail = [](std::string_view text) {
        std::string out;
        Json(out).obj().kv("type", "reply").kb("ok", false).kv("text", text).end_obj();
        return out;
    };
    std::string cmd(message);
    bool quiet = false;
    if (!message.empty() && message.front() == '{') {
        const auto parsed = core::json::parse(message);
        if (!parsed || !parsed->is_object()) return fail("JSON no válido");
        quiet = parsed->find("quiet") && parsed->find("quiet")->as_bool();
        if (const auto* op = parsed->find("op"); op && op->is_string()) {
            const std::string& name = op->as_string();
            const auto number = [&](const char* key, double fallback) {
                const auto* v = parsed->find(key);
                return v && v->is_number() ? v->as_number() : fallback;
            };
            const int exec = static_cast<int>(number("exec", 0));
            const bool down = parsed->find("down") && parsed->find("down")->as_bool();
            std::string text;
            {
                std::lock_guard lock(mutex_);
                if (name == "fader" || name == "press" || name == "flash") {
                    if (!executors_.valid(exec)) return fail("El ejecutor no existe");
                    if (name == "fader") executors_.set_level(exec, static_cast<float>(number("v", 1.0)));
                    else if (name == "press") executors_.press_button(exec, down);
                    else executors_.set_flash(exec, down);
                } else if (name == "bpm" || name == "tap") {
                    const auto n = static_cast<std::size_t>(std::clamp(number("n", 0), 0.0, 3.0));
                    if (name == "bpm") programmer_.fx().speed(n).set_bpm(static_cast<float>(std::clamp(number("v", 120.0), 20.0, 240.0)));
                    else programmer_.fx().speed(n).tap_tempo();
                } else if (name == "deselect") { // quita solo la selección (CLEAR avanzaría a borrar valores)
                    programmer_.deselect_all();
                } else if (name == "allstop") { // detiene todos los ejecutores y los efectos; no toca el programador
                    for (const int id : executors_.ids()) executors_.off(id);
                    programmer_.clear_effects();
                    text = "All Stop: ejecutores y efectos detenidos";
                } else {
                    return fail("Operación desconocida: " + name);
                }
            }
            std::string out;
            Json j(out);
            j.obj().kv("type", "reply").kb("ok", true).kv("text", text);
            if (quiet || text.empty()) j.kb("quiet", true);
            j.end_obj();
            return out;
        }
        const auto* c = parsed->find("cmd");
        if (!c || !c->is_string()) return fail("JSON sin campo 'cmd' ni 'op'");
        cmd = c->as_string();
    }
    const auto result = execute(cmd, true);
    std::string out;
    Json j(out);
    j.obj().kv("type", "reply").kb("ok", result.ok).kv("text", result.text);
    if (quiet) j.kb("quiet", true);
    j.end_obj();
    return out;
}

} // namespace cuedmx
