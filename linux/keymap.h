#pragma once
// Соответствие ka::Key ↔ коды evdev. Данные берутся из core/keys.def.

#include <linux/input.h>

#include <vector>

#include "core/key.h"

namespace ka {

inline int to_linux_code(Key key) {
    static const int table[] = {
        0,  // Key::None
#define KA_KEY(name, linux_code, win_vk) linux_code,
#include "core/keys.def"
#undef KA_KEY
    };
    static_assert(sizeof(table) / sizeof(table[0]) == kKeyCount,
                  "keys.def и таблица рассинхронизированы");
    return table[static_cast<size_t>(key)];
}

inline Key from_linux_code(int code) {
    static const std::vector<Key> table = [] {
        std::vector<Key> t(KEY_MAX + 1, Key::None);
        for (size_t i = 1; i < kKeyCount; i++)
            t[to_linux_code(static_cast<Key>(i))] = static_cast<Key>(i);
        return t;
    }();
    if (code < 0 || code >= static_cast<int>(table.size())) return Key::None;
    return table[code];
}

inline Action action_from_evdev_value(int value) {
    switch (value) {
        case 0:  return Action::Up;
        case 1:  return Action::Down;
        default: return Action::Repeat;  // 2 — автоповтор ядра
    }
}

inline int evdev_value(Action a) {
    switch (a) {
        case Action::Up:     return 0;
        case Action::Down:   return 1;
        case Action::Repeat: return 2;
    }
    return 0;
}

}  // namespace ka
