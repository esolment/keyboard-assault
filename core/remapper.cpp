#include "remapper.h"

#include <cmath>
#include <map>

namespace ka {

namespace {

// Минимальный интервал между повторами Ctrl+Backspace при удержании
// Caps+Backspace.
constexpr uint32_t kDeleteRepeatDelayMs = 150;

// Caps + клавиша → навигация.
const std::map<Key, Key> kCapsNav = {
    {Key::I, Key::Up},
    {Key::J, Key::Left},
    {Key::K, Key::Down},
    {Key::L, Key::Right},
    {Key::U, Key::Home},
    {Key::O, Key::End},
};

// Caps + клавиша → Ctrl + та же клавиша.
const std::map<Key, Key> kCapsClipboard = {
    {Key::C, Key::C},
    {Key::V, Key::V},
    {Key::X, Key::X},
};

// Максимальный шаг интегрирования движения: после паузы (зависание,
// сон) курсор не должен прыгать.
constexpr int32_t kMaxTickMs = 100;

// Ctrl + F-клавиша → медиа-клавиша (только full_layout).
const std::map<Key, Key> kCtrlMedia = {
    {Key::F1, Key::Mute},
    {Key::F2, Key::VolumeDown},
    {Key::F3, Key::VolumeUp},
};

}  // namespace

bool Remapper::handle(const KeyEvent& e) {
    // Сначала доводим движение мыши до момента события, чтобы смена
    // состояния клавиш не искажала пройденный путь.
    advance(e.time_ms);

    const size_t idx = static_cast<size_t>(e.key);
    const bool was_down = down_[idx];
    down_[idx] = is_down(e.action);
    fresh_ = (e.action == Action::Down) && !was_down;

    if (handle_caps(e)) return true;

    track_modifiers(e);

    if (handle_caps_mouse(e) || handle_caps_clipboard(e)) return true;

    if (full_layout_ && handle_full_layout(e)) return true;

    // Базовые функции — работают на любой клавиатуре.
    return handle_shift_backspace(e)
        || handle_caps_backspace(e)
        || handle_caps_nav(e);
}

void Remapper::track_modifiers(const KeyEvent& e) {
    const bool down = is_down(e.action);
    switch (e.key) {
        case Key::LeftCtrl:  ctrl_  = down; break;
        case Key::LeftShift: shift_ = down; break;
        case Key::LeftAlt:   alt_   = down; break;
        default: break;
    }
}

void Remapper::tap_chord(Key modifier, Key key) {
    out_.send_frame({
        {modifier, Action::Down},
        {key,      Action::Down},
        {key,      Action::Up},
        {modifier, Action::Up},
    });
}

// ─── Caps Lock ─────────────────────────────────────────────────────────────
// Используется только как модификатор, в систему не пропускается.
bool Remapper::handle_caps(const KeyEvent& e) {
    if (e.key != Key::CapsLock) return false;

    caps_ = is_down(e.action);
    if (!caps_) {
        // Caps отпущен раньше навигационной клавиши — отпускаем её замену,
        // иначе стрелка залипнет.
        for (Key k : nav_consumed_) {
            auto it = kCapsNav.find(k);
            if (it != kCapsNav.end())
                out_.send(it->second, Action::Up);
        }
        nav_consumed_.clear();
        // Без Caps эмуляция мыши останавливается, кнопки отпускаются.
        stop_mouse();
    }
    return true;
}

// ─── Функции только для full_layout_devices (обычно сплит-клавиатуры) ──────
bool Remapper::handle_full_layout(const KeyEvent& e) {
    const Action a = e.action;

    // Alt → Alt + RightCtrl
    if (e.key == Key::LeftAlt) {
        if (a == Action::Down) {
            out_.send(Key::LeftAlt,   Action::Down);
            out_.send(Key::RightCtrl, Action::Down);
        } else if (a == Action::Up) {
            out_.send(Key::RightCtrl, Action::Up);
            out_.send(Key::LeftAlt,   Action::Up);
        }
        // Автоповтор Alt не нужен: пара уже зажата.
        return true;
    }

    // Alt+Space → Super+Space (Win+Space)
    if (alt_ && e.key == Key::Space) {
        if (a == Action::Down) {
            out_.send(Key::RightCtrl, Action::Up);
            out_.send(Key::LeftAlt,   Action::Up);
            tap_chord(Key::LeftMeta, Key::Space);
            out_.send(Key::LeftAlt,   Action::Down);
            out_.send(Key::RightCtrl, Action::Down);
        }
        return true;
    }

    // Ctrl+F1/F2/F3 → Mute / Volume Down / Volume Up
    if (ctrl_) {
        auto it = kCtrlMedia.find(e.key);
        if (it != kCtrlMedia.end()) {
            out_.send(Key::LeftCtrl, Action::Up);
            out_.send(it->second, a);
            return true;
        }
    }

    // RightShift → /
    if (e.key == Key::RightShift) {
        out_.send(Key::Slash, a);
        return true;
    }

    // Up → RightShift, физический / → Up.
    // С зажатым Caps обе клавиши остаются обычными.
    if (!caps_) {
        if (e.key == Key::Up) {
            out_.send(Key::RightShift, a);
            return true;
        }
        if (e.key == Key::Slash) {
            out_.send(Key::Up, a);
            return true;
        }
    }

    return false;
}

// ─── Shift+Backspace → Delete ──────────────────────────────────────────────
bool Remapper::handle_shift_backspace(const KeyEvent& e) {
    if (e.key != Key::Backspace) return false;

    if (e.action == Action::Up) {
        if (!backspace_as_delete_) return false;
        backspace_as_delete_ = false;
        out_.send(Key::Delete, Action::Up);
        return true;
    }

    if (!backspace_as_delete_) {
        // Начинаем только по нажатию при зажатом Shift. Backspace, нажатый
        // раньше Shift, остаётся обычным Backspace до своего отпускания.
        if (!(shift_ && e.action == Action::Down)) return false;
        backspace_as_delete_ = true;
        out_.send(Key::LeftShift, Action::Up);  // чтобы получить Delete, а не Shift+Delete
    }
    out_.send(Key::Delete, e.action);
    return true;
}

// ─── Caps+Backspace → удалить слово (Ctrl+Backspace) с повтором ────────────
bool Remapper::handle_caps_backspace(const KeyEvent& e) {
    if (e.key != Key::Backspace) return false;
    if (!caps_ || !is_down(e.action)) return false;

    if (!has_last_delete_ || e.time_ms - last_delete_ms_ > kDeleteRepeatDelayMs) {
        tap_chord(Key::LeftCtrl, Key::Backspace);
        has_last_delete_ = true;
        last_delete_ms_  = e.time_ms;
    }
    return true;
}

// ─── Caps + I/J/K/L/U/O → стрелки / Home / End ─────────────────────────────
bool Remapper::handle_caps_nav(const KeyEvent& e) {
    if (!caps_) return false;

    auto it = kCapsNav.find(e.key);
    if (it == kCapsNav.end()) return false;

    out_.send(it->second, e.action);
    if (is_down(e.action))
        nav_consumed_.insert(e.key);
    else
        nav_consumed_.erase(e.key);
    return true;
}

// ─── Caps + C/V/X → Ctrl+C/V/X ─────────────────────────────────────────────
bool Remapper::handle_caps_clipboard(const KeyEvent& e) {
    auto it = kCapsClipboard.find(e.key);
    if (it == kCapsClipboard.end()) return false;

    if (e.action == Action::Up)
        return clip_consumed_.erase(e.key) > 0;

    if (!clip_consumed_.count(e.key)) {
        // Не наше: Caps не зажат или клавиша была нажата раньше Caps.
        if (!caps_ || !fresh_) return false;
        clip_consumed_.insert(e.key);
    }

    // Автоповтор работает как при удержании Ctrl+V.
    if (ctrl_)
        out_.send_frame({{it->second, Action::Down}, {it->second, Action::Up}});
    else
        tap_chord(Key::LeftCtrl, it->second);
    return true;
}

// ─── Caps + WASD/E/Q/R/F (+ клавиша ускорения) → эмуляция мыши ─────────────────────────────
bool Remapper::handle_caps_mouse(const KeyEvent& e) {
    // W/A/S/D/E/Q/R/F — управление; клавиша ускорения (по конфигу) — только
    // модификатор: поглощается вместе с Caps, но сама ничего не отправляет.
    switch (e.key) {
        case Key::W: case Key::A: case Key::S: case Key::D:
        case Key::E: case Key::Q: case Key::R: case Key::F:
            break;
        default:
            if (!mouse_cfg_.fast_keys.count(e.key)) return false;
    }

    if (e.action == Action::Up) {
        if (mouse_consumed_.erase(e.key) == 0) return false;
        release_mouse_key(e.key);
        return true;
    }

    if (mouse_consumed_.count(e.key)) return true;  // автоповтор нашей клавиши

    // Не наше: Caps не зажат или клавиша была нажата раньше Caps.
    if (!caps_ || !fresh_) return false;

    mouse_consumed_.insert(e.key);
    press_mouse_key(e.key);
    return true;
}

void Remapper::press_mouse_key(Key k) {
    switch (k) {
        case Key::W: move_up_    = true; break;
        case Key::S: move_down_  = true; break;
        case Key::A: move_left_  = true; break;
        case Key::D: move_right_ = true; break;
        case Key::R: scroll_up_  = true; break;
        case Key::F: scroll_down_ = true; break;
        case Key::E:
        case Key::Q: {
            // По умолчанию (инверсия): E — левая, Q — правая.
            const bool left = (k == Key::E) == mouse_cfg_.invert_buttons;
            bool& held = left ? left_btn_held_ : right_btn_held_;
            held = true;
            out_.mouse_button(left ? MouseButton::Left : MouseButton::Right, Action::Down);
            break;
        }
        default: break;  // клавиша ускорения — учитывается через down_
    }
}

void Remapper::release_mouse_key(Key k) {
    switch (k) {
        case Key::W: move_up_    = false; break;
        case Key::S: move_down_  = false; break;
        case Key::A: move_left_  = false; break;
        case Key::D: move_right_ = false; break;
        case Key::R: scroll_up_  = false; break;
        case Key::F: scroll_down_ = false; break;
        case Key::E:
        case Key::Q: {
            const bool left = (k == Key::E) == mouse_cfg_.invert_buttons;
            bool& held = left ? left_btn_held_ : right_btn_held_;
            if (held) {
                held = false;
                out_.mouse_button(left ? MouseButton::Left : MouseButton::Right, Action::Up);
            }
            break;
        }
        default: break;
    }
}

// Caps отпущен: останавливаем движение и скролл, отпускаем кнопки мыши.
// Клавиши остаются в mouse_consumed_, чтобы их Up не ушёл в систему.
void Remapper::stop_mouse() {
    move_up_ = move_down_ = move_left_ = move_right_ = false;
    scroll_up_ = scroll_down_ = false;
    acc_x_ = acc_y_ = scroll_acc_ = 0;
    if (left_btn_held_)  { left_btn_held_ = false;  out_.mouse_button(MouseButton::Left,  Action::Up); }
    if (right_btn_held_) { right_btn_held_ = false; out_.mouse_button(MouseButton::Right, Action::Up); }
}

bool Remapper::mouse_active() const {
    return caps_ && (move_up_ || move_down_ || move_left_ || move_right_ ||
                     scroll_up_ || scroll_down_);
}

void Remapper::advance(uint32_t now_ms) {
    const int32_t elapsed = static_cast<int32_t>(now_ms - last_tick_);
    if (elapsed <= 0) return;  // то же мгновение или событие «из прошлого»
    last_tick_ = now_ms;
    if (!mouse_active()) return;
    const int32_t dt = elapsed > kMaxTickMs ? kMaxTickMs : elapsed;

    // Движение: скорость в px/с, дробные пиксели копятся в acc_.
    const int dx = (move_right_ ? 1 : 0) - (move_left_ ? 1 : 0);
    const int dy = (move_down_  ? 1 : 0) - (move_up_   ? 1 : 0);
    if (dx || dy) {
        bool fast = false;
        for (Key k : mouse_cfg_.fast_keys)
            if (down_[static_cast<size_t>(k)]) { fast = true; break; }
        const double speed = fast ? mouse_cfg_.fast_speed : mouse_cfg_.speed;
        double dist = speed * dt / 1000.0;
        if (dx && dy) dist *= 0.70710678118654752;  // по диагонали не быстрее
        acc_x_ += dx * dist;
        acc_y_ += dy * dist;
        const int ix = static_cast<int>(acc_x_);  // к нулю
        const int iy = static_cast<int>(acc_y_);
        acc_x_ -= ix;
        acc_y_ -= iy;
        if (ix || iy) out_.move_mouse(ix, iy);
    } else {
        acc_x_ = acc_y_ = 0;
    }

    // Скролл: единицы колеса, дробная часть копится.
    const int sdir = (scroll_up_ ? 1 : 0) - (scroll_down_ ? 1 : 0);
    if (sdir) {
        scroll_acc_ += sdir * mouse_cfg_.scroll_speed * kScrollNotch * dt / 1000.0;
        const int units = static_cast<int>(scroll_acc_);
        scroll_acc_ -= units;
        if (units) out_.scroll(units);
    } else {
        scroll_acc_ = 0;
    }
}

}  // namespace ka