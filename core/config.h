#pragma once
// Конфиг: формат один для всех платформ. Откуда брать файл (путь,
// сообщение об ошибке) решает платформа.

#include <cstdint>
#include <istream>
#include <set>
#include <string>

#include "key.h"

namespace ka {

    // Настройки эмуляции мыши (Caps + WASD/E/Q/R/F).
    struct MouseSettings {
        double speed        = 350.0;  // px/с при зажатых Caps + WASD
        double fast_speed   = 600.0;  // px/с, если дополнительно зажат Space
        // true:  E — левая кнопка, Q — правая;  false: E — правая, Q — левая.
        bool   invert_buttons = true;
        // Клавиши ускорения (достаточно любой из них). По умолчанию — Space.
        std::set<Key> fast_keys = {Key::Space};
        // Скорость скроллинга при зажатых R/F в «щелчках» колеса в секунду.
        double scroll_speed = 10.0;
    };

    struct Config {
        std::string secret_sequence = "1234";
        MouseSettings mouse;
        // Устройства с полным набором функций; значение — make_device_id().
        std::set<uint32_t> full_layout_devices;
    };

    // Разбирает «vendor:product» (hex без 0x), например "046d:c52b".
    bool parse_vendor_product(const std::string& line, uint32_t& out_device_id);

    // Разбирает значение mouse_fast_key: имя клавиши или список через запятую
    // (например "Space", "RightAlt", "g", "LeftAlt, RightAlt"), либо "none".
    // Регистр, пробелы, '_' и '-' в именах не важны. Имена — как в keys.def плюс
    // псевдонимы (alt, ctrl, shift, win, lalt, ralt, esc, ...).
    // false — если какое-то имя неизвестно или клавиша занята (CapsLock,
    // W/A/S/D/E/Q/R/F); out при этом не меняется.
    bool parse_fast_keys(const std::string& value, std::set<Key>& out);

    // Читает конфиг из потока. Неизвестные и некорректные строки пропускаются.
    Config parse_config(std::istream& in);

}  // namespace ka