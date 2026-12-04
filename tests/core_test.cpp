// Тесты ядра. Не требуют ни uinput, ни WinAPI: платформа подменяется
// записывающим Output, время задаётся вручную.
//
// Сборка вручную:  g++ -std=c++17 -I. tests/core_test.cpp core/*.cpp -o core_test

#include <cstdio>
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

    check(!h.down(Key::A), "Caps+A не трогаем");
    h.up(Key::A);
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
    test_config_parsing();
    test_config_defaults();

    if (g_failures == 0) printf("все тесты прошли\n");
    return g_failures == 0 ? 0 : 1;
}
