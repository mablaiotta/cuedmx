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

#include <bitset>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "cuedmx/core/fixture.hpp"
#include "cuedmx/core/universe_buffer.hpp"

namespace cuedmx::core {

// Fixtures en memoria contigua ordenados por ID. No thread-safe: usar desde un único hilo de control.
// Los punteros devueltos por get_fixture() se invalidan tras patch_fixture()/unpatch_fixture().
class PatchManager {
public:
    bool patch_fixture(uint32_t id, const std::string& name, std::shared_ptr<const FixtureProfile> profile,
                       uint16_t universe, uint16_t dmx_address);
    bool unpatch_fixture(uint32_t id);
    // Cambia universo/dirección validando rango y colisiones (ignorando sus propios canales).
    bool move_fixture(uint32_t id, uint16_t universe, uint16_t dmx_address);
    // Fixture Swap: cambia perfil y posición a la vez (mismas validaciones que move_fixture). Conserva ID, nombre,
    // planta y los valores lógicos de los atributos que comparten ambos perfiles; cues y presets van por atributo.
    bool repatch_fixture(uint32_t id, std::shared_ptr<const FixtureProfile> profile, uint16_t universe,
                         uint16_t dmx_address);
    // Nombre visible del fixture (se recortan espacios; vacío no permitido).
    bool rename_fixture(uint32_t id, std::string name);
    // Cambia el ID de un fixture (conserva perfil, canales DMX, valores, planta y color). false si `from` no existe,
    // `to` es 0 / supera kMaxFixtureId o ya está en uso. Las referencias en cues, presets, etc. las remapea quien llama.
    bool renumber_fixture(uint32_t from, uint32_t to);
    bool set_layout_position(uint32_t id, float x, float y); // 0..1
    bool set_layout_color(uint32_t id, uint32_t rgba);        // 0 = sin color
    void clear() noexcept;

    // `id` puede ser un destino de sub-fixture (ver sub_fixture.hpp): devuelve el aparato al que pertenece.
    [[nodiscard]] Fixture* get_fixture(uint32_t id) noexcept;
    [[nodiscard]] const Fixture* get_fixture(uint32_t id) const noexcept;
    // El destino existe: aparato parcheado e instancia dentro de las que define su perfil (0 = Master siempre).
    [[nodiscard]] bool has_target(uint32_t target) const noexcept;
    [[nodiscard]] std::span<const Fixture> fixtures() const noexcept { return fixtures_; }

    // Cambia con toda alteración de la estructura (alta, baja, ID, perfil, posición DMX) y es única entre instancias:
    // permite a quien guarda índices derivados del patch saber cuándo invalidarlos.
    [[nodiscard]] uint64_t revision() const noexcept { return revision_; }

    void render_all(UniverseBuffer& buffer) const noexcept;
    void clear_all(UniverseBuffer& buffer) noexcept;
    void reset_all() noexcept; // valores default sin renderizar

private:
    void mark(const Fixture& f, bool used) noexcept;
    static uint64_t next_revision() noexcept;

    std::vector<Fixture> fixtures_;
    std::bitset<kTotalChannels> occupied_;
    uint64_t revision_ = next_revision();
};

} // namespace cuedmx::core
