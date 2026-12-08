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

#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "cuedmx/core/executor.hpp"
#include "cuedmx/core/json.hpp"
#include "cuedmx/io/midi_input.hpp"

namespace cuedmx::io {

// Ejecutor tras desplazar la página de la superficie: los faders recorren faders y los botones, botones, siempre dentro
// de la misma página y sin saltar a otro tipo (99 -> 100 no existe). 0 si el resultado no es un ejecutor válido.
[[nodiscard]] inline int midi_shifted_exec(int exec, int offset) noexcept {
    const int shifted = exec + offset;
    if (offset == 0) return exec;
    if (!core::ExecutorPool::valid_id(shifted) || core::executor_is_button(shifted) != core::executor_is_button(exec) ||
        core::executor_page(shifted) != core::executor_page(exec)) {
        return 0;
    }
    return shifted;
}

enum class MidiTarget : uint8_t {
    GrandMaster, // CC / Pitch Bend -> 0..1
    Blackout,    // Note On: alterna; CC: >= 64 activa, < 64 desactiva
    ExecFader,   // CC / Pitch Bend -> nivel del ejecutor
    ExecGo,
    ExecPause,
    ExecBack,
    ExecFlash,   // Note On / Note Off (o CC >= 64 / < 64)
    ExecButton,  // botón ejecutor completo: respeta su modo (Alternar / Flash / Temporal / Go) y su destino
    ExecOff,     // apaga el ejecutor
    CueGo,       // cuelist principal (ejecutor 1)
    CuePause,
    CueBack,
    CueOff,
};
inline constexpr int kMidiTargetCount = static_cast<int>(MidiTarget::CueOff) + 1;

[[nodiscard]] std::string_view midi_target_name(MidiTarget target) noexcept;  // "grand_master", "exec_fader"...
[[nodiscard]] std::string_view midi_target_label(MidiTarget target) noexcept; // etiqueta en español
[[nodiscard]] std::optional<MidiTarget> midi_target_from_name(std::string_view name) noexcept;
[[nodiscard]] bool midi_target_uses_exec(MidiTarget target) noexcept; // ExecFader .. ExecOff
[[nodiscard]] bool midi_target_is_continuous(MidiTarget target) noexcept; // GrandMaster / ExecFader: requieren CC o Pitch Bend

// Origen de una asignación: tipo de control (nota, CC, pitch bend), canal (0 = cualquiera) y número.
enum class MidiSource : uint8_t { Note, ControlChange, PitchBend };

struct MidiBinding {
    MidiTarget target = MidiTarget::GrandMaster;
    int exec = 1;               // 1..96 (con paginación MIDI, 1..página); solo para los destinos Exec*
    MidiSource source = MidiSource::ControlChange;
    uint8_t channel = 0;        // 0 = cualquier canal, 1..16
    uint8_t number = 0;

    bool operator==(const MidiBinding&) const = default;
};

[[nodiscard]] std::string describe_midi_source(const MidiBinding& binding); // "Canal 1 · CC 7"

[[nodiscard]] core::json::Value midi_bindings_to_json(const std::vector<MidiBinding>& bindings);
// Ignora las entradas inválidas. false si `value` no es un array.
bool midi_bindings_from_json(const core::json::Value& value, std::vector<MidiBinding>& out);

// Asignaciones MIDI -> consola, con MIDI Learn. Seguro entre hilos (mutex propio): la GUI edita; el hilo de 40 Hz
// despacha con try_lock y deja los mensajes en la cola si la GUI está editando en ese instante.
class MidiMapper {
public:
    // Reemplaza la asignación del mismo destino (y ejecutor).
    void set_binding(const MidiBinding& binding);
    void remove_binding(MidiTarget target, int exec);
    void set_bindings(std::vector<MidiBinding> bindings);
    void clear();
    [[nodiscard]] std::vector<MidiBinding> bindings() const;

    // MIDI Learn: el próximo mensaje compatible (Note On / CC / Pitch Bend) se asocia a este destino.
    void start_learn(MidiTarget target, int exec = 1);
    void cancel_learn();
    [[nodiscard]] std::optional<MidiBinding> learning() const; // destino pendiente (source/number sin valor)

    // Aplica el mensaje a la consola (Grand Master, Blackout, ejecutores). Con Learn activo, lo consume para asignar.
    // Devuelve true si hizo algo (asignó o disparó un destino).
    bool dispatch(const MidiMessage& message, core::ExecutorPool& pool);
    // Vacía la cola despachando cada mensaje; 0 sin tocar la cola si el mapeo está ocupado.
    std::size_t dispatch_pending(MidiQueue& queue, core::ExecutorPool& pool);

    // Página de las superficies físicas: los destinos Exec* actúan sobre `exec + desplazamiento` (p. ej. 8 faders físicos,
    // página 3 -> ejecutores 17..24 con un desplazamiento de 16). Cambiarla fuerza que MidiFeedback reenvíe el estado.
    void set_exec_offset(int offset);
    [[nodiscard]] int exec_offset() const;

    // Monitor de actividad.
    [[nodiscard]] std::optional<MidiMessage> last_message() const;
    [[nodiscard]] uint64_t message_count() const;
    // Se incrementa con cada cambio de asignaciones (la GUI lo usa para guardar la configuración).
    [[nodiscard]] uint64_t revision() const;

private:
    bool dispatch_locked(const MidiMessage& message, core::ExecutorPool& pool);

    mutable std::mutex mutex_;
    struct Entry {
        MidiBinding binding;
        bool down = false; // un CC como botón actúa solo en el flanco (>= 64 tras < 64)
    };
    void set_binding_locked(const MidiBinding& binding);

    [[nodiscard]] int exec_of(const MidiBinding& binding) const noexcept {
        return midi_target_uses_exec(binding.target) ? midi_shifted_exec(binding.exec, exec_offset_) : 1;
    }

    std::vector<Entry> bindings_;
    int exec_offset_ = 0;
    std::optional<MidiBinding> learn_;
    std::optional<MidiMessage> last_;
    uint64_t count_ = 0;
    uint64_t revision_ = 0;
};

// Destino de salida de MIDI (LEDs de pads / botones y faders motorizados). Abstracto para poder probar el feedback.
class MidiSink {
public:
    virtual ~MidiSink() = default;
    virtual bool send(const MidiMessage& message) = 0;
};

// Feedback hacia las superficies: calcula qué mensajes MIDI reflejan el estado actual de la consola para las mismas
// asignaciones usadas como entrada (nota o CC = LED encendido / apagado; CC o Pitch Bend = posición del fader). Solo
// devuelve los cambios desde la última llamada (todo, tras reset() o un cambio de página).
class MidiFeedback {
public:
    [[nodiscard]] std::vector<MidiMessage> collect(const std::vector<MidiBinding>& bindings, int exec_offset, const core::ExecutorPool& pool);
    void reset() noexcept { last_.clear(); }

private:
    std::vector<int> last_; // por asignación: último valor enviado (-1: nunca)
    int offset_ = 0;
    std::size_t count_ = 0;
};

// Puerto de salida MIDI del sistema (ALSA en Linux, WinMM en Windows; sin soporte compilado, abrir falla).
class MidiOutput : public MidiSink {
public:
    MidiOutput();
    ~MidiOutput() override;
    MidiOutput(const MidiOutput&) = delete;
    MidiOutput& operator=(const MidiOutput&) = delete;

    [[nodiscard]] static std::vector<std::string> get_output_devices();
    bool open(std::string_view device_name, std::string* error = nullptr);
    void close() noexcept;
    [[nodiscard]] bool is_open() const noexcept;
    [[nodiscard]] std::string device_name() const;
    bool send(const MidiMessage& message) override;

private:
    struct Backend;
    std::unique_ptr<Backend> backend_;
    std::string name_;
};

} // namespace cuedmx::io
