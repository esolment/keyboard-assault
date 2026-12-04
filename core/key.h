#pragma once
// Платформонезависимые типы событий клавиатуры.

#include <cstddef>
#include <cstdint>

namespace ka {

// Клавиши, известные ядру. Список задаётся в keys.def.
enum class Key : uint16_t {
    None = 0,  // клавиша, которой нет в keys.def
#define KA_KEY(name, linux_code, win_vk) name,
#include "keys.def"
#undef KA_KEY
    Count
};

constexpr size_t kKeyCount = static_cast<size_t>(Key::Count);

enum class Action : uint8_t {
    Up,
    Down,
    // Автоповтор. Linux присылает его отдельным значением; Windows (LL-хук)
    // отличить повтор от нажатия не умеет и сообщает его как Down.
    Repeat,
};

constexpr bool is_down(Action a) { return a != Action::Up; }

struct KeyEvent {
    Key      key;
    Action   action;
    // Время события в миллисекундах. Начало отсчёта не важно, используется
    // только разность (по модулю 2^32), так что переполнение безопасно.
    uint32_t time_ms;
};

// Идентификатор устройства: vendor << 16 | product.
constexpr uint32_t make_device_id(uint16_t vendor, uint16_t product) {
    return (static_cast<uint32_t>(vendor) << 16) | product;
}

}  // namespace ka
