#pragma once
// Платформонезависимое ядро ремаппера.
//
// Ядро получает события физической клавиатуры (KeyEvent), решает, что с
// ними делать, и отправляет результат через интерфейс Output. Ничего не
// знает ни про evdev/uinput, ни про WinAPI — это забота платформ.

#include <initializer_list>
#include <set>

#include "key.h"

namespace ka {

struct KeyAction {
    Key    key;
    Action action;
};

// Куда ядро отправляет синтетические события. Реализуется платформой.
class Output {
public:
    virtual ~Output() = default;

    // Одно событие клавиши.
    virtual void send(Key key, Action action) = 0;

    // Несколько событий, которые желательно доставить одним пакетом
    // (на Linux — один SYN_REPORT). По умолчанию — просто по очереди.
    virtual void send_frame(std::initializer_list<KeyAction> actions) {
        for (const KeyAction& a : actions) send(a.key, a.action);
    }
};

class Remapper {
public:
    explicit Remapper(Output& out) : out_(out) {}

    // Включает расширенный набор функций (см. full_layout_devices в конфиге).
    // На Windows платформа вызывает это перед каждым событием, т.к. оно
    // зависит от устройства, с которого событие пришло.
    void set_full_layout(bool enabled) { full_layout_ = enabled; }

    // Обрабатывает событие физической клавиши.
    // true  — событие поглощено, ядро само отправило замену через Output;
    // false — ядро им не занимается, платформа должна пропустить исходное
    //         событие как есть.
    bool handle(const KeyEvent& e);

private:
    // Каждый обработчик возвращает true, если поглотил событие.
    // Порядок вызова в handle() важен.
    bool handle_caps(const KeyEvent& e);
    bool handle_full_layout(const KeyEvent& e);
    bool handle_shift_backspace(const KeyEvent& e);
    bool handle_caps_backspace(const KeyEvent& e);
    bool handle_caps_nav(const KeyEvent& e);

    void track_modifiers(const KeyEvent& e);
    void tap_chord(Key modifier, Key key);

    Output& out_;
    bool    full_layout_ = false;

    // Физическое состояние модификаторов.
    bool caps_  = false;
    bool alt_   = false;
    bool ctrl_  = false;
    bool shift_ = false;

    // Shift+Backspace сейчас выдаётся как Delete (ждём отпускания Backspace).
    bool backspace_as_delete_ = false;

    // Время последнего Ctrl+Backspace от Caps+Backspace (для троттлинга).
    bool     has_last_delete_ = false;
    uint32_t last_delete_ms_  = 0;

    // Физические клавиши, нажатые вместе с Caps и превращённые в навигацию.
    std::set<Key> nav_consumed_;
};

}  // namespace ka
