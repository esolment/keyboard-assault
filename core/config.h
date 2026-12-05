#pragma once
// Конфиг: формат один для всех платформ. Откуда брать файл (путь,
// сообщение об ошибке) решает платформа.

#include <cstdint>
#include <istream>
#include <set>
#include <string>
#include <vector>

#include "key.h"

namespace ka {

// Настройки эмуляции мыши.
struct MouseSettings {
    double speed        = 350.0;  // px/с при обычном движении
    double fast_speed   = 600.0;  // px/с, пока зажата клавиша ускорения
    // true:  клавиша «левый клик» — левая кнопка, «правый клик» — правая;
    // false: эти две клавиши меняются ролями. Вторая клавиша левого клика
    // (mouse_left_click_key2) всегда левая.
    bool   invert_buttons = true;
    // Клавиши ускорения (достаточно любой из них). По умолчанию — Space.
    std::set<Key> fast_keys = {Key::Space};
    // Турбо: экстремальная скорость (например, для нескольких мониторов).
    // turbo_speed == 0 означает «none»: турбо отключено.
    std::set<Key> turbo_keys;
    double turbo_speed = 0.0;
    // false — «зажатие»: мышь работает, пока зажат Caps.
    // true  — «переключение»: Caps + mouse_toggle_key включает/выключает
    //         режим мыши, в нём Caps не нужен.
    bool   toggle_mode = false;
    // Лампочка-индикатор режима мыши (только режим переключения):
    //   none | caps | numlock | scrolllock | имя в /sys/class/leds | /абсолютный/путь
    // Сейчас лампочку умеет только Linux.
    std::string led = "caps";
    // Скорость скроллинга в «щелчках» колеса в секунду.
    double scroll_speed = 10.0;
};

// Клавиши сочетаний с Caps. Key::None — сочетание отключено.
struct KeyBindings {
    // Caps + клавиша → навигация
    Key nav_up = Key::I, nav_left = Key::J, nav_down = Key::K, nav_right = Key::L;
    Key nav_home = Key::U, nav_end = Key::O;
    // Caps + клавиша → Ctrl+Backspace (удалить слово назад)
    Key word_delete = Key::Backspace;
    // Caps + клавиша → Ctrl+C / V / X / Z
    Key copy = Key::C, paste = Key::V, cut = Key::X, undo = Key::Z;
    // Мышь
    Key mouse_up = Key::W, mouse_left = Key::A, mouse_down = Key::S, mouse_right = Key::D;
    Key click_left = Key::E, click_left2 = Key::Semicolon, click_right = Key::Q;
    Key scroll_up = Key::R, scroll_down = Key::F;
    // Caps + клавиша переключает режим мыши (только при mouse_mode=toggle)
    Key mouse_toggle = Key::None;
};

struct Config {
    std::string secret_sequence = "1234";
    MouseSettings mouse;
    KeyBindings keys;
    // Устройства с полным набором функций; значение — make_device_id().
    std::set<uint32_t> full_layout_devices;
    // Что не удалось разобрать или пришлось отключить (неверные значения,
    // конфликты клавиш). Платформа показывает это пользователю.
    std::vector<std::string> warnings;
};

// Разбирает «vendor:product» (hex без 0x), например "046d:c52b".
bool parse_vendor_product(const std::string& line, uint32_t& out_device_id);

// Разбирает список клавиш через запятую или "none" (пустой набор):
// "Space", "RightAlt", "g", "LeftAlt, RightAlt". Регистр, пробелы, '_' и '-'
// в именах не важны. Имена — как в keys.def плюс псевдонимы (alt, ctrl,
// shift, win, lalt, ralt, esc, ";" ...). false — если какое-то имя неизвестно
// или это CapsLock; out при этом не меняется.
bool parse_key_set(const std::string& value, std::set<Key>& out);

// Одна клавиша или "none" (Key::None). false — как у parse_key_set, а также
// если имени соответствует несколько клавиш (например "alt").
bool parse_key(const std::string& value, Key& out);

// Читает конфиг из потока. Неизвестные и некорректные строки пропускаются,
// о них остаётся запись в Config::warnings.
Config parse_config(std::istream& in);

}  // namespace ka