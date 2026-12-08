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

#include "cuedmx/core/showfile.hpp"

#include <cmath>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <sstream>
#include <system_error>
#include <unordered_map>
#include <utility>
#include <vector>

#include "cuedmx/core/cuelist.hpp"
#include "cuedmx/core/executor.hpp"
#include "cuedmx/core/gdtf.hpp"
#include "cuedmx/core/patch_manager.hpp"
#include "cuedmx/core/preset.hpp"
#include "cuedmx/core/sub_fixture.hpp"

namespace cuedmx::core {

void ShowSettings::remap_fixture(uint32_t from, uint32_t to) {
    for (LayoutView& layout : layouts) {
        if (const auto it = layout.positions.find(from); it != layout.positions.end()) {
            const LayoutPosition position = it->second;
            layout.positions.erase(it);
            layout.positions[to] = position;
        }
        for (LayoutObject& object : layout.objects) {
            for (uint32_t& f : object.fixtures) f = f == from ? to : f;
        }
    }
    for (QuickScene& scene : quick_scenes) {
        for (QuickSceneValue& v : scene.values) v.fixture = remap_target(v.fixture, from, to);
    }
    for (FixtureGroup& group : groups) {
        for (uint32_t& f : group.fixtures) f = remap_target(f, from, to);
    }
}


namespace {

using json::Value;

// ------------------------------------------------------------------ serialización

Value attributes_to_json(const std::unordered_map<AttributeType, float>& attrs) {
    // Orden estable por atributo: el mismo show produce siempre el mismo archivo (los unordered_map no lo garantizan).
    std::vector<std::pair<AttributeType, float>> sorted(attrs.begin(), attrs.end());
    std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return static_cast<int>(a.first) < static_cast<int>(b.first); });
    Value obj = Value::object();
    for (const auto& [type, v] : sorted) obj.set(std::string(attribute_name(type)), v);
    return obj;
}

Value profile_to_json_impl(const FixtureProfile& p) {
    Value channels = Value::array();
    for (const auto& ch : p.channels) {
        Value c = Value::object();
        c.set("attribute", attribute_name(ch.attribute));
        c.set("offset", ch.offset);
        c.set("resolution", ch.resolution == Resolution::Bit16 ? 16 : 8);
        if (ch.resolution == Resolution::Bit16) c.set("fine_offset", ch.fine_offset);
        c.set("default", ch.default_value);
        c.set("highlight", ch.highlight_value);
        if (!ch.name.empty()) c.set("name", ch.name);
        if (ch.instance > 0) c.set("instance", ch.instance);
        if (!ch.slots.empty()) {
            Value slots = Value::array();
            for (const auto& slot : ch.slots) {
                Value s = Value::object();
                s.set("name", slot.name);
                s.set("from", slot.from);
                s.set("to", slot.to);
                if (slot.color != 0) s.set("color", format_color_hex(slot.color));
                slots.push_back(std::move(s));
            }
            c.set("slots", std::move(slots));
        }
        channels.push_back(std::move(c));
    }
    Value obj = Value::object();
    obj.set("manufacturer", p.manufacturer);
    obj.set("model", p.model);
    obj.set("footprint", p.footprint);
    obj.set("channels", std::move(channels));
    return obj;
}

std::string_view layout_object_kind_name_impl(LayoutObjectKind kind) noexcept {
    switch (kind) {
    case LayoutObjectKind::Label: return "label";
    case LayoutObjectKind::Rect: return "rect";
    case LayoutObjectKind::GroupButton: return "group";
    case LayoutObjectKind::PresetButton: return "preset";
    }
    return "label";
}

Value layout_objects_to_json(const std::vector<LayoutObject>& list) {
    Value objects = Value::array();
    for (const auto& o : list) {
        Value obj = Value::object();
        obj.set("kind", layout_object_kind_name_impl(o.kind));
        obj.set("text", o.text);
        obj.set("x", o.x);
        obj.set("y", o.y);
        obj.set("w", o.w);
        obj.set("h", o.h);
        obj.set("color", format_color_hex(o.color));
        if (o.kind == LayoutObjectKind::PresetButton) obj.set("preset", o.preset_id);
        if (o.kind == LayoutObjectKind::GroupButton) {
            Value ids = Value::array();
            for (const uint32_t id : o.fixtures) ids.push_back(Value(static_cast<double>(id)));
            obj.set("fixtures", std::move(ids));
        }
        objects.push_back(std::move(obj));
    }
    return objects;
}

Value layout_to_json(const LayoutView& view) {
    Value v = Value::object();
    v.set("id", view.id);
    v.set("name", view.name);
    v.set("auto_place", view.auto_place);
    if (view.camera_set) {
        Value camera = Value::object();
        camera.set("pan_x", view.pan_x);
        camera.set("pan_y", view.pan_y);
        camera.set("zoom", view.zoom);
        v.set("camera", std::move(camera));
    }
    Value positions = Value::array();
    for (const auto& [fixture, pos] : view.positions) {
        Value p = Value::object();
        p.set("fixture", fixture);
        p.set("x", pos.x);
        p.set("y", pos.y);
        positions.push_back(std::move(p));
    }
    v.set("positions", std::move(positions));
    v.set("objects", layout_objects_to_json(view.objects));
    return v;
}

Value effect_to_json(const EffectInstance& e) {
    Value o = Value::object();
    o.set("preset", fx_preset_name(e.preset));
    Value fixtures = Value::array();
    for (const uint32_t id : e.fixtures) fixtures.push_back(Value(static_cast<double>(id)));
    o.set("fixtures", std::move(fixtures));
    Value components = Value::array();
    for (std::size_t i = 0; i < e.component_count; ++i) {
        const EffectComponent& c = e.components[i];
        Value comp = Value::object();
        comp.set("attribute", attribute_name(c.attribute));
        comp.set("wave", waveform_name(c.wave));
        comp.set("harmonic", c.harmonic);
        comp.set("phase_offset", c.phase_offset_deg);
        if (c.size_scale != 1.0f) comp.set("size_scale", c.size_scale);
        components.push_back(std::move(comp));
    }
    o.set("components", std::move(components));
    o.set("speed_bpm", e.speed_bpm);
    o.set("follow_master", e.follow_master);
    if (e.speed_master != 0) o.set("speed_master", static_cast<int>(e.speed_master));
    o.set("size", e.size);
    o.set("center", e.center);
    o.set("phase_delta", e.phase_delta);
    o.set("wings", e.wings);
    o.set("pulse_width", e.pulse_width);
    if (e.groups > 0) o.set("groups", e.groups);
    o.set("direction", fx_direction_name(e.direction));
    return o;
}

Value fx_to_json(const FxEngine& fx) {
    Value root = Value::object();
    Value speed = Value::object();
    speed.set("bpm", fx.speed().bpm());
    speed.set("multiplier", fx.speed().multiplier());
    root.set("speed_master", std::move(speed));
    Value effects = Value::array();
    for (const auto& e : fx.effects()) {
        if (e.cue_owner == 0 && e.fade >= 0) effects.push_back(effect_to_json(e)); // los de los cues se regeneran al reproducirlos
    }
    root.set("effects", std::move(effects));
    return root;
}

Value custom_effects_to_json(const FxEngine& fx) {
    Value arr = Value::array();
    for (const auto& d : fx.custom_defs()) {
        Value o = Value::object();
        o.set("name", d.name);
        o.set("target_attribute", fx_target_name(d.target));
        o.set("waveform", waveform_name(d.waveform));
        o.set("speed_bpm", d.speed_bpm);
        o.set("size", d.size);
        o.set("center", d.center);
        o.set("phase_spread", d.phase_spread);
        if (d.groups > 0) o.set("groups", d.groups);
        o.set("pulse_width", d.pulse_width);
        o.set("direction", fx_direction_name(d.direction));
        arr.push_back(std::move(o));
    }
    return arr;
}

Value cues_to_json(const Cuelist& cuelist) {
    Value cues = Value::array();
    for (const auto& cue : cuelist.cues()) {
        Value values = Value::array();
        for (const auto& [fixture, attrs] : cue.values) {
            Value attr_obj = Value::object();
            for (const auto& [type, v] : attrs) {
                Value cv = Value::object();
                cv.set("value", v.raw_value);
                if (v.is_referenced) cv.set("preset", v.preset_id);
                attr_obj.set(std::string(attribute_name(type)), std::move(cv));
            }
            Value entry = Value::object();
            entry.set("fixture", fixture);
            entry.set("attributes", std::move(attr_obj));
            values.push_back(std::move(entry));
        }
        Value obj = Value::object();
        obj.set("number", cue.number);
        obj.set("name", cue.name);
        if (!cue.notes.empty()) obj.set("notes", cue.notes);
        if (!cue.cmd.empty()) obj.set("cmd", cue.cmd);
        if (!cue.prompt_text.empty()) obj.set("prompt_text", cue.prompt_text);
        obj.set("fade_in", cue.fade_in);
        obj.set("fade_out", cue.fade_out);
        obj.set("delay", cue.delay);
        obj.set("trigger", trigger_type_name(cue.trigger_type));
        if (cue.trigger_type == TriggerType::Time) obj.set("trigger_time", cue.trigger_time);
        if (cue.mib_mode != MibMode::Auto) obj.set("mib_mode", mib_mode_name(cue.mib_mode));
        if (cue.mib_fade_time) obj.set("mib_fade_time", *cue.mib_fade_time);
        obj.set("values", std::move(values));
        if (!cue.effects.empty()) {
            Value effects = Value::array();
            for (const auto& e : cue.effects) effects.push_back(effect_to_json(e));
            obj.set("effects", std::move(effects));
        }
        if (!cue.stomps.empty()) {
            Value stomps = Value::array();
            for (const auto& st : cue.stomps) {
                Value o = Value::object();
                o.set("fixture", static_cast<double>(st.target));
                o.set("scope", fx_stomp_scope_name(st.scope));
                stomps.push_back(std::move(o));
            }
            obj.set("stomps", std::move(stomps));
        }
        cues.push_back(std::move(obj));
    }
    return cues;
}

// MIB de una cuelist: solo se escribe si difiere de la configuración de fábrica.
void mib_to_json(const Cuelist& cuelist, Value& obj) {
    if (!cuelist.mib_enabled() && cuelist.mib_time() == kDefaultMibTime) return;
    Value mib = Value::object();
    mib.set("enabled", cuelist.mib_enabled());
    mib.set("time", cuelist.mib_time());
    obj.set("mib", std::move(mib));
}

// ------------------------------------------------------------------ deserialización

class Reader {
public:
    explicit Reader(std::string* error) : error_(error) {}

    bool fail(const std::string& msg) {
        if (error_) *error_ = msg;
        return false;
    }

    const Value* field(const Value& obj, std::string_view key, Value::Type type, const std::string& ctx) {
        const Value* v = obj.find(key);
        if (!v || v->type() != type) {
            fail(ctx + ": campo '" + std::string(key) + "' ausente o de tipo incorrecto");
            return nullptr;
        }
        return v;
    }

    bool number(const Value& obj, std::string_view key, double& out, const std::string& ctx) {
        const Value* v = field(obj, key, Value::Type::Number, ctx);
        if (!v) return false;
        out = v->as_number();
        return true;
    }

    template <typename T>
    bool integer(const Value& obj, std::string_view key, T& out, double min, double max, const std::string& ctx) {
        double d = 0.0;
        if (!number(obj, key, d, ctx)) return false;
        if (d != std::trunc(d) || d < min || d > max) {
            return fail(ctx + ": '" + std::string(key) + "' fuera de rango");
        }
        out = static_cast<T>(d);
        return true;
    }

    bool real(const Value& obj, std::string_view key, float& out, const std::string& ctx, float fallback,
              bool required = false) {
        const Value* v = obj.find(key);
        if (!v) {
            if (required) return fail(ctx + ": falta '" + std::string(key) + "'");
            out = fallback;
            return true;
        }
        if (!v->is_number()) return fail(ctx + ": '" + std::string(key) + "' no es numérico");
        out = static_cast<float>(v->as_number());
        return true;
    }

    bool string(const Value& obj, std::string_view key, std::string& out, const std::string& ctx) {
        const Value* v = obj.find(key);
        if (!v) return true; // opcional
        if (!v->is_string()) return fail(ctx + ": '" + std::string(key) + "' no es texto");
        out = v->as_string();
        return true;
    }

    bool attribute(std::string_view name, AttributeType& out, const std::string& ctx) {
        const auto t = attribute_from_name(name);
        if (!t) return fail(ctx + ": atributo desconocido '" + std::string(name) + "'");
        out = *t;
        return true;
    }

private:
    std::string* error_;
};

bool read_profile(Reader& r, const Value& obj, std::shared_ptr<const FixtureProfile>& out, const std::string& ctx) {
    if (!obj.is_object()) return r.fail(ctx + ": no es un objeto");
    FixtureProfile p;
    if (!r.string(obj, "manufacturer", p.manufacturer, ctx) || !r.string(obj, "model", p.model, ctx)) return false;
    if (!r.integer(obj, "footprint", p.footprint, 1, 512, ctx)) return false;
    const Value* channels = r.field(obj, "channels", Value::Type::Array, ctx);
    if (!channels) return false;
    for (std::size_t i = 0; i < channels->as_array().size(); ++i) {
        const Value& c = channels->as_array()[i];
        const std::string cctx = ctx + ".channels[" + std::to_string(i) + "]";
        if (!c.is_object()) return r.fail(cctx + ": no es un objeto");
        const Value* attr = r.field(c, "attribute", Value::Type::String, cctx);
        ChannelDefinition ch{.attribute = AttributeType::Dimmer};
        int resolution = 8;
        if (!attr || !r.attribute(attr->as_string(), ch.attribute, cctx)) return false;
        if (!r.integer(c, "offset", ch.offset, 0, p.footprint - 1, cctx)) return false;
        if (c.find("resolution") && !r.integer(c, "resolution", resolution, 8, 16, cctx)) return false;
        if (resolution != 8 && resolution != 16) return r.fail(cctx + ": resolución debe ser 8 o 16");
        ch.resolution = resolution == 16 ? Resolution::Bit16 : Resolution::Bit8;
        ch.fine_offset = static_cast<uint16_t>(ch.offset + 1);
        if (c.find("fine_offset") && !r.integer(c, "fine_offset", ch.fine_offset, 0, p.footprint - 1, cctx)) {
            return false;
        }
        if (!r.real(c, "default", ch.default_value, cctx, 0.0f) || !r.real(c, "highlight", ch.highlight_value, cctx, 1.0f)) {
            return false;
        }
        if (c.find("name") && !r.string(c, "name", ch.name, cctx)) return false;
        if (c.find("instance") && !r.integer(c, "instance", ch.instance, 0, kMaxInstances, cctx)) return false; // perfiles anteriores: Master
        // Tramos con nombre (opcional; perfiles anteriores no los tienen).
        if (const Value* slots = c.find("slots")) {
            if (!slots->is_array()) return r.fail(cctx + ": 'slots' debe ser un array");
            for (std::size_t j = 0; j < slots->as_array().size(); ++j) {
                const Value& s = slots->as_array()[j];
                const std::string sctx = cctx + ".slots[" + std::to_string(j) + "]";
                ChannelSlot slot;
                if (!s.is_object() || !r.string(s, "name", slot.name, sctx) || !r.real(s, "from", slot.from, sctx, 0.0f) ||
                    !r.real(s, "to", slot.to, sctx, slot.from)) {
                    return r.fail(sctx + ": tramo inválido");
                }
                if (!(slot.from >= 0.0f && slot.from <= slot.to && slot.to <= 1.0f)) return r.fail(sctx + ": rango fuera de 0..1");
                if (const Value* color = s.find("color")) {
                    const auto parsed = color->is_string() ? parse_color_hex(color->as_string()) : std::nullopt;
                    if (!parsed) return r.fail(sctx + ": 'color' debe ser \"#RRGGBBAA\"");
                    slot.color = *parsed;
                }
                ch.slots.push_back(std::move(slot));
            }
        }
        p.channels.push_back(std::move(ch));
    }
    if (const auto errors = validate_profile(p); !errors.empty()) return r.fail(ctx + ": " + errors.front());
    out = std::make_shared<const FixtureProfile>(std::move(p));
    return true;
}

bool layout_sane(float v) { return std::isfinite(v) && std::fabs(v) <= kLayoutObjectLimit; }

bool read_layout_objects(Reader& r, const Value& arr, std::vector<LayoutObject>& out, const std::string& ctx_root) {
    if (!arr.is_array()) return r.fail(ctx_root + ": debe ser un array");
    if (arr.as_array().size() > kMaxLayoutObjects) return r.fail(ctx_root + ": demasiados objetos");
    for (std::size_t i = 0; i < arr.as_array().size(); ++i) {
        const Value& o = arr.as_array()[i];
        const std::string ctx = ctx_root + "[" + std::to_string(i) + "]";
        LayoutObject obj;
        std::string kind;
        if (!o.is_object() || !r.string(o, "kind", kind, ctx) || !layout_object_kind_from_name(kind, obj.kind) ||
            !r.string(o, "text", obj.text, ctx) || !r.real(o, "x", obj.x, ctx, 0.5f) || !r.real(o, "y", obj.y, ctx, 0.5f) ||
            !r.real(o, "w", obj.w, ctx, 0.15f) || !r.real(o, "h", obj.h, ctx, 0.08f)) {
            return r.fail(ctx + ": objeto inválido");
        }
        if (!layout_sane(obj.x) || !layout_sane(obj.y) || !(obj.w >= 0.0f && obj.w <= kLayoutObjectLimit) || !(obj.h >= 0.0f && obj.h <= kLayoutObjectLimit)) {
            return r.fail(ctx + ": posición o tamaño fuera de rango");
        }
        if (const Value* color = o.find("color")) {
            const auto parsed = color->is_string() ? parse_color_hex(color->as_string()) : std::nullopt;
            if (!parsed) return r.fail(ctx + ": 'color' debe ser \"#RRGGBBAA\"");
            obj.color = *parsed;
        }
        if (obj.kind == LayoutObjectKind::PresetButton && !r.integer(o, "preset", obj.preset_id, 0, 4294967295.0, ctx)) return false;
        if (obj.kind == LayoutObjectKind::GroupButton) {
            const Value* ids = o.find("fixtures");
            if (!ids || !ids->is_array()) return r.fail(ctx + ": 'fixtures' debe ser un array");
            for (const Value& id : ids->as_array()) {
                if (!id.is_number() || id.as_number() < 0 || id.as_number() > 4294967295.0) return r.fail(ctx + ": fixture inválido");
                obj.fixtures.push_back(static_cast<uint32_t>(id.as_number()));
            }
        }
        out.push_back(std::move(obj));
    }
    return true;
}

bool read_layout(Reader& r, const Value& v, LayoutView& out, const std::string& ctx) {
    if (!v.is_object()) return r.fail(ctx + ": no es un objeto");
    if (!r.integer(v, "id", out.id, 1, 4294967295.0, ctx) || !r.string(v, "name", out.name, ctx)) return r.fail(ctx + ": layout inválido");
    if (const Value* auto_place = v.find("auto_place")) out.auto_place = auto_place->as_bool();
    if (const Value* camera = v.find("camera")) {
        if (!camera->is_object() || !r.real(*camera, "pan_x", out.pan_x, ctx, 0.0f) || !r.real(*camera, "pan_y", out.pan_y, ctx, 0.0f) ||
            !r.real(*camera, "zoom", out.zoom, ctx, 1.0f) || !layout_sane(out.pan_x) || !layout_sane(out.pan_y) || !(out.zoom > 0.0f && out.zoom <= 100.0f)) {
            return r.fail(ctx + ": cámara inválida");
        }
        out.camera_set = true;
    }
    if (const Value* positions = v.find("positions")) {
        if (!positions->is_array() || positions->as_array().size() > kMaxLayoutPositions) return r.fail(ctx + ": 'positions' inválido");
        for (std::size_t i = 0; i < positions->as_array().size(); ++i) {
            const Value& p = positions->as_array()[i];
            const std::string pctx = ctx + ".positions[" + std::to_string(i) + "]";
            uint32_t fixture = 0;
            LayoutPosition pos;
            if (!p.is_object() || !r.integer(p, "fixture", fixture, 0, 4294967295.0, pctx) || !r.real(p, "x", pos.x, pctx, 0.5f) ||
                !r.real(p, "y", pos.y, pctx, 0.5f) || !layout_sane(pos.x) || !layout_sane(pos.y)) {
                return r.fail(pctx + ": posición inválida");
            }
            out.positions[fixture] = pos;
        }
    }
    if (const Value* objects = v.find("objects"); objects && !read_layout_objects(r, *objects, out.objects, ctx + ".objects")) return false;
    return true;
}

// Un efecto serializado (sin validar límites: add_effect los normaliza).
bool read_effect(Reader& r, const Value& e, EffectInstance& inst, const std::string& ectx) {
    if (!e.is_object()) return r.fail(ectx + ": no es un objeto");
    std::string text;
    if (!r.string(e, "preset", text, ectx) || (!text.empty() && !fx_preset_from_name(text, inst.preset))) {
        return r.fail(ectx + ": preset desconocido");
    }
    const Value* fixtures = r.field(e, "fixtures", Value::Type::Array, ectx);
    const Value* components = r.field(e, "components", Value::Type::Array, ectx);
    if (!fixtures || !components) return false;
    for (const Value& f : fixtures->as_array()) {
        if (!f.is_number() || f.as_number() < 0 || f.as_number() > 4294967295.0) return r.fail(ectx + ": fixture inválido");
        inst.fixtures.push_back(static_cast<uint32_t>(f.as_number()));
    }
    if (components->as_array().empty() || components->as_array().size() > static_cast<std::size_t>(kFxMaxComponents)) {
        return r.fail(ectx + ": número de componentes inválido");
    }
    for (const Value& c : components->as_array()) {
        EffectComponent comp;
        std::string attr, wave;
        if (!c.is_object() || !r.string(c, "attribute", attr, ectx) || !r.attribute(attr, comp.attribute, ectx) ||
            !r.string(c, "wave", wave, ectx) || !waveform_from_name(wave, comp.wave) ||
            !r.real(c, "harmonic", comp.harmonic, ectx, 1.0f) || !r.real(c, "phase_offset", comp.phase_offset_deg, ectx, 0.0f) ||
            !r.real(c, "size_scale", comp.size_scale, ectx, 1.0f)) { // shows anteriores: 1.0
            return r.fail(ectx + ": componente inválido");
        }
        inst.components[inst.component_count++] = comp;
    }
    float wings = 1.0f, groups = 0.0f;
    if (!r.real(e, "speed_bpm", inst.speed_bpm, ectx, 60.0f) || !r.real(e, "size", inst.size, ectx, 0.4f) ||
        !r.real(e, "center", inst.center, ectx, 0.5f) || !r.real(e, "phase_delta", inst.phase_delta, ectx, 0.0f) ||
        !r.real(e, "wings", wings, ectx, 1.0f) || !r.real(e, "duty", inst.pulse_width, ectx, 0.5f) || // "duty": shows anteriores
        !r.real(e, "pulse_width", inst.pulse_width, ectx, inst.pulse_width) || !r.real(e, "groups", groups, ectx, 0.0f)) {
        return false;
    }
    inst.wings = static_cast<int>(wings);
    inst.groups = static_cast<int>(groups);
    if (const Value* follow = e.find("follow_master")) inst.follow_master = follow->as_bool(true);
    if (const Value* sm = e.find("speed_master"); sm && sm->is_number()) {
        inst.speed_master = static_cast<uint8_t>(std::clamp(static_cast<int>(sm->as_number()), 0, static_cast<int>(FxEngine::kSpeedMasterCount) - 1));
    }
    std::string direction;
    if (!r.string(e, "direction", direction, ectx) || (!direction.empty() && !fx_direction_from_name(direction, inst.direction))) {
        return r.fail(ectx + ": dirección desconocida");
    }
    return true;
}

// Efectos activos (FX Engine). Valida todo antes de tocar `out`.
bool read_fx(Reader& r, const Value& obj, FxEngine& out, const std::string& ctx) {
    if (!obj.is_object()) return r.fail(ctx + ": no es un objeto");
    FxEngine fx;
    if (const Value* speed = obj.find("speed_master")) {
        float bpm = fx.speed().bpm(), multiplier = 1.0f;
        if (!speed->is_object() || !r.real(*speed, "bpm", bpm, ctx + ".speed_master", bpm) ||
            !r.real(*speed, "multiplier", multiplier, ctx + ".speed_master", 1.0f)) {
            return r.fail(ctx + ": speed_master inválido");
        }
        fx.speed().set_bpm(bpm);
        fx.speed().set_multiplier(multiplier);
    }
    const Value* effects = r.field(obj, "effects", Value::Type::Array, ctx);
    if (!effects) return false;
    for (std::size_t i = 0; i < effects->as_array().size(); ++i) {
        const std::string ectx = ctx + ".effects[" + std::to_string(i) + "]";
        EffectInstance inst;
        if (!read_effect(r, effects->as_array()[i], inst, ectx)) return false;
        if (fx.add_effect(std::move(inst)) == 0) return r.fail(ectx + ": efecto inválido o demasiados efectos");
    }
    out = std::move(fx);
    return true;
}

// Pool de efectos de usuario. Valida todo antes de tocar `out`.
bool read_custom_effects(Reader& r, const Value& arr, FxEngine& out, const std::string& ctx) {
    if (!arr.is_array()) return r.fail(ctx + ": no es una lista");
    for (std::size_t i = 0; i < arr.as_array().size(); ++i) {
        const Value& e = arr.as_array()[i];
        const std::string ectx = ctx + "[" + std::to_string(i) + "]";
        CustomEffectDef def;
        std::string target, wave;
        if (!e.is_object() || !r.string(e, "name", def.name, ectx) || !r.string(e, "target_attribute", target, ectx) ||
            !fx_target_from_name(target, def.target) || !r.string(e, "waveform", wave, ectx) || !waveform_from_name(wave, def.waveform) ||
            !r.real(e, "speed_bpm", def.speed_bpm, ectx, 60.0f) || !r.real(e, "size", def.size, ectx, 0.4f) ||
            !r.real(e, "center", def.center, ectx, 0.5f) || !r.real(e, "phase_spread", def.phase_spread, ectx, 0.0f)) {
            return r.fail(ectx + ": efecto de usuario inválido");
        }
        float groups = 0.0f;
        std::string direction = std::string(fx_direction_name(def.direction));
        if (!r.real(e, "groups", groups, ectx, 0.0f) || !r.real(e, "pulse_width", def.pulse_width, ectx, 0.5f) ||
            !r.string(e, "direction", direction, ectx) || !fx_direction_from_name(direction, def.direction)) {
            return r.fail(ectx + ": efecto de usuario inválido");
        }
        def.groups = static_cast<int>(groups);
        if (out.add_custom_def(std::move(def)) == 0) return r.fail(ectx + ": nombre vacío / repetido o pool lleno");
    }
    return true;
}

// [{"fixture": id, "attributes": {...}}] -> callback(fixture, attributo, valor JSON)
template <typename Fn>
bool read_value_table(Reader& r, const Value& arr, const std::string& ctx, Fn&& fn) {
    if (!arr.is_array()) return r.fail(ctx + ": 'values' debe ser un array");
    for (std::size_t i = 0; i < arr.as_array().size(); ++i) {
        const Value& entry = arr.as_array()[i];
        const std::string ectx = ctx + ".values[" + std::to_string(i) + "]";
        if (!entry.is_object()) return r.fail(ectx + ": no es un objeto");
        uint32_t fixture = 0;
        if (!r.integer(entry, "fixture", fixture, 0, 4294967295.0, ectx)) return false;
        const Value* attrs = r.field(entry, "attributes", Value::Type::Object, ectx);
        if (!attrs) return false;
        for (const auto& [name, v] : attrs->as_object()) {
            AttributeType type{};
            if (!r.attribute(name, type, ectx) || !fn(fixture, type, v, ectx + "." + name)) return false;
        }
    }
    return true;
}

// Lee un array de cues validados hacia `out`.
bool read_cues(Reader& r, const Value& cue_arr_value, Cuelist& out, const std::string& where) {
    const Value* cue_arr = &cue_arr_value;
    for (std::size_t i = 0; i < cue_arr->as_array().size(); ++i) {
        const Value& c = cue_arr->as_array()[i];
        const std::string ctx = where + "[" + std::to_string(i) + "]";
        if (!c.is_object()) return r.fail(ctx + ": no es un objeto");
        Cue cue;
        if (!r.real(c, "number", cue.number, ctx, 0.0f, true) || !r.string(c, "name", cue.name, ctx) ||
            !r.string(c, "notes", cue.notes, ctx) || !r.string(c, "cmd", cue.cmd, ctx) || !r.string(c, "prompt_text", cue.prompt_text, ctx) || !r.real(c, "fade_in", cue.fade_in, ctx, 0.0f) || !r.real(c, "fade_out", cue.fade_out, ctx, 0.0f) ||
            !r.real(c, "delay", cue.delay, ctx, 0.0f)) {
            return false;
        }
        if (cue.cmd.size() > kMaxCueCmdLength) return r.fail(ctx + ": cmd demasiado largo");
        if (cue.fade_in < 0.0f || cue.fade_out < 0.0f || cue.delay < 0.0f) return r.fail(ctx + ": tiempo negativo");
        std::string trigger = "Go";
        if (!r.string(c, "trigger", trigger, ctx) || !r.real(c, "trigger_time", cue.trigger_time, ctx, 0.0f)) return false;
        const auto trigger_type = trigger_type_from_name(trigger);
        if (!trigger_type || cue.trigger_time < 0.0f) return r.fail(ctx + ": trigger inválido '" + trigger + "'");
        cue.trigger_type = *trigger_type;
        std::string mib_mode = mib_mode_name(MibMode::Auto);
        if (!r.string(c, "mib_mode", mib_mode, ctx)) return false;
        const auto parsed_mib = mib_mode_from_name(mib_mode);
        if (!parsed_mib) return r.fail(ctx + ": mib_mode inválido '" + mib_mode + "'");
        cue.mib_mode = *parsed_mib;
        if (c.find("mib_fade_time")) {
            float t = 0.0f;
            if (!r.real(c, "mib_fade_time", t, ctx, 0.0f)) return false;
            if (t < 0.0f) return r.fail(ctx + ": mib_fade_time negativo");
            cue.mib_fade_time = t;
        }
        const Value* values = r.field(c, "values", Value::Type::Array, ctx);
        if (!values) return false;
        const bool ok = read_value_table(r, *values, ctx, [&](uint32_t fixture, AttributeType t, const Value& v,
                                                              const std::string& vctx) {
            if (!v.is_object()) return r.fail(vctx + ": se esperaba {\"value\", \"preset\"?}");
            CueChannelValue cv;
            if (!r.real(v, "value", cv.raw_value, vctx, 0.0f, true)) return false;
            if (v.find("preset")) {
                if (!r.integer(v, "preset", cv.preset_id, 1, 4294967295.0, vctx)) return false;
                cv.is_referenced = true;
            }
            cue.values[fixture][t] = cv;
            return true;
        });
        if (!ok) return false;
        if (const Value* effects = c.find("effects")) {
            if (!effects->is_array()) return r.fail(ctx + ": 'effects' debe ser un array");
            for (std::size_t k = 0; k < effects->as_array().size(); ++k) {
                const std::string ectx = ctx + ".effects[" + std::to_string(k) + "]";
                EffectInstance inst;
                if (!read_effect(r, effects->as_array()[k], inst, ectx)) return false;
                FxEngine scratch; // normaliza rangos como al crear un efecto en vivo
                if (scratch.add_effect(std::move(inst)) == 0) return r.fail(ectx + ": efecto inválido");
                cue.effects.push_back(scratch.effects().front());
                cue.effects.back().id = 0;
            }
        }
        if (const Value* stomps = c.find("stomps")) {
            if (!stomps->is_array()) return r.fail(ctx + ": 'stomps' debe ser un array");
            for (std::size_t k = 0; k < stomps->as_array().size(); ++k) {
                const Value& st = stomps->as_array()[k];
                const std::string sctx = ctx + ".stomps[" + std::to_string(k) + "]";
                StompCommand cmd;
                std::string scope;
                if (!st.is_object() || !r.integer(st, "fixture", cmd.target, 0, 4294967295.0, sctx) ||
                    !r.string(st, "scope", scope, sctx) || !fx_stomp_scope_from_name(scope, cmd.scope)) {
                    return r.fail(sctx + ": stomp inválido");
                }
                cue.stomps.push_back(cmd);
            }
        }
        if (out.find(cue.number)) return r.fail(ctx + ": número de cue duplicado");
        if (!out.insert_cue(std::move(cue))) return r.fail(ctx + ": número de cue inválido");
    }
    return true;
}

// "mib": {"enabled", "time"} opcional (shows anteriores: desactivado).
bool read_mib(Reader& r, const Value& obj, Cuelist& out, const std::string& where) {
    const Value* mib = obj.find("mib");
    if (!mib) return true;
    const std::string ctx = where + ".mib";
    if (!mib->is_object()) return r.fail(ctx + ": debe ser un objeto");
    float time = kDefaultMibTime;
    if (!r.real(*mib, "time", time, ctx, kDefaultMibTime)) return false;
    if (time < 0.0f) return r.fail(ctx + ": tiempo negativo");
    const Value* enabled = mib->find("enabled");
    out.set_mib(enabled && enabled->as_bool(), time);
    return true;
}

bool read_nodes(Reader& r, const Value& arr, std::vector<net::ArtNetNode>& out, const std::string& where) {
    if (!arr.is_array()) return r.fail(where + ": debe ser un array");
    std::vector<net::ArtNetNode> nodes;
    for (std::size_t i = 0; i < arr.as_array().size(); ++i) {
        const Value& n = arr.as_array()[i];
        const std::string ctx = where + "[" + std::to_string(i) + "]";
        if (!n.is_object()) return r.fail(ctx + ": no es un objeto");
        net::ArtNetNode node;
        if (!r.string(n, "name", node.name, ctx) || !r.field(n, "ip", Value::Type::String, ctx)) return false;
        node.ip = n.find("ip")->as_string();
        if (n.find("port") && !r.integer(n, "port", node.port, 1, 65535, ctx)) return false;
        if (const Value* universes = n.find("universes")) {
            if (!universes->is_array()) return r.fail(ctx + ": 'universes' debe ser un array");
            for (const Value& u : universes->as_array()) {
                const double d = u.as_number(-1.0);
                if (!u.is_number() || d != std::trunc(d) || d < 0 || d >= static_cast<double>(net::kArtNetRoutedUniverses)) {
                    return r.fail(ctx + ": universo fuera de rango");
                }
                node.universes.push_back(static_cast<uint16_t>(d));
            }
        }
        if (const Value* enabled = n.find("enabled")) node.enabled = enabled->as_bool(true);
        nodes.push_back(std::move(node));
    }
    out = std::move(nodes);
    return true;
}

} // namespace

Value nodes_to_json(const std::vector<net::ArtNetNode>& nodes) {
    Value arr = Value::array();
    for (const auto& n : nodes) {
        Value universes = Value::array();
        for (const uint16_t u : n.universes) universes.push_back(u);
        Value obj = Value::object();
        obj.set("name", n.name);
        obj.set("ip", n.ip);
        obj.set("port", n.port);
        obj.set("universes", std::move(universes));
        obj.set("enabled", n.enabled);
        arr.push_back(std::move(obj));
    }
    return arr;
}

bool nodes_from_json(const Value& value, std::vector<net::ArtNetNode>& out, std::string* error) {
    Reader r(error);
    return read_nodes(r, value, out, "nodes");
}

std::string_view layout_object_kind_name(LayoutObjectKind kind) noexcept { return layout_object_kind_name_impl(kind); }

bool layout_object_kind_from_name(std::string_view name, LayoutObjectKind& out) noexcept {
    for (const auto kind : {LayoutObjectKind::Label, LayoutObjectKind::Rect, LayoutObjectKind::GroupButton, LayoutObjectKind::PresetButton}) {
        if (layout_object_kind_name_impl(kind) == name) {
            out = kind;
            return true;
        }
    }
    return false;
}

Value profile_to_json(const FixtureProfile& profile) { return profile_to_json_impl(profile); }

bool profile_from_json(const Value& value, FixtureProfile& out, std::string* error) {
    Reader r(error);
    std::shared_ptr<const FixtureProfile> parsed;
    if (!read_profile(r, value, parsed, "perfil")) return false;
    out = *parsed;
    return true;
}

namespace {

bool write_atomic(const std::string& path, const std::string& content, std::string* error) {
    const std::string tmp = path + ".tmp";
    if (const auto parent = std::filesystem::path(path).parent_path(); !parent.empty()) {
        std::error_code ec;
        std::filesystem::create_directories(parent, ec); // p. ej. shows/ en el primer guardado
    }
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) {
            if (error) *error = "no se pudo abrir '" + tmp + "' para escritura";
            return false;
        }
        out << content << '\n';
        if (!out.flush()) {
            if (error) *error = "error de escritura en '" + tmp + "'";
            return false;
        }
    }
    std::error_code ec;
    std::filesystem::rename(tmp, path, ec);
    if (ec) {
        std::filesystem::remove(tmp, ec);
        if (error) *error = "no se pudo renombrar a '" + path + "'";
        return false;
    }
    return true;
}

std::optional<Value> read_json_file_impl(const std::string& path, std::string* error) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        if (error) *error = "no se pudo abrir '" + path + "'";
        return std::nullopt;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    std::string parse_error;
    auto root = json::parse(ss.str(), &parse_error);
    if (!root && error) *error = "JSON inválido: " + parse_error;
    return root;
}

} // namespace

bool write_json_file(const std::string& path, const Value& root, std::string* error) {
    return write_atomic(path, root.dump(2), error);
}

std::optional<Value> read_json_file(const std::string& path, std::string* error) { return read_json_file_impl(path, error); }

bool save_profile_to_file(const std::string& path, const FixtureProfile& profile, std::string* error) {
    if (const auto errors = validate_profile(profile); !errors.empty()) {
        if (error) *error = "perfil inválido: " + errors.front();
        return false;
    }
    Value root = Value::object();
    root.set("format", "candileja-fixture");
    root.set("version", kShowfileVersion);
    root.set("profile", profile_to_json(profile));
    return write_atomic(path, root.dump(2), error);
}

bool load_profile_from_file(const std::string& path, FixtureProfile& out, std::string* error) {
    const auto root = read_json_file_impl(path, error);
    if (!root) return false;
    const Value* format = root->find("format");
    const Value* profile = root->find("profile");
    if (!format || format->as_string() != "candileja-fixture" || !profile) {
        if (error) *error = "no es un perfil de fixture de CueDMX";
        return false;
    }
    return profile_from_json(*profile, out, error);
}

std::vector<LibraryEntry> scan_fixture_library(const std::string& dir, std::vector<std::string>* errors) {
    namespace fs = std::filesystem;
    // Un perfil con el mismo nombre base en varios formatos se lee una sola vez: .cdjf > .candileja-fixture.json > .json.
    struct Candidate {
        std::string path;
        int rank; // 0 = .cdjf, 1 = legado, 2 = .json suelto, 3 = .gdtf
    };
    std::vector<Candidate> files;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(dir, ec)) {
        const std::string name = entry.path().filename().string();
        if (!entry.is_regular_file(ec)) continue;
        int rank = -1;
        if (name.ends_with(kFixtureProfileExtension)) rank = 0;
        else if (name.ends_with(kLegacyFixtureProfileExtension)) rank = 1;
        else if (entry.path().extension() == ".json") rank = 2;
        else if (entry.path().extension() == ".gdtf") rank = 3;
        if (rank >= 0) files.push_back({entry.path().string(), rank});
    }
    const auto base_of = [](const std::string& path) {
        std::string name = fs::path(path).filename().string();
        for (const std::string_view ext : {kFixtureProfileExtension, kLegacyFixtureProfileExtension, std::string_view(".json")}) {
            if (name.ends_with(ext)) return name.substr(0, name.size() - ext.size());
        }
        return name;
    };
    std::sort(files.begin(), files.end(), [&](const Candidate& a, const Candidate& b) {
        const std::string ba = base_of(a.path), bb = base_of(b.path);
        return ba != bb ? ba < bb : a.rank < b.rank;
    });
    std::vector<LibraryEntry> out;
    std::string last_base;
    bool last_loaded = false;
    for (const auto& [file, rank] : files) {
        std::string error;
        if (rank == 3) {
            gdtf::Import imported;
            if (!gdtf::import_file(file, imported, &error)) {
                if (errors) errors->push_back(file + ": " + error);
                continue;
            }
            for (auto& mode : imported.modes) {
                if (!validate_profile(mode.profile).empty()) continue;
                out.push_back({file, profile_display_name(mode.profile, true), std::move(mode.profile)});
            }
            continue;
        }
        const std::string base = base_of(file);
        if (base == last_base && last_loaded) continue; // ya cargado en un formato prioritario
        last_base = base;
        last_loaded = false;
        FixtureProfile profile;
        if (!load_profile_from_file(file, profile, &error)) {
            // Un .json suelto ajeno a CueDMX no es un error de la librería.
            if (rank != 2 && errors) errors->push_back(file + ": " + error);
            continue;
        }
        last_loaded = true;
        out.push_back({file, profile_display_name(profile, true), std::move(profile)});
    }
    return out;
}

bool save_network_defaults(const std::string& path, const std::vector<net::ArtNetNode>& nodes, std::string* error) {
    Value root = Value::object();
    root.set("format", "candileja-network");
    root.set("version", kShowfileVersion);
    root.set("nodes", nodes_to_json(nodes));
    return write_atomic(path, root.dump(2), error);
}

bool load_network_defaults(const std::string& path, std::vector<net::ArtNetNode>& out, std::string* error) {
    const auto root = read_json_file_impl(path, error);
    if (!root) return false;
    const Value* format = root->find("format");
    const Value* nodes = root->find("nodes");
    if (!format || format->as_string() != "candileja-network" || !nodes) {
        if (error) *error = "no es una configuración de red de CueDMX";
        return false;
    }
    return nodes_from_json(*nodes, out, error);
}

bool is_valid_pin(std::string_view pin, std::size_t max_digits) noexcept {
    return pin.size() >= 4 && pin.size() <= max_digits &&
           std::all_of(pin.begin(), pin.end(), [](char c) { return c >= '0' && c <= '9'; });
}

uint32_t link_quick_scene(QuickScene& scene, PresetManager& presets) {
    Preset preset{.id = scene.preset_id != 0 ? scene.preset_id : presets.next_free_id(), .name = scene.name,
                  .type = PresetType::All};
    for (auto& v : scene.values) {
        preset.values[v.fixture][v.type] = v.value;
        v.preset_id = preset.id;
    }
    scene.preset_id = preset.id;
    presets.store_or_update(std::move(preset));
    return scene.preset_id;
}

bool change_pro_pin(ShowSettings& settings, std::string_view current, std::string_view new_pin, std::string_view confirm,
                    std::string* error) {
    auto fail = [&](const char* msg) {
        if (error) *error = msg;
        return false;
    };
    if (current != settings.pro_pin) return fail("El PIN actual no es correcto");
    if (!is_valid_pin(new_pin)) return fail("El nuevo PIN debe tener entre 4 y 6 dígitos");
    if (new_pin != confirm) return fail("Los PIN nuevos no coinciden");
    settings.pro_pin = std::string(new_pin);
    return true;
}

std::string showfile_path(std::string_view name) {
    if (const auto slash = name.find_last_of("/\\:"); slash != std::string_view::npos) name.remove_prefix(slash + 1);
    std::string file(name.empty() || name == "." || name == ".." ? std::string_view("show") : name);
    if (!file.ends_with(".json")) file += kShowfileExtension;
    return std::string(kShowsDir) + '/' + file;
}

std::string show_display_name(std::string_view file) {
    if (const auto slash = file.find_last_of("/\\:"); slash != std::string_view::npos) file.remove_prefix(slash + 1);
    for (const std::string_view ext : {kShowfileExtension, std::string_view(".json")}) {
        if (file.ends_with(ext)) {
            file.remove_suffix(ext.size());
            break;
        }
    }
    return std::string(file);
}

std::vector<ShowFileInfo> list_shows() {
    namespace fs = std::filesystem;
    std::vector<ShowFileInfo> shows;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(fs::path(kShowsDir), ec)) {
        if (!entry.is_regular_file(ec) || entry.path().extension() != ".json") continue;
        ShowFileInfo info;
        info.file = entry.path().filename().string();
        info.name = show_display_name(info.file);
        info.size = entry.file_size(ec);
        // file_clock -> system_clock por diferencia con "ahora" (clock_cast no está en todas las libstdc++).
        const auto age = fs::file_time_type::clock::now() - entry.last_write_time(ec);
        info.modified = std::chrono::system_clock::to_time_t(
            std::chrono::system_clock::now() - std::chrono::duration_cast<std::chrono::system_clock::duration>(age));
        shows.push_back(std::move(info));
    }
    std::sort(shows.begin(), shows.end(), [](const auto& a, const auto& b) { return a.modified > b.modified; });
    return shows;
}

Value serialize_show(const PatchManager& patch, const PresetManager& presets, const Cuelist& cuelist,
                     const ShowExtras& extras) {
    // Perfiles deduplicados por instancia compartida.
    std::unordered_map<const FixtureProfile*, std::size_t> profile_index;
    Value profiles = Value::array();
    Value fixtures = Value::array();
    for (const auto& f : patch.fixtures()) {
        auto [it, inserted] = profile_index.try_emplace(f.profile.get(), profile_index.size());
        if (inserted) profiles.push_back(profile_to_json_impl(*f.profile));
        Value obj = Value::object();
        obj.set("id", f.id);
        obj.set("name", f.name);
        obj.set("profile", it->second);
        obj.set("universe", f.universe);
        obj.set("dmx_address", f.dmx_address);
        if (f.layout_color != 0) obj.set("layout_color", format_color_hex(f.layout_color));
        fixtures.push_back(std::move(obj));
    }

    Value preset_arr = Value::array();
    for (const auto& [id, p] : presets.presets()) {
        Value values = Value::array();
        std::vector<uint32_t> fixture_ids;
        fixture_ids.reserve(p.values.size());
        for (const auto& kv : p.values) fixture_ids.push_back(kv.first);
        std::sort(fixture_ids.begin(), fixture_ids.end());
        for (const uint32_t fixture : fixture_ids) {
            Value entry = Value::object();
            entry.set("fixture", fixture);
            entry.set("attributes", attributes_to_json(p.values.at(fixture)));
            values.push_back(std::move(entry));
        }
        Value obj = Value::object();
        obj.set("id", id);
        obj.set("name", p.name);
        obj.set("type", preset_type_name(p.type));
        if (p.color != 0) obj.set("color", format_color_hex(p.color));
        obj.set("values", std::move(values));
        preset_arr.push_back(std::move(obj));
    }

    Value root = Value::object();
    root.set("format", "candileja-show");
    root.set("version", kShowfileVersion);
    root.set("profiles", std::move(profiles));
    root.set("fixtures", std::move(fixtures));
    root.set("presets", std::move(preset_arr));
    Value cl = Value::object();
    cl.set("cues", cues_to_json(cuelist));
    mib_to_json(cuelist, cl);
    root.set("cuelist", std::move(cl));

    if (extras.executors) {
        Value execs = Value::array();
        const ExecutorPool& pool = *extras.executors;
        for (const int exec : pool.ids()) {
            // Solo el principal y los ejecutores con contenido o configuración distinta de la de fábrica.
            const bool customized = exec == 1 || !pool.cuelist(exec)->cues().empty() ||
                                    pool.name(exec) != ExecutorPool::default_name(exec) || pool.level(exec) != 1.0f ||
                                    pool.button_mode(exec) != ButtonMode::Toggle || pool.uses_exec_time(exec) ||
                                    !pool.tracking(exec) || pool.cuelist(exec)->mib_enabled() || pool.color(exec) != kNoExecutorColor ||
                                    pool.fx(exec) != nullptr || pool.dimmer_mix_mode(exec) != DimmerMixMode::HTP ||
                                    pool.auto_off_on_overwritten(exec) || pool.button_target(exec) != ButtonTarget::Cuelist ||
                                    pool.mode(exec) != ExecutorMode::Playback || pool.get_speed_master_link(exec) != 0;
            if (!customized) continue;
            Value e = Value::object();
            e.set("executor", exec);
            e.set("name", pool.name(exec));
            e.set("level", pool.level(exec));
            e.set("button_mode", button_mode_name(pool.button_mode(exec)));
            e.set("exec_time", pool.uses_exec_time(exec));
            if (!pool.tracking(exec)) e.set("tracking", false);
            if (pool.dimmer_mix_mode(exec) != DimmerMixMode::HTP) e.set("dimmer_mix_mode", dimmer_mix_mode_name(pool.dimmer_mix_mode(exec)));
            if (pool.auto_off_on_overwritten(exec)) e.set("auto_off_on_overwritten", true);
            if (pool.mode(exec) != ExecutorMode::Playback) e.set("mode", executor_mode_name(pool.mode(exec)));
            if (pool.get_speed_master_link(exec) != 0) e.set("speed_master_link", static_cast<int>(pool.get_speed_master_link(exec)));
            if (pool.button_target(exec) != ButtonTarget::Cuelist) {
                e.set("button_target", button_target_name(pool.button_target(exec)));
                if (pool.button_target(exec) == ButtonTarget::Cue) e.set("button_cue", pool.button_cue(exec));
                if (pool.button_target(exec) == ButtonTarget::Macro) e.set("button_macro", pool.button_macro(exec));
            }
            if (pool.color(exec) != kNoExecutorColor) e.set("color", format_color_hex(pool.color(exec)));
            if (const ExecutorFx* fx = pool.fx(exec)) {
                Value f = Value::object();
                f.set("preset", fx_preset_name(fx->preset));
                Value ids = Value::array();
                for (const uint32_t id : fx->fixtures) ids.push_back(Value(static_cast<double>(id)));
                f.set("fixtures", std::move(ids));
                e.set("fx", std::move(f));
            }
            if (exec > 1) { // el 1 es la cuelist principal
                e.set("cues", cues_to_json(*pool.cuelist(exec)));
                mib_to_json(*pool.cuelist(exec), e);
            }
            execs.push_back(std::move(e));
        }
        root.set("executors", std::move(execs));
        // Páginas y bloques de botones habilitados. Sin esta sección (shows anteriores) los números son los antiguos.
        Value pages = Value::array();
        for (const uint8_t blocks : pool.layout()) {
            Value page = Value::object();
            page.set("button_blocks", static_cast<int>(blocks));
            pages.push_back(std::move(page));
        }
        Value layout = Value::object();
        layout.set("pages", std::move(pages));
        root.set("executor_layout", std::move(layout));
    }
    if (extras.fx && extras.fx->active()) root.set("fx", fx_to_json(*extras.fx));
    if (extras.fx && !extras.fx->custom_defs().empty()) root.set("custom_effects", custom_effects_to_json(*extras.fx));
    if (extras.settings) {
        Value settings = Value::object();
        settings.set("pro_pin", extras.settings->pro_pin);
        if (const ShowScript& sc = extras.settings->script; sc != ShowScript{}) {
            Value script = Value::object();
            script.set("script_text", sc.script_text);
            if (!sc.linked_script_path.empty()) script.set("linked_script_path", sc.linked_script_path);
            script.set("font_scale", sc.font_scale);
            script.set("follow_cue", sc.follow_cue);
            settings.set("script", std::move(script));
        }
        settings.set("show_stage_references", extras.settings->show_stage_references);
        Value zones = Value::array();
        for (const auto& z : extras.settings->stage_zones) {
            Value zone = Value::object();
            zone.set("label", z.label);
            zone.set("x", z.x);
            zone.set("y", z.y);
            zone.set("w", z.w);
            zone.set("h", z.h);
            zone.set("color", format_color_hex(z.color));
            zones.push_back(std::move(zone));
        }
        settings.set("stage_zones", std::move(zones));
        Value layouts = Value::array();
        for (const auto& view : extras.settings->layouts) layouts.push_back(layout_to_json(view));
        settings.set("layouts", std::move(layouts));
        Value scenes = Value::array();
        for (std::size_t i = 0; i < extras.settings->quick_scenes.size(); ++i) {
            const QuickScene& q = extras.settings->quick_scenes[i];
            if (q.empty()) continue;
            Value values = Value::array();
            for (const auto& v : q.values) {
                Value item = Value::object();
                item.set("fixture", v.fixture);
                item.set("attribute", attribute_name(v.type));
                item.set("value", v.value);
                if (v.preset_id != 0) item.set("preset", v.preset_id);
                values.push_back(std::move(item));
            }
            Value scene = Value::object();
            scene.set("slot", static_cast<double>(i + 1));
            scene.set("name", q.name);
            if (q.preset_id != 0) scene.set("preset", q.preset_id);
            scene.set("values", std::move(values));
            scenes.push_back(std::move(scene));
        }
        settings.set("quick_scenes", std::move(scenes));
        Value groups = Value::array();
        for (const auto& g : extras.settings->groups) {
            Value fixtures = Value::array();
            for (const uint32_t f : g.fixtures) fixtures.push_back(Value(static_cast<double>(f)));
            Value obj = Value::object();
            obj.set("id", g.id);
            obj.set("name", g.name);
            if (g.color != 0) obj.set("color", format_color_hex(g.color));
            obj.set("fixtures", std::move(fixtures));
            groups.push_back(std::move(obj));
        }
        settings.set("groups", std::move(groups));
        Value themes = Value::array();
        for (const auto& t : extras.settings->window_themes) {
            Value obj = Value::object();
            obj.set("window", t.window);
            obj.set("color", format_color_hex(t.color));
            themes.push_back(std::move(obj));
        }
        settings.set("window_themes", std::move(themes));
        Value macros = Value::array();
        for (const auto& m : extras.settings->macros) {
            Value obj = Value::object();
            obj.set("id", m.id);
            obj.set("name", m.name);
            if (m.color != 0) obj.set("color", format_color_hex(m.color));
            obj.set("text", m.text);
            macros.push_back(std::move(obj));
        }
        settings.set("macros", std::move(macros));
        Value views = Value::array();
        for (std::size_t i = 0; i < extras.settings->views.size() && i < kMaxViews; ++i) {
            const SavedView& v = extras.settings->views[i];
            if (v.empty()) continue;
            Value panels = Value::array();
            for (const auto& p : v.open_panels) panels.push_back(Value(p));
            Value obj = Value::object();
            obj.set("slot", static_cast<double>(i + 1));
            obj.set("name", v.name);
            if (v.color != 0) obj.set("color", format_color_hex(v.color));
            obj.set("ini", v.ini);
            obj.set("panels", std::move(panels));
            views.push_back(std::move(obj));
        }
        settings.set("views", std::move(views));
        root.set("settings", std::move(settings));
        Value network = Value::object();
        network.set("nodes", nodes_to_json(extras.settings->network_nodes));
        root.set("network", std::move(network));
    }
    return root;
}

bool deserialize_show(const Value& root, PatchManager& patch, PresetManager& presets, Cuelist& cuelist,
                      std::string* error, const ShowExtras& extras) {
    Reader r(error);
    if (!root.is_object()) return r.fail("raíz: no es un objeto");
    const Value* format = root.find("format");
    if (!format || format->as_string() != "candileja-show") return r.fail("raíz: no es un showfile de CueDMX");
    int version = 0;
    if (!r.integer(root, "version", version, 1, 1e9, "raíz")) return false;
    if (version > kShowfileVersion) return r.fail("raíz: versión de showfile no soportada");

    // Perfiles.
    std::vector<std::shared_ptr<const FixtureProfile>> profiles;
    const Value* profile_arr = r.field(root, "profiles", Value::Type::Array, "raíz");
    if (!profile_arr) return false;
    for (std::size_t i = 0; i < profile_arr->as_array().size(); ++i) {
        std::shared_ptr<const FixtureProfile> p;
        if (!read_profile(r, profile_arr->as_array()[i], p, "profiles[" + std::to_string(i) + "]")) return false;
        profiles.push_back(std::move(p));
    }

    // Patch (validado por PatchManager: IDs únicos, sin colisiones, dentro del universo).
    PatchManager new_patch;
    const Value* fixture_arr = r.field(root, "fixtures", Value::Type::Array, "raíz");
    if (!fixture_arr) return false;
    for (std::size_t i = 0; i < fixture_arr->as_array().size(); ++i) {
        const Value& f = fixture_arr->as_array()[i];
        const std::string ctx = "fixtures[" + std::to_string(i) + "]";
        if (!f.is_object()) return r.fail(ctx + ": no es un objeto");
        uint32_t id = 0;
        std::size_t profile = 0;
        uint16_t universe = 0;
        uint16_t address = 0;
        std::string name;
        if (!r.integer(f, "id", id, 0, 4294967295.0, ctx) || !r.string(f, "name", name, ctx) ||
            !r.integer(f, "profile", profile, 0, static_cast<double>(profiles.size()) - 1, ctx) ||
            !r.integer(f, "universe", universe, 0, 255, ctx) || !r.integer(f, "dmx_address", address, 0, 511, ctx)) {
            return false;
        }
        if (!new_patch.patch_fixture(id, name, profiles[profile], universe, address)) {
            return r.fail(ctx + ": no se pudo parchear (ID duplicado, colisión o fuera de universo)");
        }
        if (const Value* pos = f.find("layout")) {
            const auto& xy = pos->as_array();
            if (!pos->is_array() || xy.size() != 2 || !xy[0].is_number() || !xy[1].is_number()) {
                return r.fail(ctx + ": 'layout' debe ser [x, y]");
            }
            new_patch.set_layout_position(id, static_cast<float>(xy[0].as_number()), static_cast<float>(xy[1].as_number()));
        }
        if (const Value* color = f.find("layout_color")) {
            const auto parsed = color->is_string() ? parse_color_hex(color->as_string()) : std::nullopt;
            if (!parsed) return r.fail(ctx + ": 'layout_color' debe ser \"#RRGGBBAA\"");
            new_patch.set_layout_color(id, *parsed);
        }
    }

    // Presets.
    PresetManager new_presets;
    const Value* preset_arr = r.field(root, "presets", Value::Type::Array, "raíz");
    if (!preset_arr) return false;
    for (std::size_t i = 0; i < preset_arr->as_array().size(); ++i) {
        const Value& p = preset_arr->as_array()[i];
        const std::string ctx = "presets[" + std::to_string(i) + "]";
        if (!p.is_object()) return r.fail(ctx + ": no es un objeto");
        Preset preset;
        std::string type_name = "All";
        if (!r.integer(p, "id", preset.id, 1, 4294967295.0, ctx) || !r.string(p, "name", preset.name, ctx) ||
            !r.string(p, "type", type_name, ctx)) {
            return false;
        }
        const auto type = preset_type_from_name(type_name);
        if (!type) return r.fail(ctx + ": tipo de preset desconocido '" + type_name + "'");
        preset.type = *type;
        if (const Value* color = p.find("color")) {
            const auto parsed = color->is_string() ? parse_color_hex(color->as_string()) : std::nullopt;
            if (!parsed) return r.fail(ctx + ": 'color' debe ser \"#RRGGBBAA\"");
            preset.color = *parsed;
        }
        const Value* values = r.field(p, "values", Value::Type::Array, ctx);
        if (!values) return false;
        const bool ok = read_value_table(r, *values, ctx, [&](uint32_t fixture, AttributeType t, const Value& v,
                                                              const std::string& vctx) {
            if (!v.is_number()) return r.fail(vctx + ": valor no numérico");
            preset.values[fixture][t] = static_cast<float>(v.as_number());
            return true;
        });
        if (!ok) return false;
        if (!new_presets.store(std::move(preset))) return r.fail(ctx + ": ID de preset duplicado");
    }

    // Cuelist.
    Cuelist new_cuelist;
    const Value* cl = r.field(root, "cuelist", Value::Type::Object, "raíz");
    if (!cl) return false;
    const Value* cue_arr = r.field(*cl, "cues", Value::Type::Array, "cuelist");
    if (!cue_arr) return false;
    if (!read_cues(r, *cue_arr, new_cuelist, "cuelist.cues")) return false;
    if (!read_mib(r, *cl, new_cuelist, "cuelist")) return false;

    // Ejecutores (opcional).
    struct ExecData {
        int exec = 0;
        std::string name;
        float level = 1.0f;
        ButtonMode button_mode = ButtonMode::Toggle;
        bool exec_time = false;
        bool tracking = true; // shows anteriores sin "tracking": Tracking
        DimmerMixMode mix_mode = DimmerMixMode::HTP; // shows anteriores: HTP
        bool auto_off = false;
        uint8_t speed_link = 0; // shows anteriores sin "speed_master_link": sin vínculo
        ExecutorMode mode = ExecutorMode::Playback; // shows anteriores sin "mode": Playback
        uint32_t color = kNoExecutorColor; // shows anteriores sin "color": neutro
        ButtonTarget target = ButtonTarget::Cuelist;
        float target_cue = 0.0f;
        std::string target_macro;
        std::optional<ExecutorFx> fx;
        Cuelist cuelist;
    };
    std::vector<ExecData> execs;
    // Esquema de páginas y bloques (shows nuevos). Sin él, el show usa la numeración anterior (faders 1..96, botones 97..192).
    std::vector<uint8_t> exec_layout;
    bool has_exec_layout = false;
    if (const Value* layout = root.find("executor_layout"); layout && extras.executors) {
        const Value* pages = layout->is_object() ? layout->find("pages") : nullptr;
        if (!pages || !pages->is_array() || pages->as_array().empty() || pages->as_array().size() > static_cast<std::size_t>(kMaxPages)) {
            return r.fail("executor_layout.pages: debe ser un array de 1.." + std::to_string(kMaxPages) + " páginas");
        }
        for (std::size_t i = 0; i < pages->as_array().size(); ++i) {
            const Value& page = pages->as_array()[i];
            int blocks = kDefaultButtonBlocks;
            if (!page.is_object() || !r.integer(page, "button_blocks", blocks, 1, kMaxButtonBlocks, "executor_layout.pages[" + std::to_string(i) + "]")) {
                return r.fail("executor_layout.pages[" + std::to_string(i) + "]: 'button_blocks' debe estar entre 1 y " + std::to_string(kMaxButtonBlocks));
            }
            exec_layout.push_back(static_cast<uint8_t>(blocks));
        }
        has_exec_layout = true;
    }
    int legacy_blocks = kDefaultButtonBlocks; // shows anteriores: bloques necesarios para los botones que traen
    if (const Value* exec_arr = root.find("executors"); exec_arr && extras.executors) {
        if (!exec_arr->is_array()) return r.fail("executors: debe ser un array");
        for (std::size_t i = 0; i < exec_arr->as_array().size(); ++i) {
            const Value& e = exec_arr->as_array()[i];
            const std::string ctx = "executors[" + std::to_string(i) + "]";
            if (!e.is_object()) return r.fail(ctx + ": no es un objeto");
            ExecData data;
            if (!r.integer(e, "executor", data.exec, 1, has_exec_layout ? kMaxExecId : 192, ctx) || !r.string(e, "name", data.name, ctx) ||
                !r.real(e, "level", data.level, ctx, 1.0f)) {
                return false;
            }
            if (!has_exec_layout) {
                data.exec = legacy_executor_to_id(data.exec); // 97..192 eran botones 101..132, 201..232, 301..332
                legacy_blocks = std::max(legacy_blocks, executor_block(data.exec));
            } else if (!ExecutorPool::valid_id(data.exec) || executor_page(data.exec) > static_cast<int>(exec_layout.size()) ||
                       (executor_is_button(data.exec) && executor_block(data.exec) > exec_layout[static_cast<std::size_t>(executor_page(data.exec) - 1)])) {
                return r.fail(ctx + ": el ejecutor " + std::to_string(data.exec) + " no está en el esquema de páginas y bloques");
            }
            std::string mode = "Toggle";
            if (!r.string(e, "button_mode", mode, ctx)) return false;
            const auto parsed_mode = button_mode_from_name(mode);
            if (!parsed_mode) return r.fail(ctx + ": button_mode desconocido '" + mode + "'");
            data.button_mode = *parsed_mode;
            std::string target = "Cuelist";
            if (!r.string(e, "button_target", target, ctx)) return false;
            const auto parsed_target = button_target_from_name(target);
            if (!parsed_target) return r.fail(ctx + ": button_target desconocido '" + target + "'");
            data.target = *parsed_target;
            if (data.target == ButtonTarget::Cue && (!r.real(e, "button_cue", data.target_cue, ctx, 0.0f) || !(data.target_cue > 0.0f))) {
                return r.fail(ctx + ": button_cue debe ser > 0");
            }
            if (data.target == ButtonTarget::Macro &&
                (!r.string(e, "button_macro", data.target_macro, ctx) || data.target_macro.empty() || data.target_macro.size() > kMaxMacroLength)) {
                return r.fail(ctx + ": button_macro inválido");
            }
            if (const Value* et = e.find("exec_time")) data.exec_time = et->as_bool();
            if (const Value* tr = e.find("tracking")) data.tracking = tr->as_bool();
            std::string mix = dimmer_mix_mode_name(DimmerMixMode::HTP);
            if (!r.string(e, "dimmer_mix_mode", mix, ctx)) return false;
            const auto parsed_mix = dimmer_mix_mode_from_name(mix);
            if (!parsed_mix) return r.fail(ctx + ": dimmer_mix_mode desconocido '" + mix + "'");
            data.mix_mode = *parsed_mix;
            if (const Value* ao = e.find("auto_off_on_overwritten")) data.auto_off = ao->as_bool();
            std::string exec_mode = executor_mode_name(ExecutorMode::Playback);
            if (!r.string(e, "mode", exec_mode, ctx)) return false;
            const auto parsed_exec_mode = executor_mode_from_name(exec_mode);
            if (!parsed_exec_mode) return r.fail(ctx + ": mode desconocido '" + exec_mode + "'");
            data.mode = *parsed_exec_mode;
            if (const Value* link = e.find("speed_master_link")) {
                const double v = link->as_number(-1.0);
                if (!link->is_number() || v < 0.0 || v > static_cast<double>(FxEngine::kSpeedMasterCount)) return r.fail(ctx + ": speed_master_link debe estar entre 0 y 4");
                data.speed_link = static_cast<uint8_t>(v);
            }
            if (const Value* color = e.find("color")) {
                const auto parsed = color->is_string() ? parse_color_hex(color->as_string()) : std::nullopt;
                if (!parsed) return r.fail(ctx + ": 'color' debe ser \"#RRGGBBAA\"");
                data.color = *parsed;
            }
            if (const Value* fx = e.find("fx")) {
                ExecutorFx parsed_fx;
                std::string preset_name;
                const Value* ids = fx->is_object() ? fx->find("fixtures") : nullptr;
                if (!fx->is_object() || !r.string(*fx, "preset", preset_name, ctx) || !fx_preset_from_name(preset_name, parsed_fx.preset) ||
                    parsed_fx.preset == FxPreset::Custom || !ids || !ids->is_array() || ids->as_array().empty()) {
                    return r.fail(ctx + ": 'fx' inválido");
                }
                for (const Value& id : ids->as_array()) {
                    if (!id.is_number() || id.as_number() < 0 || id.as_number() > 4294967295.0) return r.fail(ctx + ": 'fx' con fixture inválido");
                    parsed_fx.fixtures.push_back(static_cast<uint32_t>(id.as_number()));
                }
                data.fx = std::move(parsed_fx);
            }
            if (const Value* cues = e.find("cues"); cues && data.exec > 1) {
                if (!cues->is_array() || !read_cues(r, *cues, data.cuelist, ctx + ".cues")) return false;
            }
            if (data.exec > 1 && !read_mib(r, e, data.cuelist, ctx)) return false;
            execs.push_back(std::move(data));
        }
    }

    // Ajustes (opcional).
    bool layouts_parsed = false;               // false: show de un solo layout -> migrar
    std::vector<LayoutObject> legacy_objects;  // objetos del layout único de versiones anteriores
    std::optional<ShowSettings> new_settings;
    if (const Value* settings = root.find("settings"); settings && extras.settings) {
        ShowSettings value;
        if (!settings->is_object() || !r.string(*settings, "pro_pin", value.pro_pin, "settings")) return false;
        // Un PIN vacío o con otros caracteres dejaría el modo Pro inaccesible: se vuelve al de fábrica.
        // (Se aceptan hasta 8 dígitos por compatibilidad con shows anteriores.)
        if (!is_valid_pin(value.pro_pin, 8)) value.pro_pin = std::string(kDefaultProPin);
        if (!r.string(*settings, "show_notes", value.script.script_text, "settings")) return false; // formato anterior
        if (const Value* script = settings->find("script")) {
            if (!script->is_object()) return r.fail("settings.script: debe ser un objeto");
            if (!r.string(*script, "script_text", value.script.script_text, "settings.script") ||
                !r.string(*script, "linked_script_path", value.script.linked_script_path, "settings.script") ||
                !r.real(*script, "font_scale", value.script.font_scale, "settings.script", 1.0f)) {
                return false;
            }
            if (const Value* follow = script->find("follow_cue")) value.script.follow_cue = follow->as_bool();
        }
        // Libreto enlazado: si el .cuescript.md existe, su contenido manda (sincronía con el resto de la Suite Cue).
        if (!value.script.linked_script_path.empty()) {
            if (std::string linked; read_script_file(value.script.linked_script_path, linked)) value.script.script_text = std::move(linked);
        }
        value.script.script_text = clamp_note(std::move(value.script.script_text), kMaxShowNotesLength);
        value.script.font_scale = clamp_font_scale(value.script.font_scale);
        if (const Value* refs = settings->find("show_stage_references")) value.show_stage_references = refs->as_bool();
        if (const Value* zones = settings->find("stage_zones")) {
            if (!zones->is_array()) return r.fail("settings.stage_zones: debe ser un array");
            for (std::size_t i = 0; i < zones->as_array().size(); ++i) {
                const Value& z = zones->as_array()[i];
                const std::string ctx = "settings.stage_zones[" + std::to_string(i) + "]";
                StageZone zone;
                if (!z.is_object() || !r.string(z, "label", zone.label, ctx) || !r.real(z, "x", zone.x, ctx, zone.x) ||
                    !r.real(z, "y", zone.y, ctx, zone.y) || !r.real(z, "w", zone.w, ctx, zone.w) ||
                    !r.real(z, "h", zone.h, ctx, zone.h)) {
                    return r.fail(ctx + ": zona inválida");
                }
                if (const Value* color = z.find("color")) { // shows anteriores sin "color": color por defecto
                    const auto parsed = color->is_string() ? parse_color_hex(color->as_string()) : std::nullopt;
                    if (!parsed) return r.fail(ctx + ": 'color' debe ser \"#RRGGBBAA\"");
                    zone.color = *parsed;
                }
                value.stage_zones.push_back(std::move(zone));
            }
        }
        if (const Value* layouts = settings->find("layouts")) {
            if (!layouts->is_array() || layouts->as_array().size() > kMaxLayouts) return r.fail("settings.layouts: debe ser un array de hasta 32 layouts");
            value.layouts.clear();
            for (std::size_t i = 0; i < layouts->as_array().size(); ++i) {
                LayoutView view;
                if (!read_layout(r, layouts->as_array()[i], view, "settings.layouts[" + std::to_string(i) + "]")) return false;
                value.layouts.push_back(std::move(view));
            }
            normalize_layouts(value.layouts);
            layouts_parsed = true;
        } else if (const Value* objects = settings->find("layout_objects")) { // versión anterior: un solo layout
            if (!read_layout_objects(r, *objects, legacy_objects, "settings.layout_objects")) return false;
        }
        if (const Value* scenes = settings->find("quick_scenes")) {
            if (!scenes->is_array()) return r.fail("settings.quick_scenes: debe ser un array");
            for (std::size_t i = 0; i < scenes->as_array().size(); ++i) {
                const Value& q = scenes->as_array()[i];
                const std::string ctx = "settings.quick_scenes[" + std::to_string(i) + "]";
                int slot = 0;
                QuickScene scene;
                if (!q.is_object() || !r.integer(q, "slot", slot, 1, kQuickSceneCount, ctx) || !r.string(q, "name", scene.name, ctx)) {
                    return r.fail(ctx + ": escena inválida");
                }
                if (q.find("preset") && !r.integer(q, "preset", scene.preset_id, 1, 4294967295.0, ctx)) return false;
                const Value* values = r.field(q, "values", Value::Type::Array, ctx);
                if (!values) return false;
                for (std::size_t j = 0; j < values->as_array().size(); ++j) {
                    const Value& v = values->as_array()[j];
                    const std::string vctx = ctx + ".values[" + std::to_string(j) + "]";
                    QuickSceneValue item;
                    std::string attribute;
                    if (!v.is_object() || !r.integer(v, "fixture", item.fixture, 0, 4294967295.0, vctx) ||
                        !r.string(v, "attribute", attribute, vctx) || !r.real(v, "value", item.value, vctx, 0.0f, true)) {
                        return r.fail(vctx + ": valor inválido");
                    }
                    const auto type = attribute_from_name(attribute);
                    if (!type) return r.fail(vctx + ": atributo desconocido '" + attribute + "'");
                    item.type = *type;
                    if (v.find("preset") && !r.integer(v, "preset", item.preset_id, 1, 4294967295.0, vctx)) return false;
                    scene.values.push_back(item);
                }
                const auto index = static_cast<std::size_t>(slot - 1);
                if (value.quick_scenes.size() <= index) value.quick_scenes.resize(index + 1);
                value.quick_scenes[index] = std::move(scene);
            }
        }
        if (const Value* groups = settings->find("groups")) {
            if (!groups->is_array()) return r.fail("settings.groups: debe ser un array");
            for (std::size_t i = 0; i < groups->as_array().size(); ++i) {
                const Value& g = groups->as_array()[i];
                const std::string ctx = "settings.groups[" + std::to_string(i) + "]";
                FixtureGroup group;
                if (!g.is_object() || !r.integer(g, "id", group.id, 1, kMaxGroupId, ctx) || !r.string(g, "name", group.name, ctx)) {
                    return r.fail(ctx + ": grupo inválido");
                }
                if (const Value* color = g.find("color")) {
                    const auto parsed = color->is_string() ? parse_color_hex(color->as_string()) : std::nullopt;
                    if (!parsed) return r.fail(ctx + ": 'color' debe ser \"#RRGGBBAA\"");
                    group.color = *parsed;
                }
                const Value* fixtures = r.field(g, "fixtures", Value::Type::Array, ctx);
                if (!fixtures) return false;
                for (const Value& f : fixtures->as_array()) {
                    if (!f.is_number() || f.as_number() < 0 || f.as_number() > 4294967295.0) return r.fail(ctx + ": fixture inválido");
                    group.fixtures.push_back(static_cast<uint32_t>(f.as_number()));
                }
                if (find_group(value.groups, group.id)) return r.fail(ctx + ": ID de grupo duplicado");
                value.groups.push_back(std::move(group));
            }
            std::sort(value.groups.begin(), value.groups.end(), [](const FixtureGroup& a, const FixtureGroup& b) { return a.id < b.id; });
        }
        if (const Value* themes = settings->find("window_themes")) {
            if (!themes->is_array()) return r.fail("settings.window_themes: debe ser un array");
            for (std::size_t i = 0; i < themes->as_array().size() && i < 128; ++i) {
                const Value& t = themes->as_array()[i];
                const std::string ctx = "settings.window_themes[" + std::to_string(i) + "]";
                WindowTheme theme;
                std::string color;
                if (!t.is_object() || !r.string(t, "window", theme.window, ctx) || !r.string(t, "color", color, ctx)) {
                    return r.fail(ctx + ": tema inválido");
                }
                const auto parsed = parse_color_hex(color);
                if (!parsed) return r.fail(ctx + ": 'color' debe ser \"#RRGGBBAA\"");
                theme.color = *parsed;
                value.window_themes.push_back(std::move(theme));
            }
        }
        if (const Value* macros = settings->find("macros")) {
            if (!macros->is_array()) return r.fail("settings.macros: debe ser un array");
            for (std::size_t i = 0; i < macros->as_array().size(); ++i) {
                const Value& m = macros->as_array()[i];
                const std::string ctx = "settings.macros[" + std::to_string(i) + "]";
                MacroDef macro;
                if (!m.is_object() || !r.integer(m, "id", macro.id, 1, kMaxMacroId, ctx) || !r.string(m, "name", macro.name, ctx) ||
                    !r.string(m, "text", macro.text, ctx) || macro.text.size() > kMaxMacroTextLength) {
                    return r.fail(ctx + ": macro inválido");
                }
                if (const Value* color = m.find("color")) {
                    const auto parsed = color->is_string() ? parse_color_hex(color->as_string()) : std::nullopt;
                    if (!parsed) return r.fail(ctx + ": 'color' debe ser \"#RRGGBBAA\"");
                    macro.color = *parsed;
                }
                if (find_macro(value.macros, macro.id)) return r.fail(ctx + ": ID de macro duplicado");
                value.macros.push_back(std::move(macro));
            }
            std::sort(value.macros.begin(), value.macros.end(), [](const MacroDef& a, const MacroDef& b) { return a.id < b.id; });
        }
        if (const Value* views = settings->find("views")) {
            if (!views->is_array()) return r.fail("settings.views: debe ser un array");
            for (std::size_t i = 0; i < views->as_array().size(); ++i) {
                const Value& v = views->as_array()[i];
                const std::string ctx = "settings.views[" + std::to_string(i) + "]";
                int slot = 0;
                SavedView view;
                if (!v.is_object() || !r.integer(v, "slot", slot, 1, static_cast<double>(kMaxViews), ctx) || !r.string(v, "name", view.name, ctx) ||
                    !r.string(v, "ini", view.ini, ctx) || view.ini.size() > kMaxViewIniSize) {
                    return r.fail(ctx + ": vista inválida");
                }
                if (const Value* color = v.find("color")) {
                    const auto parsed = color->is_string() ? parse_color_hex(color->as_string()) : std::nullopt;
                    if (!parsed) return r.fail(ctx + ": 'color' debe ser \"#RRGGBBAA\"");
                    view.color = *parsed;
                }
                const Value* panels = r.field(v, "panels", Value::Type::Array, ctx);
                if (!panels) return false;
                for (const Value& p : panels->as_array()) {
                    if (!p.is_string()) return r.fail(ctx + ": 'panels' debe contener textos");
                    view.open_panels.push_back(p.as_string());
                }
                const auto index = static_cast<std::size_t>(slot - 1);
                if (value.views.size() <= index) value.views.resize(index + 1);
                value.views[index] = std::move(view);
            }
            std::erase_if(value.views, [](const SavedView& v) { return v.empty(); }); // sin huecos
        }
        new_settings = std::move(value);
    }
    // Red (opcional): sin sección se conservan los nodos actuales.
    std::optional<std::vector<net::ArtNetNode>> new_nodes;
    if (const Value* network = root.find("network"); network && extras.settings) {
        const Value* nodes = network->is_object() ? network->find("nodes") : nullptr;
        if (!nodes) return r.fail("network: falta 'nodes'");
        new_nodes.emplace();
        if (!read_nodes(r, *nodes, *new_nodes, "network.nodes")) return false;
    }

    // Efectos (opcional): sin sección, la modulación se detiene al cargar.
    FxEngine new_fx;
    if (const Value* fx = root.find("fx"); fx && extras.fx) {
        if (!read_fx(r, *fx, new_fx, "fx")) return false;
    }
    if (const Value* custom = root.find("custom_effects"); custom && extras.fx) {
        if (!read_custom_effects(r, *custom, new_fx, "custom_effects")) return false;
    }

    // Todo validado: sustituir el estado.
    patch = std::move(new_patch);
    presets.replace_all(std::move(new_presets));
    cuelist.replace_all(std::move(new_cuelist));
    if (extras.executors) {
        extras.executors->reset();
        if (!has_exec_layout) exec_layout = {static_cast<uint8_t>(legacy_blocks)};
        extras.executors->set_layout(exec_layout);
        for (auto& e : execs) {
            if (e.exec == 1) {
                extras.executors->set_name(1, e.name.empty() ? "Main" : e.name);
                extras.executors->set_level(1, e.level);
            } else {
                extras.executors->assign(e.exec, std::move(e.cuelist), e.name.empty() ? ExecutorPool::default_name(e.exec) : e.name,
                                         e.level);
            }
            extras.executors->set_button_mode(e.exec, e.button_mode);
            extras.executors->set_uses_exec_time(e.exec, e.exec_time);
            extras.executors->set_tracking(e.exec, e.tracking);
            extras.executors->set_dimmer_mix_mode(e.exec, e.mix_mode);
            extras.executors->set_auto_off_on_overwritten(e.exec, e.auto_off);
            extras.executors->set_color(e.exec, e.color);
            extras.executors->set_mode(e.exec, e.mode);
            extras.executors->set_speed_master_link(e.exec, e.speed_link);
            if (e.target != ButtonTarget::Cuelist) extras.executors->set_button_target(e.exec, e.target, e.target_cue, e.target_macro);
            if (e.fx) extras.executors->assign_fx(e.exec, e.fx->preset, std::move(e.fx->fixtures));
        }
    }
    if (extras.fx) {
        *extras.fx = std::move(new_fx);
        if (extras.executors) extras.executors->sync_engine_masters(); // vínculos y masters de velocidad viven en el ejecutor
    }
    if (extras.settings) {
        auto nodes = new_nodes ? std::move(*new_nodes) : std::move(extras.settings->network_nodes);
        *extras.settings = new_settings.value_or(ShowSettings{});
        extras.settings->network_nodes = std::move(nodes);
        if (!layouts_parsed) {
            // Migración: el único layout de los shows anteriores (posiciones guardadas en cada fixture + objetos) pasa a ser "General".
            normalize_layouts(extras.settings->layouts);
            LayoutView& general = extras.settings->layouts.front();
            general.objects = std::move(legacy_objects);
            for (const auto& f : patch.fixtures()) {
                if (f.layout_placed) general.positions[f.id] = LayoutPosition{f.layout_x, f.layout_y};
            }
        }
    }
    return true;
}

bool save_to_file(const std::string& path, const PatchManager& patch, const PresetManager& presets,
                  const Cuelist& cuelist, std::string* error, const ShowExtras& extras) {
    return write_atomic(path, serialize_show(patch, presets, cuelist, extras).dump(2), error);
}

bool load_from_file(const std::string& path, PatchManager& patch, PresetManager& presets, Cuelist& cuelist,
                    std::string* error, const ShowExtras& extras) {
    const auto root = read_json_file_impl(path, error);
    return root && deserialize_show(*root, patch, presets, cuelist, error, extras);
}

} // namespace cuedmx::core
