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
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

// Entrada MIDI USB (WinMM en Windows, ALSA secuenciador en Linux). Los mensajes se reciben en un hilo de fondo y pasan
// al motor por una cola sin bloqueos: el hilo de 40 Hz los consume en su ciclo.
namespace cuedmx::io {

enum class MidiType : uint8_t { NoteOn, NoteOff, ControlChange, PitchBend };

struct MidiMessage {
    MidiType type = MidiType::NoteOn;
    uint8_t channel = 1; // 1..16
    uint8_t number = 0;  // nota o controlador (0 en Pitch Bend)
    uint16_t value = 0;  // 0..127; Pitch Bend 0..16383 (8192 = centro)

    bool operator==(const MidiMessage&) const = default;
    // Valor 0..1 (Pitch Bend: 14 bits).
    [[nodiscard]] float normalized() const noexcept {
        return type == MidiType::PitchBend ? static_cast<float>(value) / 16383.0f : static_cast<float>(value) / 127.0f;
    }
};

[[nodiscard]] std::string_view midi_type_name(MidiType type) noexcept; // "Note On", "Note Off", "CC", "Pitch Bend"

// Mensaje de canal de 3 bytes (status, data1, data2). Note On con velocidad 0 = Note Off. false si no es uno de los
// cuatro tipos soportados (Program Change, Aftertouch, System...).
[[nodiscard]] bool parse_midi_message(uint8_t status, uint8_t data1, uint8_t data2, MidiMessage& out) noexcept;

// Cola SPSC de tamaño fijo (un productor: hilo MIDI; un consumidor: hilo de 40 Hz). Si se llena, descarta lo nuevo.
class MidiQueue {
public:
    static constexpr std::size_t kCapacity = 256; // potencia de 2

    bool push(const MidiMessage& message) noexcept;
    bool pop(MidiMessage& out) noexcept;
    [[nodiscard]] uint64_t dropped() const noexcept { return dropped_.load(std::memory_order_relaxed); }

private:
    std::array<MidiMessage, kCapacity> items_{};
    std::atomic<std::size_t> head_{0}; // próxima lectura
    std::atomic<std::size_t> tail_{0}; // próxima escritura
    std::atomic<uint64_t> dropped_{0};
};

class MidiInput {
public:
    MidiInput();
    ~MidiInput();

    MidiInput(const MidiInput&) = delete;
    MidiInput& operator=(const MidiInput&) = delete;

    // Puertos de entrada disponibles (vacío si no hay o si la plataforma no tiene soporte compilado).
    [[nodiscard]] static std::vector<std::string> get_input_devices();

    // Abre el puerto por nombre (tal como lo devuelve get_input_devices()). Cierra el anterior si lo hubiera.
    bool open(std::string_view device_name, std::string* error = nullptr);
    void close() noexcept;
    [[nodiscard]] bool is_open() const noexcept;
    [[nodiscard]] std::string device_name() const;

    [[nodiscard]] MidiQueue& queue() noexcept { return queue_; }

private:
    struct Backend;

    MidiQueue queue_;
    std::unique_ptr<Backend> backend_;
    std::string name_;
};

} // namespace cuedmx::io
