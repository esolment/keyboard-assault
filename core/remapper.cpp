#include "remapper.h"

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

// Ctrl + F-клавиша → медиа-клавиша (только full_layout).
const std::map<Key, Key> kCtrlMedia = {
    {Key::F1, Key::Mute},
    {Key::F2, Key::VolumeDown},
    {Key::F3, Key::VolumeUp},
};

}  // namespace

bool Remapper::handle(const KeyEvent& e) {
    if (handle_caps(e)) return true;

    track_modifiers(e);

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

}  // namespace ka
