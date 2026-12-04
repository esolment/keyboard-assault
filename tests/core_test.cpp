// Тесты ядра. Не требуют ни uinput, ни WinAPI: платформа подменяется
// записывающим Output, время задаётся вручную.
//
// Сборка вручную:  g++ -std=c++17 -I. tests/core_test.cpp core/*.cpp -o core_test

#include <cstdio>
#include <set>
#include <sstream>
#include <string>

#include "core/config.h"
#include "core/remapper.h"

namespace {

int g_failures = 0;

const char* const kNames[] = {
    "None",
#define KA_KEY(name, linux_code, win_vk) #name,
#include "core/keys.def"
#undef KA_KEY
};

// Записывает всё, что ядро отправило. Одиночное событие: "Key+" (Down),
// "Key-" (Up), "Key~" (Repeat). Пакет (send_frame): "[Key+ Key- ...]".
// Мышь: "Move(dx,dy)", "LMB+"/"LMB-", "RMB+"/"RMB-", "Scroll(units)".
class RecordingOutput : public ka::Output {
public:
    void send(ka::Key key, ka::Action action) override { add(fmt(key, action)); }

    void send_frame(std::initializer_list<ka::KeyAction> actions) override {
        std::string frame;
        for (const ka::KeyAction& a : actions) {
            if (!frame.empty()) frame += ' ';
            frame += fmt(a.key, a.action);
        }
        add("[" + frame + "]");
    }

    void move_mouse(int dx, int dy) override {
        add("Move(" + std::to_string(dx) + "," + std::to_string(dy) + ")");
    }
    void mouse_button(ka::MouseButton b, ka::Action a) override {
        add(std::string(b == ka::MouseButton::Left ? "LMB" : "RMB") +
            (a == ka::Action::Up ? "-" : "+"));
    }
    void scroll(int units) override { add("Scroll(" + std::to_string(units) + ")"); }

    // Возвращает записанное с прошлого вызова и очищает журнал.
    std::string take() { std::string r = log_; log_.clear(); return r; }

private:
    static std::string fmt(ka::Key k, ka::Action a) {
        const char mark = a == ka::Action::Up ? '-' : a == ka::Action::Down ? '+' : '~';
        return std::string(kNames[static_cast<size_t>(k)]) + mark;
    }
    void add(const std::string& s) { if (!log_.empty()) log_ += ' '; log_ += s; }
    std::string log_;
};

struct Harness {
    RecordingOutput out;
    ka::Remapper    r{out};
    uint32_t        now = 100000;

    explicit Harness(bool full_layout = false) { r.set_full_layout(full_layout); }

    // Подаёт событие; возвращает «поглощено ли».
    bool ev(ka::Key k, ka::Action a, uint32_t advance_ms = 10) {
        now += advance_ms;
        return r.handle({k, a, now});
    }
    bool down(ka::Key k, uint32_t adv = 10)   { return ev(k, ka::Action::Down, adv); }
    bool up(ka::Key k, uint32_t adv = 10)     { return ev(k, ka::Action::Up, adv); }
    bool repeat(ka::Key k, uint32_t adv = 10) { return ev(k, ka::Action::Repeat, adv); }
    void tick(uint32_t advance_ms) { now += advance_ms; r.tick(now); }
};

void check(bool cond, const char* what = "событие должно быть поглощено ядром") {
    if (!cond) { printf("FAIL: %s\n", what); g_failures++; }
}

void check_eq(const std::string& got, const std::string& want, const char* what) {
    if (got != want) {
        printf("FAIL: %s\n   got:  \"%s\"\n   want: \"%s\"\n", what, got.c_str(), want.c_str());
        g_failures++;
    }
}

using ka::Key;

// ─── Базовые функции ───────────────────────────────────────────────────────

void test_caps_is_swallowed() {
    Harness h;
    check(h.down(Key::CapsLock), "Caps down поглощён");
    check(h.up(Key::CapsLock),   "Caps up поглощён");
    check_eq(h.out.take(), "", "Caps сам ничего не отправляет");
}

void test_caps_nav() {
    Harness h;
    h.down(Key::CapsLock);
    check(h.down(Key::I), "Caps+I поглощён");
    check(h.up(Key::I),   "Caps+I up поглощён");
    check_eq(h.out.take(), "Up+ Up-", "Caps+I → стрелка вверх");

    check(h.down(Key::U) && h.up(Key::U), "Caps+U поглощён");
    check(h.down(Key::O) && h.up(Key::O), "Caps+O поглощён");
    check_eq(h.out.take(), "Home+ Home- End+ End-", "Caps+U/O → Home/End");

    check(!h.down(Key::B), "Caps+B не трогаем");
    h.up(Key::B);
    h.out.take();
}

void test_nav_without_caps_passes() {
    Harness h;
    check(!h.down(Key::I), "I без Caps проходит");
    check(!h.up(Key::I),   "I up без Caps проходит");
    check_eq(h.out.take(), "", "без Caps ничего не отправляется");
}

void test_nav_repeat_is_forwarded() {
    Harness h;
    h.down(Key::CapsLock);
    h.down(Key::L);
    h.repeat(Key::L);
    h.up(Key::L);
    check_eq(h.out.take(), "Right+ Right~ Right-", "автоповтор пробрасывается");
}

void test_caps_released_before_nav_key() {
    Harness h;
    h.down(Key::CapsLock);
    h.down(Key::J);
    h.up(Key::CapsLock);
    check_eq(h.out.take(), "Left+ Left-", "стрелка отпускается вместе с Caps");
    check(!h.up(Key::J), "поздний up клавиши J проходит (парного down уже нет)");
}

void test_shift_backspace_is_delete() {
    Harness h;
    check(!h.down(Key::LeftShift), "Shift проходит");
    check(h.down(Key::Backspace),  "Shift+Backspace поглощён");
    check_eq(h.out.take(), "LeftShift- Delete+", "Shift снимается, Delete нажимается");
    h.repeat(Key::Backspace);
    check_eq(h.out.take(), "Delete~", "автоповтор → Delete~");
    check(h.up(Key::Backspace), "up Backspace поглощён");
    check_eq(h.out.take(), "Delete-", "Delete отпускается");
}

void test_shift_released_before_backspace() {
    Harness h;
    h.down(Key::LeftShift);
    h.down(Key::Backspace);
    h.up(Key::LeftShift);
    h.out.take();
    check(h.up(Key::Backspace), "up Backspace поглощён и без Shift");
    check_eq(h.out.take(), "Delete-", "Delete не залипает");
}

void test_plain_backspace_passes() {
    Harness h;
    check(!h.down(Key::Backspace), "Backspace проходит");
    check(!h.up(Key::Backspace),   "up Backspace проходит");
    check_eq(h.out.take(), "", "ничего не отправляется");
}

void test_backspace_pressed_before_shift_stays_backspace() {
    Harness h;
    check(!h.down(Key::Backspace), "Backspace проходит");
    h.down(Key::LeftShift);
    check(!h.up(Key::Backspace), "up этого Backspace тоже проходит (иначе он залипнет)");
    check_eq(h.out.take(), "", "Delete не появляется");
}

void test_caps_backspace_word_delete_throttled() {
    Harness h;
    h.down(Key::CapsLock);
    check(h.down(Key::Backspace), "Caps+Backspace поглощён");
    check_eq(h.out.take(), "[LeftCtrl+ Backspace+ Backspace- LeftCtrl-]", "Ctrl+Backspace одним пакетом");

    h.repeat(Key::Backspace, 50);
    check_eq(h.out.take(), "", "повтор через 50 мс подавлен");
    h.repeat(Key::Backspace, 50);
    check_eq(h.out.take(), "", "повтор через 100 мс подавлен");
    h.repeat(Key::Backspace, 60);
    check_eq(h.out.take(), "[LeftCtrl+ Backspace+ Backspace- LeftCtrl-]", "повтор через 160 мс проходит");
}

// ─── Расширенные функции (full_layout) ─────────────────────────────────────

void test_full_layout_disabled_on_base_devices() {
    Harness h(false);
    check(!h.down(Key::RightShift), "RightShift не трогаем");
    check(!h.down(Key::LeftAlt),    "Alt не трогаем");
    check(!h.down(Key::Slash),      "/ не трогаем");
    check(!h.down(Key::Up),         "Up не трогаем");
    h.down(Key::LeftCtrl);
    check(!h.down(Key::F1), "Ctrl+F1 не трогаем");
    check_eq(h.out.take(), "", "ничего не отправляется");
}

void test_full_layout_media_keys() {
    Harness h(true);
    check(!h.down(Key::LeftCtrl), "Ctrl проходит");
    check(h.down(Key::F1), "Ctrl+F1 поглощён");
    check(h.up(Key::F1));
    check(h.down(Key::F2)); check(h.up(Key::F2));
    check(h.down(Key::F3)); check(h.up(Key::F3));
    check_eq(h.out.take(),
             "LeftCtrl- Mute+ LeftCtrl- Mute- "
             "LeftCtrl- VolumeDown+ LeftCtrl- VolumeDown- "
             "LeftCtrl- VolumeUp+ LeftCtrl- VolumeUp-",
             "Ctrl+F1/F2/F3 → Mute / Vol- / Vol+");
}

void test_full_layout_key_swaps() {
    Harness h(true);
    check(h.down(Key::RightShift) && h.up(Key::RightShift));
    check_eq(h.out.take(), "Slash+ Slash-", "RightShift → /");
    check(h.down(Key::Up) && h.up(Key::Up));
    check_eq(h.out.take(), "RightShift+ RightShift-", "Up → RightShift");
    check(h.down(Key::Slash) && h.up(Key::Slash));
    check_eq(h.out.take(), "Up+ Up-", "/ → Up");
}

void test_full_layout_caps_restores_up_and_slash() {
    Harness h(true);
    h.down(Key::CapsLock);
    check(!h.down(Key::Up),    "Caps+Up проходит как есть");
    check(!h.down(Key::Slash), "Caps+/ проходит как есть");
    check_eq(h.out.take(), "", "ничего не отправляется");
}

void test_full_layout_alt_becomes_alt_rctrl() {
    Harness h(true);
    check(h.down(Key::LeftAlt));
    check_eq(h.out.take(), "LeftAlt+ RightCtrl+", "Alt → Alt+RightCtrl");
    check(h.repeat(Key::LeftAlt), "автоповтор Alt поглощён");
    check_eq(h.out.take(), "", "автоповтор Alt ничего не отправляет");
    check(h.up(Key::LeftAlt));
    check_eq(h.out.take(), "RightCtrl- LeftAlt-", "отпускание Alt");
}

void test_full_layout_alt_space_is_super_space() {
    Harness h(true);
    h.down(Key::LeftAlt);
    h.out.take();
    check(h.down(Key::Space), "Alt+Space поглощён");
    check_eq(h.out.take(),
             "RightCtrl- LeftAlt- [LeftMeta+ Space+ Space- LeftMeta-] LeftAlt+ RightCtrl+",
             "Alt+Space → Super+Space, Alt возвращается");
    check(h.up(Key::Space), "up Space поглощён");
    check_eq(h.out.take(), "", "up Space ничего не отправляет");
}

// ─── Caps + C/V/X → Ctrl + C/V/X ───────────────────────────────────────────

void test_caps_clipboard() {
    Harness h;
    h.down(Key::CapsLock);
    check(h.down(Key::C), "Caps+C поглощён");
    check(h.up(Key::C));
    check(h.down(Key::V)); check(h.up(Key::V));
    check(h.down(Key::X)); check(h.up(Key::X));
    check_eq(h.out.take(),
             "[LeftCtrl+ C+ C- LeftCtrl-] [LeftCtrl+ V+ V- LeftCtrl-] [LeftCtrl+ X+ X- LeftCtrl-]",
             "Caps+C/V/X → Ctrl+C/V/X");
}

void test_clipboard_without_caps_passes() {
    Harness h;
    check(!h.down(Key::C), "C без Caps проходит");
    check(!h.up(Key::C));
    check_eq(h.out.take(), "", "ничего не отправляется");
}

void test_clipboard_key_held_before_caps_passes() {
    Harness h;
    h.down(Key::V);
    h.down(Key::CapsLock);
    check(!h.repeat(Key::V), "автоповтор V, нажатой до Caps, проходит");
    check(!h.up(Key::V));
    check_eq(h.out.take(), "", "ничего не отправляется");
}

void test_clipboard_up_after_caps_released_is_swallowed() {
    Harness h;
    h.down(Key::CapsLock);
    h.down(Key::C);
    h.out.take();
    h.up(Key::CapsLock);
    check(h.up(Key::C), "поздний up C поглощён");
    check_eq(h.out.take(), "", "ничего не отправляется");
}

void test_clipboard_with_physical_ctrl() {
    Harness h;
    h.down(Key::LeftCtrl);
    h.down(Key::CapsLock);
    h.down(Key::C);
    check_eq(h.out.take(), "[C+ C-]", "физический Ctrl не отпускается");
}

// ─── Эмуляция мыши ─────────────────────────────────────────────────────────

void test_mouse_move_speed() {
    Harness h;
    h.down(Key::CapsLock);
    check(h.down(Key::D), "Caps+D поглощён");
    check(h.r.needs_tick(), "нужен tick");
    h.tick(100);
    check_eq(h.out.take(), "Move(35,0)", "350 px/с * 0.1 с");
    h.tick(100);
    h.up(Key::D, 0);
    h.out.take();
    check(!h.r.needs_tick(), "после отпускания tick не нужен");
    h.tick(100);
    check_eq(h.out.take(), "", "без нажатых клавиш курсор стоит");
}

void test_mouse_move_directions() {
    Harness h;
    h.down(Key::CapsLock);
    h.down(Key::A); h.tick(100); check_eq(h.out.take(), "Move(-35,0)", "A влево");
    h.up(Key::A, 0);
    h.down(Key::W); h.tick(100); check_eq(h.out.take(), "Move(0,-35)", "W вверх");
    h.up(Key::W, 0);
    h.down(Key::S); h.tick(100); check_eq(h.out.take(), "Move(0,35)", "S вниз");
}

void test_mouse_subpixel_accumulation() {
    Harness h;
    h.down(Key::CapsLock);
    h.down(Key::D);
    h.tick(10); h.tick(10);
    check_eq(h.out.take(), "Move(3,0) Move(4,0)", "3.5 px за тик копится: 3 + 4");
}

void test_mouse_fast_with_space() {
    Harness h;
    h.down(Key::CapsLock);
    h.down(Key::D);
    check(h.down(Key::Space, 0), "Caps+Space поглощён");
    h.tick(100);
    check_eq(h.out.take(), "Move(60,0)", "с Space 600 px/с");
    h.up(Key::Space, 0);
    h.tick(100);
    check_eq(h.out.take(), "Move(35,0)", "после Space снова 350 px/с");
    h.up(Key::D, 0);
    h.out.take();
}

void test_mouse_diagonal_not_faster() {
    Harness h;
    h.down(Key::CapsLock);
    h.down(Key::W); h.down(Key::D, 0);
    h.tick(100);
    check_eq(h.out.take(), "Move(24,-24)", "по диагонали 350/sqrt(2) по каждой оси");
}

void test_mouse_opposite_keys_cancel() {
    Harness h;
    h.down(Key::CapsLock);
    h.down(Key::A); h.down(Key::D, 0);
    h.tick(100);
    check_eq(h.out.take(), "", "A+D взаимно гасятся");
}

void test_mouse_up_integrates_to_event_time() {
    Harness h;
    h.down(Key::CapsLock);
    h.down(Key::D);
    h.up(Key::D, 50);
    check_eq(h.out.take(), "Move(17,0)", "путь до отпускания учтён");
}

void test_mouse_custom_speeds() {
    Harness h;
    ka::MouseSettings s;
    s.speed = 100; s.fast_speed = 200;
    h.r.set_mouse_settings(s);
    h.down(Key::CapsLock);
    h.down(Key::D);
    h.tick(100);
    check_eq(h.out.take(), "Move(10,0)", "своя скорость");
    h.down(Key::Space, 0);
    h.tick(100);
    check_eq(h.out.take(), "Move(20,0)", "своя быстрая скорость");
}

void test_mouse_stops_when_caps_released() {
    Harness h;
    h.down(Key::CapsLock);
    h.down(Key::D);
    h.up(Key::CapsLock, 0);
    check(!h.r.needs_tick(), "tick не нужен");
    h.tick(100);
    check_eq(h.out.take(), "", "курсор остановлен");
    check(h.up(Key::D), "поздний up D поглощён");
    check_eq(h.out.take(), "", "ничего не отправляется");
}

void test_mouse_repeat_does_not_double_move() {
    Harness h;
    h.down(Key::CapsLock);
    h.down(Key::D);
    h.out.take();
    check(h.repeat(Key::D, 0), "автоповтор поглощён");
    check(h.down(Key::D, 0), "повторный Down (Windows) поглощён");
    h.tick(100);
    check_eq(h.out.take(), "Move(35,0)", "скорость не зависит от автоповтора");
}

void test_mouse_keys_without_caps_pass() {
    Harness h;
    for (Key k : {Key::W, Key::A, Key::S, Key::D, Key::E, Key::Q, Key::R, Key::F, Key::Space}) {
        check(!h.down(k), "без Caps клавиша проходит");
        check(!h.up(k));
    }
    check(!h.r.needs_tick());
    check_eq(h.out.take(), "", "ничего не отправляется");
}

void test_mouse_key_held_before_caps_passes() {
    Harness h;
    h.down(Key::W);
    h.down(Key::CapsLock);
    check(!h.repeat(Key::W), "автоповтор W, нажатой до Caps, проходит");
    check(!h.r.needs_tick(), "движения нет");
    check(!h.up(Key::W));
}

void test_mouse_buttons_inverted_default() {
    Harness h;
    h.down(Key::CapsLock);
    check(h.down(Key::E)); check(h.up(Key::E));
    check(h.down(Key::Q)); check(h.up(Key::Q));
    check_eq(h.out.take(), "LMB+ LMB- RMB+ RMB-", "E — левая, Q — правая");
}

void test_mouse_buttons_not_inverted() {
    Harness h;
    ka::MouseSettings s;
    s.invert_buttons = false;
    h.r.set_mouse_settings(s);
    h.down(Key::CapsLock);
    h.down(Key::E); h.up(Key::E);
    h.down(Key::Q); h.up(Key::Q);
    check_eq(h.out.take(), "RMB+ RMB- LMB+ LMB-", "E — правая, Q — левая");
}

void test_mouse_button_hold_and_repeat() {
    Harness h;
    h.down(Key::CapsLock);
    h.down(Key::E);
    h.repeat(Key::E);
    h.repeat(Key::E);
    check_eq(h.out.take(), "LMB+", "автоповтор не нажимает снова (drag)");
    h.up(Key::E);
    check_eq(h.out.take(), "LMB-", "кнопка отпущена");
}

void test_mouse_button_released_with_caps() {
    Harness h;
    h.down(Key::CapsLock);
    h.down(Key::E);
    h.out.take();
    h.up(Key::CapsLock);
    check_eq(h.out.take(), "LMB-", "кнопка отпускается вместе с Caps");
    check(h.up(Key::E), "поздний up E поглощён");
    check_eq(h.out.take(), "", "второго отпускания нет");
}

void test_mouse_scroll() {
    Harness h;
    h.down(Key::CapsLock);
    h.down(Key::R);
    check(h.r.needs_tick());
    h.tick(100);
    check_eq(h.out.take(), "Scroll(120)", "10 щелчков/с * 0.1 с = 1 щелчок вверх");
    h.up(Key::R, 0);
    h.down(Key::F);
    h.tick(50);
    check_eq(h.out.take(), "Scroll(-60)", "F — вниз, плавно (полщелчка)");
}

void test_mouse_scroll_smooth_accumulates() {
    Harness h;
    ka::MouseSettings s;
    s.scroll_speed = 1.25;  // 1.5 единицы за 10 мс
    h.r.set_mouse_settings(s);
    h.down(Key::CapsLock);
    h.down(Key::R);
    h.out.take();
    for (int i = 0; i < 4; i++) h.tick(10);
    check_eq(h.out.take(), "Scroll(1) Scroll(2) Scroll(1) Scroll(2)",
             "дробные единицы копятся, остаток не теряется");
}

void test_mouse_scroll_both_keys_cancel() {
    Harness h;
    h.down(Key::CapsLock);
    h.down(Key::R); h.down(Key::F, 0);
    h.tick(100);
    check_eq(h.out.take(), "", "R+F гасятся");
}

void test_mouse_scroll_stops_when_caps_released() {
    Harness h;
    h.down(Key::CapsLock);
    h.down(Key::R);
    h.up(Key::CapsLock, 0);
    check(!h.r.needs_tick());
    h.tick(100);
    check_eq(h.out.take(), "", "скролл остановлен");
}

void test_mouse_tick_gap_is_clamped() {
    Harness h;
    h.down(Key::CapsLock);
    h.down(Key::D);
    h.tick(5000);
    check_eq(h.out.take(), "Move(35,0)", "после паузы курсор не прыгает (максимум 100 мс)");
}

void test_mouse_works_in_full_layout() {
    Harness h(true);
    h.down(Key::CapsLock);
    check(h.down(Key::D));
    h.tick(100);
    check_eq(h.out.take(), "Move(35,0)", "мышь работает и на full-layout устройствах");
}

void test_fast_key_custom_letter() {
    Harness h;
    ka::MouseSettings s;
    s.fast_keys = {Key::G};
    h.r.set_mouse_settings(s);
    h.down(Key::CapsLock);
    h.down(Key::S);
    h.tick(100);
    check_eq(h.out.take(), "Move(0,35)", "без клавиши ускорения — обычная скорость");
    check(h.down(Key::G, 0), "Caps+G поглощён");
    h.tick(100);
    check_eq(h.out.take(), "Move(0,60)", "с G — ускорение");
    check(h.up(Key::G, 0), "up G поглощён");
}

void test_fast_key_right_alt_and_ghost_free_order() {
    Harness h;
    ka::MouseSettings s;
    s.fast_keys = {Key::RightAlt};
    h.r.set_mouse_settings(s);
    h.down(Key::CapsLock);
    check(h.down(Key::RightAlt), "Caps+RightAlt поглощён");
    h.down(Key::S, 0);
    h.tick(100);
    check_eq(h.out.take(), "Move(0,60)", "сначала RightAlt, потом S");
    check(h.up(Key::RightAlt, 0));
    check_eq(h.out.take(), "", "RightAlt в систему не уходит");
}

void test_fast_key_multiple_keys() {
    Harness h;
    ka::MouseSettings s;
    s.fast_keys = {Key::LeftAlt, Key::RightAlt};
    h.r.set_mouse_settings(s);
    h.down(Key::CapsLock);
    h.down(Key::D);
    h.down(Key::LeftAlt, 0);
    h.tick(100);
    check_eq(h.out.take(), "Move(60,0)", "любая из клавиш ускоряет");
}

void test_fast_key_not_special_when_not_configured() {
    Harness h;
    ka::MouseSettings s;
    s.fast_keys = {Key::G};
    h.r.set_mouse_settings(s);
    h.down(Key::CapsLock);
    check(!h.down(Key::Space), "Space больше не поглощается");
    check(!h.up(Key::Space));
    h.down(Key::D);
    h.down(Key::Space, 0);
    h.tick(100);
    check_eq(h.out.take(), "Move(35,0)", "Space не ускоряет");
}

void test_fast_key_without_caps_passes() {
    Harness h;
    ka::MouseSettings s;
    s.fast_keys = {Key::RightAlt};
    h.r.set_mouse_settings(s);
    check(!h.down(Key::RightAlt), "RightAlt без Caps проходит");
    check(!h.up(Key::RightAlt));
}

void test_fast_key_held_before_caps_counts() {
    Harness h;
    ka::MouseSettings s;
    s.fast_keys = {Key::RightAlt};
    h.r.set_mouse_settings(s);
    h.down(Key::RightAlt);
    h.down(Key::CapsLock);
    h.down(Key::D);
    h.tick(100);
    check_eq(h.out.take(), "Move(60,0)", "ускорение по физическому состоянию клавиши");
}

void test_fast_key_none_disables_boost() {
    Harness h;
    ka::MouseSettings s;
    s.fast_keys.clear();
    h.r.set_mouse_settings(s);
    h.down(Key::CapsLock);
    h.down(Key::D);
    check(!h.down(Key::Space, 0), "Space проходит как обычная клавиша");
    h.tick(100);
    check_eq(h.out.take(), "Move(35,0)", "ускорения нет");
}

// ─── Конфиг ────────────────────────────────────────────────────────────────

void test_config_parsing() {
    std::istringstream in(
        "# комментарий\n"
        "\n"
        "secret_sequence = abc9\n"
        "[full_layout_devices]\n"
        "046d:c52b\n"
        "  1234 : 5678  \n"
        "garbage\n"
        "zz:yy\n"
        "# 1111:2222\n");
    ka::Config cfg = ka::parse_config(in);
    check_eq(cfg.secret_sequence, "abc9", "secret_sequence");
    check(cfg.full_layout_devices.size() == 2, "два корректных устройства");
    check(cfg.full_layout_devices.count(ka::make_device_id(0x046d, 0xc52b)) == 1, "046d:c52b");
    check(cfg.full_layout_devices.count(ka::make_device_id(0x1234, 0x5678)) == 1, "1234:5678");
}

void test_config_defaults() {
    std::istringstream in("");
    ka::Config cfg = ka::parse_config(in);
    check_eq(cfg.secret_sequence, "1234", "secret_sequence по умолчанию");
    check(cfg.full_layout_devices.empty(), "список устройств пуст");
    check(cfg.mouse.speed == 350.0, "mouse_speed по умолчанию");
    check(cfg.mouse.fast_speed == 600.0, "mouse_fast_speed по умолчанию");
    check(cfg.mouse.invert_buttons, "инверсия кнопок включена по умолчанию");
    check(cfg.mouse.scroll_speed > 0, "scroll_speed по умолчанию положителен");
}

void test_config_mouse_settings() {
    std::istringstream in(
        "mouse_speed = 200\n"
        "mouse_fast_speed=450.5\n"
        "mouse_invert_buttons=false\n"
        "scroll_speed=2.5\n");
    ka::Config cfg = ka::parse_config(in);
    check(cfg.mouse.speed == 200.0, "mouse_speed");
    check(cfg.mouse.fast_speed == 450.5, "mouse_fast_speed");
    check(!cfg.mouse.invert_buttons, "mouse_invert_buttons=false");
    check(cfg.mouse.scroll_speed == 2.5, "scroll_speed");
}

void test_config_mouse_invalid_values_ignored() {
    std::istringstream in(
        "mouse_speed=abc\n"
        "mouse_fast_speed=-5\n"
        "scroll_speed=0\n"
        "mouse_invert_buttons=maybe\n");
    ka::Config cfg = ka::parse_config(in);
    check(cfg.mouse.speed == 350.0, "некорректная скорость игнорируется");
    check(cfg.mouse.fast_speed == 600.0, "отрицательная скорость игнорируется");
    check(cfg.mouse.scroll_speed == ka::MouseSettings{}.scroll_speed, "нулевой скролл игнорируется");
    check(cfg.mouse.invert_buttons, "некорректный bool игнорируется");
}

void test_config_fast_key() {
    using ka::Key;
    auto parse = [](const char* v) {
        std::istringstream in(std::string("mouse_fast_key=") + v + "\n");
        return ka::parse_config(in).mouse.fast_keys;
    };
    check(parse("Space") == std::set<Key>{Key::Space}, "Space");
    check(parse("g") == std::set<Key>{Key::G}, "буква, регистр не важен");
    check(parse("G") == std::set<Key>{Key::G}, "буква заглавная");
    check(parse("RightAlt") == std::set<Key>{Key::RightAlt}, "RightAlt");
    check(parse("right alt") == std::set<Key>{Key::RightAlt}, "пробел в имени");
    check(parse("Left_Alt") == std::set<Key>{Key::LeftAlt}, "подчёркивание в имени");
    check(parse("ralt") == std::set<Key>{Key::RightAlt}, "псевдоним ralt");
    check(parse("alt") == (std::set<Key>{Key::LeftAlt, Key::RightAlt}), "alt = обе");
    check(parse("LeftAlt, RightShift") == (std::set<Key>{Key::LeftAlt, Key::RightShift}), "список");
    check(parse("RightMeta") == std::set<Key>{Key::RightMeta}, "правый Win");
    check(parse("Menu") == std::set<Key>{Key::Menu}, "Menu");
    check(parse("F9") == std::set<Key>{Key::F9}, "F9");
    check(parse("5") == std::set<Key>{Key::Num5}, "цифра");
    check(parse("/") == std::set<Key>{Key::Slash}, "слэш");
    check(parse("none").empty(), "none — без ускорения");
}

void test_config_fast_key_invalid_ignored() {
    using ka::Key;
    const std::set<Key> def{Key::Space};
    auto parse = [](const char* v) {
        std::istringstream in(std::string("mouse_fast_key=") + v + "\n");
        return ka::parse_config(in).mouse.fast_keys;
    };
    check(parse("banana") == def, "неизвестное имя игнорируется");
    check(parse("") == def, "пустое значение игнорируется");
    check(parse("W") == def, "W занята управлением");
    check(parse("e") == def, "E занята управлением");
    check(parse("CapsLock") == def, "Caps нельзя");
    check(parse("g, banana") == def, "одно плохое имя — весь список игнорируется");
}

}  // namespace

int main() {
    test_caps_is_swallowed();
    test_caps_nav();
    test_nav_without_caps_passes();
    test_nav_repeat_is_forwarded();
    test_caps_released_before_nav_key();
    test_shift_backspace_is_delete();
    test_shift_released_before_backspace();
    test_plain_backspace_passes();
    test_backspace_pressed_before_shift_stays_backspace();
    test_caps_backspace_word_delete_throttled();
    test_full_layout_disabled_on_base_devices();
    test_full_layout_media_keys();
    test_full_layout_key_swaps();
    test_full_layout_caps_restores_up_and_slash();
    test_full_layout_alt_becomes_alt_rctrl();
    test_full_layout_alt_space_is_super_space();
    test_fast_key_custom_letter();
    test_fast_key_right_alt_and_ghost_free_order();
    test_fast_key_multiple_keys();
    test_fast_key_not_special_when_not_configured();
    test_fast_key_without_caps_passes();
    test_fast_key_held_before_caps_counts();
    test_fast_key_none_disables_boost();
    test_config_parsing();
    test_config_defaults();
    test_caps_clipboard();
    test_clipboard_without_caps_passes();
    test_clipboard_key_held_before_caps_passes();
    test_clipboard_up_after_caps_released_is_swallowed();
    test_clipboard_with_physical_ctrl();
    test_mouse_move_speed();
    test_mouse_move_directions();
    test_mouse_subpixel_accumulation();
    test_mouse_fast_with_space();
    test_mouse_diagonal_not_faster();
    test_mouse_opposite_keys_cancel();
    test_mouse_up_integrates_to_event_time();
    test_mouse_custom_speeds();
    test_mouse_stops_when_caps_released();
    test_mouse_repeat_does_not_double_move();
    test_mouse_keys_without_caps_pass();
    test_mouse_key_held_before_caps_passes();
    test_mouse_buttons_inverted_default();
    test_mouse_buttons_not_inverted();
    test_mouse_button_hold_and_repeat();
    test_mouse_button_released_with_caps();
    test_mouse_scroll();
    test_mouse_scroll_smooth_accumulates();
    test_mouse_scroll_both_keys_cancel();
    test_mouse_scroll_stops_when_caps_released();
    test_mouse_tick_gap_is_clamped();
    test_mouse_works_in_full_layout();
    test_config_mouse_settings();
    test_config_mouse_invalid_values_ignored();
    test_config_fast_key();
    test_config_fast_key_invalid_ignored();

    if (g_failures == 0) printf("все тесты прошли\n");
    return g_failures == 0 ? 0 : 1;
}