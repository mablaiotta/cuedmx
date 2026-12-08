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


#include "cuedmx/io/midi_input.hpp"

#include <algorithm>
#include <thread>
#include <utility>

#if defined(_WIN32)
#include <windows.h>
#include <mmsystem.h>
#elif defined(__linux__) && defined(CUEDMX_HAS_ALSA)
#include <alsa/asoundlib.h>
#include <poll.h>
#endif

namespace cuedmx::io {

std::string_view midi_type_name(MidiType type) noexcept {
    switch (type) {
    case MidiType::NoteOn: return "Note On";
    case MidiType::NoteOff: return "Note Off";
    case MidiType::ControlChange: return "CC";
    case MidiType::PitchBend: return "Pitch Bend";
    }
    return "?";
}

bool parse_midi_message(uint8_t status, uint8_t data1, uint8_t data2, MidiMessage& out) noexcept {
    if (status < 0x80 || status >= 0xF0) return false;
    out.channel = static_cast<uint8_t>((status & 0x0F) + 1);
    data1 &= 0x7F;
    data2 &= 0x7F;
    switch (status & 0xF0) {
    case 0x80:
        out.type = MidiType::NoteOff;
        out.number = data1;
        out.value = data2;
        return true;
    case 0x90:
        out.type = data2 == 0 ? MidiType::NoteOff : MidiType::NoteOn;
        out.number = data1;
        out.value = data2;
        return true;
    case 0xB0:
        out.type = MidiType::ControlChange;
        out.number = data1;
        out.value = data2;
        return true;
    case 0xE0:
        out.type = MidiType::PitchBend;
        out.number = 0;
        out.value = static_cast<uint16_t>((data2 << 7) | data1); // LSB primero
        return true;
    default: return false;
    }
}

bool MidiQueue::push(const MidiMessage& message) noexcept {
    const std::size_t tail = tail_.load(std::memory_order_relaxed);
    const std::size_t next = (tail + 1) & (kCapacity - 1);
    if (next == head_.load(std::memory_order_acquire)) {
        dropped_.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    items_[tail] = message;
    tail_.store(next, std::memory_order_release);
    return true;
}

bool MidiQueue::pop(MidiMessage& out) noexcept {
    const std::size_t head = head_.load(std::memory_order_relaxed);
    if (head == tail_.load(std::memory_order_acquire)) return false;
    out = items_[head];
    head_.store((head + 1) & (kCapacity - 1), std::memory_order_release);
    return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// Backends por plataforma
// ---------------------------------------------------------------------------------------------------------------------

#if defined(_WIN32)

struct MidiInput::Backend {
    HMIDIIN handle = nullptr;
    MidiQueue* queue = nullptr;
};

namespace {

void CALLBACK win_midi_callback(HMIDIIN, UINT msg, DWORD_PTR instance, DWORD_PTR param1, DWORD_PTR) {
    if (msg != MIM_DATA) return;
    auto* queue = reinterpret_cast<MidiQueue*>(instance);
    MidiMessage message;
    // dwParam1: status | data1 << 8 | data2 << 16
    if (parse_midi_message(static_cast<uint8_t>(param1 & 0xFF), static_cast<uint8_t>((param1 >> 8) & 0xFF),
                           static_cast<uint8_t>((param1 >> 16) & 0xFF), message)) {
        queue->push(message);
    }
}

} // namespace

std::vector<std::string> MidiInput::get_input_devices() {
    std::vector<std::string> out;
    const UINT count = midiInGetNumDevs();
    for (UINT i = 0; i < count; ++i) {
        MIDIINCAPSA caps{};
        if (midiInGetDevCapsA(i, &caps, sizeof(caps)) == MMSYSERR_NOERROR) out.emplace_back(caps.szPname);
    }
    return out;
}

MidiInput::MidiInput() = default;
MidiInput::~MidiInput() { close(); }

bool MidiInput::open(std::string_view device_name, std::string* error) {
    close();
    const auto devices = get_input_devices();
    const auto it = std::find(devices.begin(), devices.end(), device_name);
    if (it == devices.end()) {
        if (error) *error = "dispositivo MIDI no encontrado: '" + std::string(device_name) + "'";
        return false;
    }
    auto backend = std::make_unique<Backend>();
    backend->queue = &queue_;
    const MMRESULT r = midiInOpen(&backend->handle, static_cast<UINT>(it - devices.begin()),
                                  reinterpret_cast<DWORD_PTR>(&win_midi_callback), reinterpret_cast<DWORD_PTR>(&queue_), CALLBACK_FUNCTION);
    if (r != MMSYSERR_NOERROR) {
        if (error) *error = "no se pudo abrir el dispositivo MIDI (código " + std::to_string(r) + "); ¿lo usa otra aplicación?";
        return false;
    }
    if (midiInStart(backend->handle) != MMSYSERR_NOERROR) {
        midiInClose(backend->handle);
        if (error) *error = "no se pudo iniciar la captura MIDI";
        return false;
    }
    backend_ = std::move(backend);
    name_ = std::string(device_name);
    return true;
}

void MidiInput::close() noexcept {
    if (!backend_) return;
    midiInStop(backend_->handle);
    midiInReset(backend_->handle);
    midiInClose(backend_->handle);
    backend_.reset();
    name_.clear();
}

#elif defined(__linux__) && defined(CUEDMX_HAS_ALSA)

struct MidiInput::Backend {
    snd_seq_t* seq = nullptr;
    int port = -1;
    std::jthread thread;
};

namespace {

struct AlsaPort {
    int client;
    int port;
    std::string name;
};

// Puertos del secuenciador que emiten eventos (teclados, controladoras USB...); sin el cliente del sistema (0).
std::vector<AlsaPort> list_alsa_ports(snd_seq_t* seq) {
    std::vector<AlsaPort> out;
    snd_seq_client_info_t* cinfo;
    snd_seq_port_info_t* pinfo;
    snd_seq_client_info_alloca(&cinfo);
    snd_seq_port_info_alloca(&pinfo);
    snd_seq_client_info_set_client(cinfo, -1);
    while (snd_seq_query_next_client(seq, cinfo) >= 0) {
        const int client = snd_seq_client_info_get_client(cinfo);
        if (client == SND_SEQ_CLIENT_SYSTEM || client == snd_seq_client_id(seq)) continue;
        snd_seq_port_info_set_client(pinfo, client);
        snd_seq_port_info_set_port(pinfo, -1);
        while (snd_seq_query_next_port(seq, pinfo) >= 0) {
            constexpr unsigned kNeeded = SND_SEQ_PORT_CAP_READ | SND_SEQ_PORT_CAP_SUBS_READ;
            if ((snd_seq_port_info_get_capability(pinfo) & kNeeded) != kNeeded) continue;
            if (snd_seq_port_info_get_capability(pinfo) & SND_SEQ_PORT_CAP_NO_EXPORT) continue;
            out.push_back({client, snd_seq_port_info_get_port(pinfo),
                           std::string(snd_seq_client_info_get_name(cinfo)) + " " + std::to_string(client) + ":" +
                               std::to_string(snd_seq_port_info_get_port(pinfo)) + " " + snd_seq_port_info_get_name(pinfo)});
        }
    }
    return out;
}

bool event_to_message(const snd_seq_event_t& ev, MidiMessage& out) {
    switch (ev.type) {
    case SND_SEQ_EVENT_NOTEON:
        out = {ev.data.note.velocity == 0 ? MidiType::NoteOff : MidiType::NoteOn, static_cast<uint8_t>(ev.data.note.channel + 1),
               ev.data.note.note, ev.data.note.velocity};
        return true;
    case SND_SEQ_EVENT_NOTEOFF:
        out = {MidiType::NoteOff, static_cast<uint8_t>(ev.data.note.channel + 1), ev.data.note.note, ev.data.note.velocity};
        return true;
    case SND_SEQ_EVENT_CONTROLLER:
        out = {MidiType::ControlChange, static_cast<uint8_t>(ev.data.control.channel + 1), static_cast<uint8_t>(ev.data.control.param),
               static_cast<uint16_t>(std::clamp(ev.data.control.value, 0, 127))};
        return true;
    case SND_SEQ_EVENT_PITCHBEND:
        out = {MidiType::PitchBend, static_cast<uint8_t>(ev.data.control.channel + 1), 0,
               static_cast<uint16_t>(std::clamp(ev.data.control.value + 8192, 0, 16383))}; // ALSA: -8192..8191
        return true;
    default: return false;
    }
}

void alsa_loop(std::stop_token token, snd_seq_t* seq, MidiQueue* queue) {
    const int count = snd_seq_poll_descriptors_count(seq, POLLIN);
    std::vector<pollfd> fds(static_cast<std::size_t>(count));
    snd_seq_poll_descriptors(seq, fds.data(), static_cast<unsigned>(count), POLLIN);
    while (!token.stop_requested()) {
        if (poll(fds.data(), static_cast<nfds_t>(count), 100) <= 0) continue; // 100 ms: revisa la petición de parada
        snd_seq_event_t* ev = nullptr;
        while (snd_seq_event_input(seq, &ev) >= 0 && ev) {
            MidiMessage message;
            if (event_to_message(*ev, message)) queue->push(message);
        }
    }
}

} // namespace

std::vector<std::string> MidiInput::get_input_devices() {
    snd_seq_t* seq = nullptr;
    if (snd_seq_open(&seq, "default", SND_SEQ_OPEN_INPUT, 0) < 0) return {};
    std::vector<std::string> out;
    for (const auto& port : list_alsa_ports(seq)) out.push_back(port.name);
    snd_seq_close(seq);
    return out;
}

MidiInput::MidiInput() = default;
MidiInput::~MidiInput() { close(); }

bool MidiInput::open(std::string_view device_name, std::string* error) {
    close();
    auto fail = [&](std::string text) {
        if (error) *error = std::move(text);
        return false;
    };
    snd_seq_t* seq = nullptr;
    if (snd_seq_open(&seq, "default", SND_SEQ_OPEN_INPUT, SND_SEQ_NONBLOCK) < 0) return fail("no se pudo abrir el secuenciador ALSA");
    const auto ports = list_alsa_ports(seq);
    const auto it = std::find_if(ports.begin(), ports.end(), [&](const AlsaPort& p) { return p.name == device_name; });
    if (it == ports.end()) {
        snd_seq_close(seq);
        return fail("dispositivo MIDI no encontrado: '" + std::string(device_name) + "'");
    }
    snd_seq_set_client_name(seq, "CueDMX");
    const int own = snd_seq_create_simple_port(seq, "Entrada", SND_SEQ_PORT_CAP_WRITE | SND_SEQ_PORT_CAP_SUBS_WRITE,
                                               SND_SEQ_PORT_TYPE_MIDI_GENERIC | SND_SEQ_PORT_TYPE_APPLICATION);
    if (own < 0 || snd_seq_connect_from(seq, own, it->client, it->port) < 0) {
        snd_seq_close(seq);
        return fail("no se pudo conectar con '" + std::string(device_name) + "'");
    }
    auto backend = std::make_unique<Backend>();
    backend->seq = seq;
    backend->port = own;
    backend->thread = std::jthread([seq, queue = &queue_](std::stop_token token) { alsa_loop(token, seq, queue); });
    backend_ = std::move(backend);
    name_ = std::string(device_name);
    return true;
}

void MidiInput::close() noexcept {
    if (!backend_) return;
    backend_->thread.request_stop();
    backend_->thread.join();
    snd_seq_close(backend_->seq);
    backend_.reset();
    name_.clear();
}

#else // sin soporte (otra plataforma o ALSA no instalado)

struct MidiInput::Backend {};

std::vector<std::string> MidiInput::get_input_devices() { return {}; }
MidiInput::MidiInput() = default;
MidiInput::~MidiInput() = default;

bool MidiInput::open(std::string_view, std::string* error) {
    close();
    if (error) *error = "la entrada MIDI no está disponible en esta compilación (falta ALSA / WinMM)";
    return false;
}

void MidiInput::close() noexcept {
    backend_.reset();
    name_.clear();
}

#endif

bool MidiInput::is_open() const noexcept { return backend_ != nullptr; }
std::string MidiInput::device_name() const { return name_; }

} // namespace cuedmx::io
