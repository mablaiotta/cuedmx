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

#include <bit>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace cuedmx::core {

// Mezcla (clave de attribute_key -> valor) de tabla plana con direccionamiento abierto, pensada para el ciclo de 40 Hz:
// una búsqueda es un solo acceso a memoria contigua y, al reutilizarse entre ciclos, no asigna ni libera nada mientras el
// conjunto de claves no crezca. Cada ciclo empieza con begin_frame(): las entradas del ciclo anterior quedan obsoletas
// (siguen ocupando su casilla para no romper las cadenas de búsqueda) y solo se ven las escritas en el ciclo actual.
// Cuando las obsoletas llenan la tabla se compacta sobre un segundo almacén (también reutilizado).
// Las referencias devueltas se invalidan en el siguiente begin_frame() / put(); no es thread-safe.
class AttributeMix {
public:
    void begin_frame() noexcept {
        if (++generation_ == 0) { // desborde del contador: invalida todo
            for (auto& e : slots_) e.generation = 0;
            generation_ = 1;
        }
        live_ = 0;
        ++revision_;
    }
    // Cambia con cada begin_frame(): quien guarda datos derivados de la mezcla los invalida al comparar.
    [[nodiscard]] uint64_t revision() const noexcept { return revision_; }

    [[nodiscard]] const float* find(uint64_t key) const noexcept {
        if (slots_.empty()) return nullptr;
        for (std::size_t i = index(key);; i = (i + 1) & mask_) {
            const Entry& e = slots_[i];
            if (e.key == key) return e.generation == generation_ ? &e.value : nullptr;
            if (e.key == kEmpty) return nullptr;
        }
    }
    // Adelanta a la caché la casilla de `key` (sin efecto si la tabla está vacía).
    void prefetch(uint64_t key) const noexcept {
#if defined(__GNUC__) || defined(__clang__)
        if (!slots_.empty()) __builtin_prefetch(&slots_[index(key)]);
#else
        (void)key;
#endif
    }
    [[nodiscard]] bool contains(uint64_t key) const noexcept { return find(key) != nullptr; }
    // Entradas escritas en el ciclo actual.
    [[nodiscard]] std::size_t size() const noexcept { return live_; }
    [[nodiscard]] bool empty() const noexcept { return live_ == 0; }

    // Valor del ciclo actual para `key`, creándolo con `initial` si aún no se escribió. `fresh` indica si se acaba de crear.
    float& slot(uint64_t key, float initial, bool& fresh) {
        if ((used_ + 1) * 10 > slots_.size() * 7) grow_or_compact();
        for (std::size_t i = index(key);; i = (i + 1) & mask_) {
            Entry& e = slots_[i];
            if (e.key == key) {
                fresh = e.generation != generation_;
                if (fresh) {
                    e.generation = generation_;
                    e.value = initial;
                    ++live_;
                }
                return e.value;
            }
            if (e.key == kEmpty) {
                e = {key, initial, generation_};
                ++used_;
                ++live_;
                fresh = true;
                return e.value;
            }
        }
    }
    void put(uint64_t key, float value) {
        bool fresh = false;
        slot(key, value, fresh) = value;
    }

    // Reserva para `count` claves sin asignaciones posteriores.
    void reserve(std::size_t count) {
        if (count * 10 > slots_.size() * 7) rebuild(std::bit_ceil(count * 10 / 7 + 1));
    }

private:
    static constexpr uint64_t kEmpty = ~uint64_t{0};
    struct Entry {
        uint64_t key = kEmpty;
        float value = 0.0f;
        uint32_t generation = 0;
    };

    [[nodiscard]] std::size_t index(uint64_t key) const noexcept {
        return static_cast<std::size_t>((key * 0x9E3779B97F4A7C15ull) >> 20) & mask_;
    }

    void grow_or_compact() {
        // Con muchas entradas obsoletas basta compactar a la misma capacidad; si casi todas están vivas, se duplica.
        const std::size_t capacity = slots_.empty() ? 1024 : slots_.size();
        rebuild(live_ * 10 > capacity * 5 ? capacity * 2 : capacity);
    }

    void rebuild(std::size_t capacity) {
        spare_.assign(capacity, Entry{});
        const std::size_t new_mask = capacity - 1;
        std::size_t kept = 0;
        for (const Entry& e : slots_) {
            if (e.key == kEmpty || e.generation != generation_) continue;
            std::size_t i = static_cast<std::size_t>((e.key * 0x9E3779B97F4A7C15ull) >> 20) & new_mask;
            while (spare_[i].key != kEmpty) i = (i + 1) & new_mask;
            spare_[i] = e;
            ++kept;
        }
        slots_.swap(spare_);
        mask_ = new_mask;
        used_ = kept;
    }

    std::vector<Entry> slots_;
    std::vector<Entry> spare_;
    std::size_t mask_ = 0;
    std::size_t used_ = 0; // casillas ocupadas (vivas + obsoletas)
    std::size_t live_ = 0;
    uint32_t generation_ = 1;
    uint64_t revision_ = 0;
};

} // namespace cuedmx::core
