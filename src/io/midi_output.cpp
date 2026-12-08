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

// Salida MIDI (feedback a LEDs y faders motorizados): WinMM en Windows, secuenciador ALSA en Linux.

#include <algorithm>

#include "cuedmx/io/midi_mapping.hpp"

#if defined(_WIN32)
#include <windows.h>
#include <mmsystem.h>
#elif defined(__linux__) && defined(CUEDMX_HAS_ALSA)
#include <alsa/asoundlib.h>
#endif

namespace cuedmx::io {

namespace {

// Mensaje de canal de 3 bytes (status, data1, data2). Pitch Bend: 14 bits en dos bytes de 7.
struct RawMessage {
    uint8_t status, data1, data2;
};

// Solo la usan las salidas de Windows (WinMM) y Linux (ALSA); en otras plataformas queda sin uso.
[[maybe_unused]] RawMessage to_raw(const MidiMessage& m) noexcept {
    const auto channel = static_cast<uint8_t>(std::clamp<int>(m.channel, 1, 16) - 1);
    switch (m.type) {
    case MidiType::NoteOn: return {static_cast<uint8_t>(0x90 | channel), static_cast<uint8_t>(m.number & 0x7F), static_cast<uint8_t>(std::min<uint16_t>(m.value, 127))};
    case MidiType::NoteOff: return {static_cast<uint8_t>(0x80 | channel), static_cast<uint8_t>(m.number & 0x7F), 0};
    case MidiType::ControlChange: return {static_cast<uint8_t>(0xB0 | channel), static_cast<uint8_t>(m.number & 0x7F), static_cast<uint8_t>(std::min<uint16_t>(m.value, 127))};
    case MidiType::PitchBend: {
        const uint16_t v = std::min<uint16_t>(m.value, 16383);
        return {static_cast<uint8_t>(0xE0 | channel), static_cast<uint8_t>(v & 0x7F), static_cast<uint8_t>(v >> 7)};
    }
    }
    return {0, 0, 0};
}

} // namespace

bool MidiOutput::is_open() const noexcept { return backend_ != nullptr; }
std::string MidiOutput::device_name() const { return name_; }

#if defined(_WIN32)

struct MidiOutput::Backend {
    HMIDIOUT handle = nullptr;
};

std::vector<std::string> MidiOutput::get_output_devices() {
    std::vector<std::string> out;
    const UINT count = midiOutGetNumDevs();
    for (UINT i = 0; i < count; ++i) {
        MIDIOUTCAPSA caps{};
        if (midiOutGetDevCapsA(i, &caps, sizeof(caps)) == MMSYSERR_NOERROR) out.emplace_back(caps.szPname);
    }
    return out;
}

MidiOutput::MidiOutput() = default;
MidiOutput::~MidiOutput() { close(); }

bool MidiOutput::open(std::string_view device_name, std::string* error) {
    close();
    const UINT count = midiOutGetNumDevs();
    for (UINT i = 0; i < count; ++i) {
        MIDIOUTCAPSA caps{};
        if (midiOutGetDevCapsA(i, &caps, sizeof(caps)) != MMSYSERR_NOERROR || device_name != caps.szPname) continue;
        auto backend = std::make_unique<Backend>();
        if (midiOutOpen(&backend->handle, i, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) {
            if (error) *error = "no se pudo abrir la salida MIDI '" + std::string(device_name) + "'";
            return false;
        }
        backend_ = std::move(backend);
        name_ = std::string(device_name);
        return true;
    }
    if (error) *error = "dispositivo MIDI de salida no encontrado: '" + std::string(device_name) + "'";
    return false;
}

void MidiOutput::close() noexcept {
    if (!backend_) return;
    midiOutReset(backend_->handle);
    midiOutClose(backend_->handle);
    backend_.reset();
    name_.clear();
}

bool MidiOutput::send(const MidiMessage& message) {
    if (!backend_) return false;
    const RawMessage raw = to_raw(message);
    return midiOutShortMsg(backend_->handle, raw.status | (raw.data1 << 8) | (raw.data2 << 16)) == MMSYSERR_NOERROR;
}

#elif defined(__linux__) && defined(CUEDMX_HAS_ALSA)

struct MidiOutput::Backend {
    snd_seq_t* seq = nullptr;
    int port = -1;
};

namespace {

struct AlsaDestination {
    int client;
    int port;
    std::string name;
};

// Puertos del secuenciador que reciben eventos (controladoras con LEDs / faders motorizados, sintetizadores...).
std::vector<AlsaDestination> list_alsa_destinations(snd_seq_t* seq) {
    std::vector<AlsaDestination> out;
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
            constexpr unsigned kNeeded = SND_SEQ_PORT_CAP_WRITE | SND_SEQ_PORT_CAP_SUBS_WRITE;
            if ((snd_seq_port_info_get_capability(pinfo) & kNeeded) != kNeeded) continue;
            if (snd_seq_port_info_get_capability(pinfo) & SND_SEQ_PORT_CAP_NO_EXPORT) continue;
            out.push_back({client, snd_seq_port_info_get_port(pinfo),
                           std::string(snd_seq_client_info_get_name(cinfo)) + " " + std::to_string(client) + ":" +
                               std::to_string(snd_seq_port_info_get_port(pinfo)) + " " + snd_seq_port_info_get_name(pinfo)});
        }
    }
    return out;
}

} // namespace

std::vector<std::string> MidiOutput::get_output_devices() {
    snd_seq_t* seq = nullptr;
    if (snd_seq_open(&seq, "default", SND_SEQ_OPEN_OUTPUT, 0) < 0) return {};
    std::vector<std::string> out;
    for (const auto& d : list_alsa_destinations(seq)) out.push_back(d.name);
    snd_seq_close(seq);
    return out;
}

MidiOutput::MidiOutput() = default;
MidiOutput::~MidiOutput() { close(); }

bool MidiOutput::open(std::string_view device_name, std::string* error) {
    close();
    const auto fail = [&](std::string text) {
        if (error) *error = std::move(text);
        return false;
    };
    snd_seq_t* seq = nullptr;
    if (snd_seq_open(&seq, "default", SND_SEQ_OPEN_OUTPUT, SND_SEQ_NONBLOCK) < 0) return fail("no se pudo abrir el secuenciador ALSA");
    const auto destinations = list_alsa_destinations(seq);
    const auto it = std::find_if(destinations.begin(), destinations.end(), [&](const AlsaDestination& d) { return d.name == device_name; });
    if (it == destinations.end()) {
        snd_seq_close(seq);
        return fail("dispositivo MIDI de salida no encontrado: '" + std::string(device_name) + "'");
    }
    snd_seq_set_client_name(seq, "CueDMX");
    const int own = snd_seq_create_simple_port(seq, "Salida", SND_SEQ_PORT_CAP_READ | SND_SEQ_PORT_CAP_SUBS_READ,
                                               SND_SEQ_PORT_TYPE_MIDI_GENERIC | SND_SEQ_PORT_TYPE_APPLICATION);
    if (own < 0 || snd_seq_connect_to(seq, own, it->client, it->port) < 0) {
        snd_seq_close(seq);
        return fail("no se pudo conectar con '" + std::string(device_name) + "'");
    }
    backend_ = std::make_unique<Backend>();
    backend_->seq = seq;
    backend_->port = own;
    name_ = std::string(device_name);
    return true;
}

void MidiOutput::close() noexcept {
    if (!backend_) return;
    snd_seq_close(backend_->seq);
    backend_.reset();
    name_.clear();
}

bool MidiOutput::send(const MidiMessage& message) {
    if (!backend_) return false;
    snd_seq_event_t ev;
    snd_seq_ev_clear(&ev);
    snd_seq_ev_set_source(&ev, static_cast<unsigned char>(backend_->port));
    snd_seq_ev_set_subs(&ev);
    snd_seq_ev_set_direct(&ev);
    const RawMessage raw = to_raw(message);
    const auto channel = static_cast<unsigned char>(raw.status & 0x0F);
    switch (message.type) {
    case MidiType::NoteOn: snd_seq_ev_set_noteon(&ev, channel, raw.data1, raw.data2); break;
    case MidiType::NoteOff: snd_seq_ev_set_noteoff(&ev, channel, raw.data1, 0); break;
    case MidiType::ControlChange: snd_seq_ev_set_controller(&ev, channel, raw.data1, raw.data2); break;
    case MidiType::PitchBend:
        snd_seq_ev_set_pitchbend(&ev, channel, static_cast<int>(std::min<uint16_t>(message.value, 16383)) - 8192);
        break;
    }
    return snd_seq_event_output_direct(backend_->seq, &ev) >= 0;
}

#else // sin soporte (otra plataforma o ALSA no instalado)

struct MidiOutput::Backend {};

std::vector<std::string> MidiOutput::get_output_devices() { return {}; }
MidiOutput::MidiOutput() = default;
MidiOutput::~MidiOutput() = default;

bool MidiOutput::open(std::string_view, std::string* error) {
    close();
    if (error) *error = "la salida MIDI no está disponible en esta compilación (falta ALSA / WinMM)";
    return false;
}

void MidiOutput::close() noexcept {
    backend_.reset();
    name_.clear();
}

bool MidiOutput::send(const MidiMessage&) { return false; }

#endif

} // namespace cuedmx::io
