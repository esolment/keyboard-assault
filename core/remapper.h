#pragma once
// Платформонезависимое ядро ремаппера.
//
// Ядро получает события физической клавиатуры (KeyEvent), решает, что с
// ними делать, и отправляет результат через интерфейс Output. Ничего не
// знает ни про evdev/uinput, ни про WinAPI — это забота платформ.

#include <bitset>
#include <initializer_list>
#include <map>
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

    // Индикатор режима мыши (лампочка клавиатуры), только в режиме
    // переключения. Платформы без лампочки ничего не делают.
    virtual void set_mouse_indicator(bool on) { (void)on; }
};

class Remapper {
public:
    explicit Remapper(Output& out) : out_(out) { rebuild_maps(); }

    // Включает расширенный набор функций (см. full_layout_devices в конфиге).
    // На Windows платформа вызывает это перед каждым событием, т.к. оно
    // зависит от устройства, с которого событие пришло.
    void set_full_layout(bool enabled) { full_layout_ = enabled; }

    // Применяет настройки мыши и привязки клавиш из конфига.
    void configure(const Config& cfg) {
        mouse_cfg_ = cfg.mouse;
        bindings_  = cfg.keys;
        rebuild_maps();
    }
    void set_mouse_settings(const MouseSettings& s) { mouse_cfg_ = s; rebuild_maps(); }
    void set_key_bindings(const KeyBindings& b)     { bindings_ = b;  rebuild_maps(); }

    // true, пока нужно периодически вызывать tick() (идёт движение курсора
    // или скролл). Платформа держит таймер только на это время.
    bool needs_tick() const { return mouse_active(); }

    // Продвигает эмуляцию мыши до момента now_ms (та же шкала времени, что
    // и KeyEvent::time_ms). Безопасно вызывать в любое время.
    void tick(uint32_t now_ms) { advance(now_ms); }

    // Режим переключения: сейчас включён режим мыши.
    bool mouse_mode_on() const { return mouse_on_; }

    // Обрабатывает событие физической клавиши.
    // true  — событие поглощено, ядро само отправило замену через Output;
    // false — ядро им не занимается, платформа должна пропустить исходное
    //         событие как есть.
    bool handle(const KeyEvent& e);

private:
    enum class MouseRole : uint8_t {
        MoveUp, MoveDown, MoveLeft, MoveRight,
        ClickLeft, ClickRight, ScrollUp, ScrollDown,
    };

    // Каждый обработчик возвращает true, если поглотил событие.
    // Порядок вызова в handle() важен.
    bool handle_caps(const KeyEvent& e);
    bool handle_full_layout(const KeyEvent& e);
    bool handle_shift_backspace(const KeyEvent& e);
    bool handle_caps_backspace(const KeyEvent& e);
    bool handle_caps_nav(const KeyEvent& e);
    bool handle_caps_mouse(const KeyEvent& e);
    bool handle_caps_clipboard(const KeyEvent& e);

    void rebuild_maps();
    bool mouse_enabled() const { return mouse_cfg_.toggle_mode ? mouse_on_ : caps_; }
    bool mouse_active() const;
    bool any_down(const std::set<Key>& keys) const;
    void advance(uint32_t now_ms);
    void set_mouse_mode(bool on);
    void press_mouse_key(Key k);
    void release_mouse_key(Key k);
    void stop_mouse();

    void track_modifiers(const KeyEvent& e);
    void tap_chord(Key modifier, Key key);

    Output& out_;
    bool    full_layout_ = false;

    MouseSettings mouse_cfg_;
    KeyBindings   bindings_;

    // Таблицы, построенные из настроек (rebuild_maps).
    std::map<Key, Key>       nav_map_;     // физическая клавиша → стрелка/Home/End
    std::map<Key, Key>       clip_map_;    // физическая клавиша → C/V/X/Z (с Ctrl)
    std::map<Key, MouseRole> mouse_roles_;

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

    // Физические клавиши, нажатые вместе с Caps и взятые обработчиками. Их Up
    // и автоповтор поглощаются, даже если Caps уже отпущен.
    std::set<Key> nav_consumed_;
    std::set<Key> word_consumed_;
    std::set<Key> clip_consumed_;
    std::set<Key> mouse_consumed_;

    // Физическое состояние всех клавиш и признак «свежего» нажатия текущего
    // события (Down без предшествующего Down: на Windows автоповтор приходит
    // как Down, так он отличается от настоящего нажатия).
    std::bitset<kKeyCount> down_;
    bool fresh_ = false;

    // Эмуляция мыши.
    bool mouse_on_ = false;  // режим переключения: мышь включена
    bool move_up_ = false, move_down_ = false, move_left_ = false, move_right_ = false;
    bool scroll_up_ = false, scroll_down_ = false;
    // Кнопка нажата, пока зажата хотя бы одна из её клавиш.
    std::set<Key> left_btn_keys_, right_btn_keys_;
    double   acc_x_ = 0, acc_y_ = 0, scroll_acc_ = 0;
    uint32_t last_tick_ = 0;
};

}  // namespace ka