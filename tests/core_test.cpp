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
// Мышь: "Move(dx,dy)", "LMB+"/"LMB-", "RMB+"/"RMB-", "Scroll(units)", лампочка "LED+"/"LED-".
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
    void set_mouse_indicator(bool on) override { add(on ? "LED+" : "LED-"); }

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
    check(parse("W").empty(), "W занята движением: ускорение отключено");
    check(parse("e").empty(), "E занята кликом: ускорение отключено");
    check(parse("CapsLock") == def, "Caps нельзя");
    check(parse("g, banana") == def, "одно плохое имя — весь список игнорируется");
}

// ─── Настраиваемые сочетания ───────────────────────────────────────────────

void test_caps_undo_default() {
    Harness h;
    h.down(Key::CapsLock);
    check(h.down(Key::Z)); check(h.up(Key::Z));
    check_eq(h.out.take(), "[LeftCtrl+ Z+ Z- LeftCtrl-]", "Caps+Z → Ctrl+Z");
}

void test_rebind_nav() {
    Harness h;
    ka::KeyBindings b;
    b.nav_up = Key::T;
    b.nav_left = Key::None;
    h.r.set_key_bindings(b);
    h.down(Key::CapsLock);
    check(h.down(Key::T), "Caps+T теперь вверх");
    check_eq(h.out.take(), "Up+", "Caps+T → Up");
    h.up(Key::T);
    h.out.take();
    check(!h.down(Key::I), "старая клавиша I больше не навигация");
    check(!h.down(Key::J), "none: Caps+J проходит");
    check_eq(h.out.take(), "", "ничего не отправлено");
}

void test_rebind_clipboard() {
    Harness h;
    ka::KeyBindings b;
    b.copy = Key::B;
    b.paste = Key::None;
    b.undo = Key::None;
    h.r.set_key_bindings(b);
    h.down(Key::CapsLock);
    check(h.down(Key::B));
    check_eq(h.out.take(), "[LeftCtrl+ C+ C- LeftCtrl-]", "Caps+B → Ctrl+C");
    check(!h.down(Key::C), "C больше не копирование");
    check(!h.down(Key::V), "none: Caps+V проходит");
    check(!h.down(Key::Z), "none: Caps+Z проходит");
}

void test_rebind_word_delete() {
    Harness h;
    ka::KeyBindings b;
    b.word_delete = Key::Delete;
    h.r.set_key_bindings(b);
    h.down(Key::CapsLock);
    check(h.down(Key::Delete));
    check_eq(h.out.take(), "[LeftCtrl+ Backspace+ Backspace- LeftCtrl-]", "Caps+Delete → Ctrl+Backspace");
    check(h.up(Key::Delete), "up поглощён");
    check(!h.down(Key::Backspace), "Backspace больше не удаляет слово");
}

void test_word_delete_none() {
    Harness h;
    ka::KeyBindings b;
    b.word_delete = Key::None;
    h.r.set_key_bindings(b);
    h.down(Key::CapsLock);
    check(!h.down(Key::Backspace), "none: Caps+Backspace проходит");
    check_eq(h.out.take(), "", "ничего не отправлено");
}

void test_word_delete_up_swallowed() {
    Harness h;
    h.down(Key::CapsLock);
    h.down(Key::Backspace);
    h.out.take();
    check(h.up(Key::Backspace), "up Backspace поглощён");
    check_eq(h.out.take(), "", "ничего не отправлено");
}

void test_rebind_mouse_keys() {
    Harness h;
    ka::KeyBindings b;
    b.mouse_up = Key::T;
    b.scroll_up = Key::None;
    h.r.set_key_bindings(b);
    h.down(Key::CapsLock);
    check(h.down(Key::T), "Caps+T — вверх");
    h.tick(100);
    check_eq(h.out.take(), "Move(0,-35)", "T двигает вверх");
    check(!h.down(Key::W, 0), "W больше не движение");
    h.up(Key::T, 0);
    check(!h.down(Key::R), "none: Caps+R проходит");
}

// ─── Вторая клавиша ЛКМ ────────────────────────────────────────────────────

void test_second_left_click_key() {
    Harness h;
    h.down(Key::CapsLock);
    check(h.down(Key::Semicolon), "Caps+; поглощена");
    check(h.up(Key::Semicolon));
    check_eq(h.out.take(), "LMB+ LMB-", "; — левый клик");
}

void test_two_left_keys_hold_button_until_both_released() {
    Harness h;
    h.down(Key::CapsLock);
    h.down(Key::E);
    h.down(Key::Semicolon);
    h.up(Key::E);
    check_eq(h.out.take(), "LMB+", "кнопка нажата один раз и держится");
    h.up(Key::Semicolon);
    check_eq(h.out.take(), "LMB-", "отпущена, когда отпущены обе клавиши");
}

void test_second_left_key_is_always_left() {
    Harness h;
    ka::MouseSettings s;
    s.invert_buttons = false;
    h.r.set_mouse_settings(s);
    h.down(Key::CapsLock);
    h.down(Key::E); h.up(Key::E);
    h.down(Key::Q); h.up(Key::Q);
    h.down(Key::Semicolon); h.up(Key::Semicolon);
    check_eq(h.out.take(), "RMB+ RMB- LMB+ LMB- LMB+ LMB-", "без инверсии ; остаётся левой");
}

void test_second_left_key_none() {
    Harness h;
    ka::KeyBindings b;
    b.click_left2 = Key::None;
    h.r.set_key_bindings(b);
    h.down(Key::CapsLock);
    check(!h.down(Key::Semicolon), "none: Caps+; проходит");
}

// ─── Турбо ─────────────────────────────────────────────────────────────────

void test_turbo_speed() {
    Harness h;
    ka::MouseSettings s;
    s.turbo_keys = {Key::Tab};
    s.turbo_speed = 2000;
    h.r.set_mouse_settings(s);
    h.down(Key::CapsLock);
    h.down(Key::D);
    check(h.down(Key::Tab, 0), "Caps+Tab поглощён");
    h.tick(100);
    check_eq(h.out.take(), "Move(200,0)", "турбо 2000 px/с");
    h.down(Key::Space, 0);
    h.tick(100);
    check_eq(h.out.take(), "Move(200,0)", "турбо приоритетнее обычного ускорения");
    h.up(Key::Tab, 0);
    h.tick(100);
    check_eq(h.out.take(), "Move(60,0)", "без турбо — обычное ускорение");
}

void test_turbo_disabled_by_default() {
    Harness h;
    h.down(Key::CapsLock);
    check(!h.down(Key::Tab), "по умолчанию Tab — обычная клавиша");
}

// ─── Режим переключения ────────────────────────────────────────────────────

struct ToggleHarness : Harness {
    ToggleHarness() {
        ka::MouseSettings s;
        s.toggle_mode = true;
        r.set_mouse_settings(s);
        ka::KeyBindings b;
        b.mouse_toggle = Key::T;
        r.set_key_bindings(b);
    }
    void toggle() { down(Key::CapsLock); down(Key::T); up(Key::T); up(Key::CapsLock); }
};

void test_toggle_caps_alone_does_not_enable() {
    ToggleHarness h;
    h.down(Key::CapsLock);
    check(!h.down(Key::D), "в режиме переключения Caps+D — обычная D");
    check(!h.r.needs_tick());
}

void test_toggle_on_off() {
    ToggleHarness h;
    h.down(Key::CapsLock);
    check(h.down(Key::T), "Caps+T поглощён");
    check(h.up(Key::T));
    check_eq(h.out.take(), "LED+", "лампочка включена");
    check(h.r.mouse_mode_on());
    h.up(Key::CapsLock);

    check(h.down(Key::D), "в режиме мыши D работает без Caps");
    check(h.r.needs_tick());
    h.tick(100);
    check_eq(h.out.take(), "Move(35,0)", "курсор движется");
    check(h.up(Key::D, 0));

    h.down(Key::CapsLock);
    h.down(Key::T); h.up(Key::T);
    check_eq(h.out.take(), "LED-", "лампочка выключена");
    check(!h.r.mouse_mode_on());
    h.up(Key::CapsLock);
    check(!h.down(Key::D), "после выключения D снова обычная");
    check(!h.r.needs_tick());
}

void test_toggle_key_without_caps_passes() {
    ToggleHarness h;
    check(!h.down(Key::T), "T без Caps проходит");
    check(!h.r.mouse_mode_on());
    check_eq(h.out.take(), "", "ничего не отправлено");
}

void test_toggle_key_up_swallowed_after_caps_release() {
    ToggleHarness h;
    h.down(Key::CapsLock);
    h.down(Key::T);
    h.up(Key::CapsLock);
    h.out.take();
    check(h.up(Key::T), "поздний up переключателя поглощён");
    check(h.r.mouse_mode_on(), "режим остался включённым");
}

void test_toggle_caps_release_keeps_mouse() {
    ToggleHarness h;
    h.toggle();
    h.out.take();
    h.down(Key::D);
    h.down(Key::CapsLock, 0);
    h.up(Key::CapsLock, 0);
    h.tick(100);
    check_eq(h.out.take(), "Move(35,0)", "отпускание Caps не останавливает мышь");
}

void test_toggle_off_releases_buttons() {
    ToggleHarness h;
    h.toggle();
    h.out.take();
    h.down(Key::E);
    h.out.take();
    h.down(Key::CapsLock);
    h.down(Key::T);
    check_eq(h.out.take(), "LMB- LED-", "кнопка отпущена при выключении режима");
    h.up(Key::T);
    h.up(Key::CapsLock);
    check(h.up(Key::E), "поздний up E поглощён");
    check_eq(h.out.take(), "", "второго отпускания нет");
}

void test_toggle_other_caps_combos_still_work() {
    ToggleHarness h;
    h.toggle();
    h.out.take();
    h.down(Key::CapsLock);
    check(h.down(Key::C), "Caps+C работает и в режиме мыши");
    check(h.down(Key::I), "навигация тоже");
    check_eq(h.out.take(), "[LeftCtrl+ C+ C- LeftCtrl-] Up+", "Ctrl+C и стрелка");
    h.up(Key::C);
    h.up(Key::I);
    h.up(Key::CapsLock);
    h.out.take();
    check(!h.down(Key::C), "C без Caps остаётся обычной");
}

void test_toggle_fast_key_without_caps() {
    ToggleHarness h;
    h.toggle();
    h.out.take();
    h.down(Key::D);
    check(h.down(Key::Space, 0), "Space поглощается в режиме мыши");
    h.tick(100);
    check_eq(h.out.take(), "Move(60,0)", "ускорение без Caps");
}

void test_toggle_scroll_and_buttons() {
    ToggleHarness h;
    h.toggle();
    h.out.take();
    h.down(Key::R);
    h.tick(100);
    check_eq(h.out.take(), "Scroll(120)", "скролл без Caps");
    h.up(Key::R, 0);
    h.down(Key::E); h.up(Key::E);
    check_eq(h.out.take(), "LMB+ LMB-", "клик без Caps");
}

void test_hold_mode_ignores_toggle_key() {
    Harness h;
    ka::KeyBindings b;
    b.mouse_toggle = Key::T;
    h.r.set_key_bindings(b);
    h.down(Key::CapsLock);
    check(!h.down(Key::T), "в режиме зажатия переключатель игнорируется");
    check_eq(h.out.take(), "", "лампочка не трогается");
}

void test_hold_mode_no_indicator() {
    Harness h;
    h.down(Key::CapsLock);
    h.down(Key::D);
    h.up(Key::D);
    h.up(Key::CapsLock);
    check(h.out.take().find("LED") == std::string::npos, "в режиме зажатия лампочка не используется");
}

// ─── Конфиг: привязки, режим, турбо ────────────────────────────────────────

void test_config_defaults_new() {
    std::istringstream in("");
    ka::Config c = ka::parse_config(in);
    check(c.keys.undo == ka::Key::Z, "undo по умолчанию Z");
    check(c.keys.click_left2 == ka::Key::Semicolon, "вторая ЛКМ по умолчанию ;");
    check(c.keys.mouse_toggle == ka::Key::None, "переключатель по умолчанию none");
    check(!c.mouse.toggle_mode, "режим по умолчанию — зажатие");
    check(c.mouse.turbo_keys.empty(), "турбо-клавиша по умолчанию none");
    check(c.mouse.turbo_speed == 0.0, "турбо-скорость по умолчанию none");
    check(c.mouse.led == "caps", "лампочка по умолчанию caps");
    check(c.warnings.empty(), "в пустом конфиге нет предупреждений");
}

void test_config_bindings() {
    std::istringstream in(
        "nav_up_key = T\n"
        "nav_left_key=none\n"
        "copy_key=b\n"
        "undo_key=NONE\n"
        "mouse_left_click_key2=;\n"
        "mouse_move_up_key=Up\n"
        "word_delete_key=Delete\n"
        "scroll_down_key=Right Alt\n");
    ka::Config c = ka::parse_config(in);
    check(c.keys.nav_up == ka::Key::T, "nav_up_key=T");
    check(c.keys.nav_left == ka::Key::None, "none");
    check(c.keys.copy == ka::Key::B, "copy_key=b");
    check(c.keys.undo == ka::Key::None, "undo none");
    check(c.keys.click_left2 == ka::Key::Semicolon, "; как символ");
    check(c.keys.mouse_up == ka::Key::Up, "mouse_move_up_key=Up");
    check(c.keys.word_delete == ka::Key::Delete, "word_delete_key=Delete");
    check(c.keys.scroll_down == ka::Key::RightAlt, "scroll_down_key=Right Alt");
    check(c.warnings.empty(), "корректный конфиг без предупреждений");
}

void test_config_symbol_keys() {
    ka::Key k;
    check(ka::parse_key(";", k) && k == ka::Key::Semicolon, ";");
    check(ka::parse_key("'", k) && k == ka::Key::Apostrophe, "'");
    check(ka::parse_key("[", k) && k == ka::Key::LeftBracket, "[");
    check(ka::parse_key("-", k) && k == ka::Key::Minus, "-");
    check(ka::parse_key("=", k) && k == ka::Key::Equal, "=");
    check(ka::parse_key("Period", k) && k == ka::Key::Period, "Period");
    check(ka::parse_key("Comma", k) && k == ka::Key::Comma, "Comma");
    check(ka::parse_key("Backslash", k) && k == ka::Key::Backslash, "Backslash");
    check(!ka::parse_key("alt", k), "alt — две клавиши, для одиночной привязки нельзя");
    check(!ka::parse_key("CapsLock", k), "CapsLock нельзя");
}

void test_config_binding_swap_has_no_conflict() {
    std::istringstream in("nav_up_key=J\nnav_left_key=I\n");
    ka::Config c = ka::parse_config(in);
    check(c.keys.nav_up == ka::Key::J && c.keys.nav_left == ka::Key::I, "клавиши можно поменять местами");
    check(c.warnings.empty(), "без предупреждений");
}

void test_config_binding_conflict() {
    std::istringstream in("nav_up_key=W\n");
    ka::Config c = ka::parse_config(in);
    check(c.keys.nav_up == ka::Key::W, "раньше стоящее сочетание сохраняет клавишу");
    check(c.keys.mouse_up == ka::Key::None, "позже стоящее отключено");
    check(!c.warnings.empty(), "есть предупреждение");
}

void test_config_binding_invalid_and_unknown() {
    std::istringstream in(
        "nav_up_key=banana\n"
        "copy_key=CapsLock\n"
        "no_such_option=1\n");
    ka::Config c = ka::parse_config(in);
    check(c.keys.nav_up == ka::Key::I, "неверное значение — остаётся по умолчанию");
    check(c.keys.copy == ka::Key::C, "CapsLock не принимается");
    check(c.warnings.size() == 3, "три предупреждения");
}

void test_config_mouse_mode_and_toggle() {
    std::istringstream in("mouse_mode = toggle\nmouse_toggle_key=Tab\nmouse_led=scrolllock\n");
    ka::Config c = ka::parse_config(in);
    check(c.mouse.toggle_mode, "mouse_mode=toggle");
    check(c.keys.mouse_toggle == ka::Key::Tab, "mouse_toggle_key");
    check(c.mouse.led == "scrolllock", "mouse_led");

    std::istringstream in2("mouse_mode=hold\n");
    check(!ka::parse_config(in2).mouse.toggle_mode, "mouse_mode=hold");

    std::istringstream in3("mouse_mode=sometimes\n");
    ka::Config c3 = ka::parse_config(in3);
    check(!c3.mouse.toggle_mode && c3.warnings.size() == 1, "неверный режим игнорируется с предупреждением");
}

void test_config_led_names() {
    std::istringstream in("mouse_led=input3::scrolllock\n");
    check(ka::parse_config(in).mouse.led == "input3::scrolllock", "имя sysfs-лампочки сохраняется как есть");
    std::istringstream in2("mouse_led=/sys/class/leds/foo/brightness\n");
    check(ka::parse_config(in2).mouse.led == "/sys/class/leds/foo/brightness", "путь");
    std::istringstream in3("mouse_led=none\n");
    check(ka::parse_config(in3).mouse.led == "none", "none");
}

void test_config_turbo() {
    std::istringstream in("mouse_turbo_key=Tab\nmouse_turbo_speed=2500\n");
    ka::Config c = ka::parse_config(in);
    check(c.mouse.turbo_keys == std::set<ka::Key>{ka::Key::Tab}, "mouse_turbo_key");
    check(c.mouse.turbo_speed == 2500.0, "mouse_turbo_speed");
    check(c.warnings.empty(), "без предупреждений");

    std::istringstream in2("mouse_turbo_key=Tab\n");
    ka::Config c2 = ka::parse_config(in2);
    check(c2.mouse.turbo_keys.empty(), "клавиша без скорости — турбо отключено");
    check(c2.warnings.size() == 1, "с предупреждением");

    std::istringstream in3("mouse_turbo_key=Tab\nmouse_turbo_speed=none\n");
    check(ka::parse_config(in3).mouse.turbo_keys.empty(), "скорость none — турбо отключено");

    std::istringstream in4("mouse_turbo_speed=-1\n");
    ka::Config c4 = ka::parse_config(in4);
    check(c4.mouse.turbo_speed == 0.0 && c4.warnings.size() == 1, "неверная скорость игнорируется");
}

void test_config_turbo_key_conflicts_with_fast() {
    std::istringstream in("mouse_turbo_key=Space\nmouse_turbo_speed=2000\n");
    ka::Config c = ka::parse_config(in);
    check(c.mouse.fast_keys.count(ka::Key::Space) == 1, "Space остаётся ускорением");
    check(c.mouse.turbo_keys.empty(), "турбо на ту же клавишу отключено");
    check(!c.warnings.empty(), "есть предупреждение");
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
    test_caps_undo_default();
    test_rebind_nav();
    test_rebind_clipboard();
    test_rebind_word_delete();
    test_word_delete_none();
    test_word_delete_up_swallowed();
    test_rebind_mouse_keys();
    test_second_left_click_key();
    test_two_left_keys_hold_button_until_both_released();
    test_second_left_key_is_always_left();
    test_second_left_key_none();
    test_turbo_speed();
    test_turbo_disabled_by_default();
    test_toggle_caps_alone_does_not_enable();
    test_toggle_on_off();
    test_toggle_key_without_caps_passes();
    test_toggle_key_up_swallowed_after_caps_release();
    test_toggle_caps_release_keeps_mouse();
    test_toggle_off_releases_buttons();
    test_toggle_other_caps_combos_still_work();
    test_toggle_fast_key_without_caps();
    test_toggle_scroll_and_buttons();
    test_hold_mode_ignores_toggle_key();
    test_hold_mode_no_indicator();
    test_config_defaults_new();
    test_config_bindings();
    test_config_symbol_keys();
    test_config_binding_swap_has_no_conflict();
    test_config_binding_conflict();
    test_config_binding_invalid_and_unknown();
    test_config_mouse_mode_and_toggle();
    test_config_led_names();
    test_config_turbo();
    test_config_turbo_key_conflicts_with_fast();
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