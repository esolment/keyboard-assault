#pragma once
// Платформонезависимое ядро ремаппера.
//
// Ядро получает события физической клавиатуры (KeyEvent), решает, что с
// ними делать, и отправляет результат через интерфейс Output. Ничего не
// знает ни про evdev/uinput, ни про WinAPI — это забота платформ.

#include <bitset>
#include <initializer_list>
#include <set>

#include "config.h"
#include "key.h"

namespace ka {

struct KeyAction {
    Key    key;
    Action action;
};

enum class MouseButton : uint8_t { Left, Right };

// Один «щелчок» колеса мыши в единицах scroll() (как WHEEL_DELTA / hi-res evdev).
constexpr int kScrollNotch = 120;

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

    // Относительное смещение курсора в пикселях (dy > 0 — вниз).
    virtual void move_mouse(int dx, int dy) = 0;

    // Кнопка мыши: Action::Down — нажать, Action::Up — отпустить.
    virtual void mouse_button(MouseButton button, Action action) = 0;

    // Плавный скролл: kScrollNotch единиц = один щелчок колеса,
    // положительное значение — вверх.
    virtual void scroll(int units) = 0;
};

class Remapper {
public:
    explicit Remapper(Output& out) : out_(out) {}

    // Включает расширенный набор функций (см. full_layout_devices в конфиге).
    // На Windows платформа вызывает это перед каждым событием, т.к. оно
    // зависит от устройства, с которого событие пришло.
    void set_full_layout(bool enabled) { full_layout_ = enabled; }

    void set_mouse_settings(const MouseSettings& s) { mouse_cfg_ = s; }

    // true, пока нужно периодически вызывать tick() (идёт движение курсора
    // или скролл). Платформа держит таймер только на это время.
    bool needs_tick() const { return mouse_active(); }

    // Продвигает эмуляцию мыши до момента now_ms (та же шкала времени, что
    // и KeyEvent::time_ms). Безопасно вызывать в любое время.
    void tick(uint32_t now_ms) { advance(now_ms); }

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
    bool handle_caps_mouse(const KeyEvent& e);
    bool handle_caps_clipboard(const KeyEvent& e);

    bool mouse_active() const;
    void advance(uint32_t now_ms);
    void press_mouse_key(Key k);
    void release_mouse_key(Key k);
    void stop_mouse();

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

    // Физическое состояние всех клавиш и признак «свежего» нажатия текущего
    // события (Down без предшествующего Down: на Windows автоповтор приходит
    // как Down, так он отличается от настоящего нажатия).
    std::bitset<kKeyCount> down_;
    bool fresh_ = false;

    // Клавиши, взятые эмуляцией мыши / Caps+C,V,X. Их Up и автоповтор
    // поглощаются, даже если Caps уже отпущен.
    std::set<Key> mouse_consumed_;
    std::set<Key> clip_consumed_;

    MouseSettings mouse_cfg_;
    bool move_up_ = false, move_down_ = false, move_left_ = false, move_right_ = false;
    bool scroll_up_ = false, scroll_down_ = false;
    bool left_btn_held_ = false, right_btn_held_ = false;
    double   acc_x_ = 0, acc_y_ = 0, scroll_acc_ = 0;
    uint32_t last_tick_ = 0;
};

}  // namespace ka
