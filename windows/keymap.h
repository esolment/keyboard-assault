#pragma once
// Соответствие ka::Key ↔ virtual-key коды Windows. Данные берутся из core/keys.def.

#include <windows.h>

#include <array>

#include "core/key.h"

namespace ka {

inline DWORD to_vk(Key key) {
    static const DWORD table[] = {
        0,  // Key::None
#define KA_KEY(name, linux_code, win_vk) win_vk,
#include "core/keys.def"
#undef KA_KEY
    };
    static_assert(sizeof(table) / sizeof(table[0]) == kKeyCount,
                  "keys.def и таблица рассинхронизированы");
    return table[static_cast<size_t>(key)];
}

inline Key from_vk(DWORD vk) {
    static const std::array<Key, 256> table = [] {
        std::array<Key, 256> t{};  // всё Key::None
        for (size_t i = 1; i < kKeyCount; i++)
            t[to_vk(static_cast<Key>(i))] = static_cast<Key>(i);
        return t;
    }();
    return vk < table.size() ? table[vk] : Key::None;
}

}  // namespace ka
