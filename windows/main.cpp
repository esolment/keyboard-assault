/*
 * main.cpp — Windows keyboard remapper
 *
 * Перехватывает ввод со всех клавиатур через WH_KEYBOARD_LL.
 * Raw Input используется только для определения vendor:product ID
 * устройства, с которого пришло последнее нажатие (WH_KEYBOARD_LL
 * этого не даёт), чтобы выбрать набор функций по конфигу.
 *
 * Вся логика ремаппинга живёт в core/ (общая с Linux); здесь только
 * платформенная обвязка: хук, Raw Input, SendInput, путь к конфигу.
 *
 * Права администратора не требуются.
 */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdint>
#include <fstream>
#include <map>
#include <string>

#include "core/config.h"
#include "core/remapper.h"
#include "keymap.h"

// ─── Глобальное состояние ───────────────────────────────────────────────────
static HHOOK g_hook = nullptr;
static ka::Config g_cfg;

// Устройство, с которого пришло последнее физическое нажатие
// (заполняется через Raw Input, читается в LL-хуке).
static bool g_last_full_layout = false;

// ─── Конфиг ─────────────────────────────────────────────────────────────────
// config.ini лежит рядом с exe.
static std::string config_path() {
    char buf[MAX_PATH];
    DWORD n = GetModuleFileNameA(nullptr, buf, MAX_PATH);
    std::string exe = (n > 0) ? std::string(buf, n) : "keyboard_remap.exe";
    size_t slash = exe.find_last_of("\\/");
    std::string dir = (slash == std::string::npos) ? "." : exe.substr(0, slash);
    return dir + "\\config.ini";
}

static ka::Config load_config() {
    std::ifstream f(config_path());
    // Нет консоли в GUI-режиме — без файла просто работаем с дефолтом.
    if (!f.is_open()) return ka::Config{};
    return ka::parse_config(f);
}

// Кэш: HANDLE устройства Raw Input → vendor<<16|product
static std::map<HANDLE, uint32_t> g_device_id_cache;

// ─── Определение vendor:product устройства через Raw Input ────────────────
static uint32_t query_device_id(HANDLE hDevice) {
    auto cached = g_device_id_cache.find(hDevice);
    if (cached != g_device_id_cache.end())
        return cached->second;

    RID_DEVICE_INFO info{};
    info.cbSize = sizeof(info);
    UINT size = sizeof(info);
    uint32_t id = 0;

    if (GetRawInputDeviceInfoA(hDevice, RIDI_DEVICEINFO, &info, &size) > 0 &&
        info.dwType == RIM_TYPEKEYBOARD) {
        id = ka::make_device_id(static_cast<uint16_t>(info.hid.dwVendorId),
                                static_cast<uint16_t>(info.hid.dwProductId));
    }

    g_device_id_cache[hDevice] = id;
    return id;
}

// Скрытое окно только для получения WM_INPUT и WM_TIMER сообщений.
static HWND g_msg_window = nullptr;

// Таймер эмуляции мыши (движение и скролл идут по времени).
static constexpr UINT_PTR kMouseTimerId = 1;
static bool g_timer_on = false;
static void on_mouse_timer();  // определена ниже, после g_remapper

static LRESULT CALLBACK RawInputWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_TIMER && wParam == kMouseTimerId) {
        on_mouse_timer();
        return 0;
    }
    if (msg == WM_INPUT) {
        UINT size = 0;
        GetRawInputData(reinterpret_cast<HRAWINPUT>(lParam), RID_INPUT, nullptr, &size, sizeof(RAWINPUTHEADER));
        if (size > 0 && size < 1024) {
            BYTE buf[1024];
            if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lParam), RID_INPUT, buf, &size, sizeof(RAWINPUTHEADER)) == size) {
                RAWINPUT* raw = reinterpret_cast<RAWINPUT*>(buf);
                if (raw->header.dwType == RIM_TYPEKEYBOARD) {
                    uint32_t id = query_device_id(raw->header.hDevice);
                    g_last_full_layout = g_cfg.full_layout_devices.count(id) > 0;
                }
            }
        }
        return 0;
    }
    return DefWindowProc(hwnd, msg, wParam, lParam);
}

static bool init_raw_input(HINSTANCE hInst) {
    WNDCLASSA wc{};
    wc.lpfnWndProc   = RawInputWndProc;
    wc.hInstance     = hInst;
    wc.lpszClassName = "KeyboardRemapRawInputWnd";
    RegisterClassA(&wc);

    g_msg_window = CreateWindowA("KeyboardRemapRawInputWnd", "", 0, 0, 0, 0, 0,
                                  HWND_MESSAGE, nullptr, hInst, nullptr);
    if (!g_msg_window) return false;

    RAWINPUTDEVICE rid{};
    rid.usUsagePage = 0x01; // Generic Desktop
    rid.usUsage     = 0x06; // Keyboard
    rid.dwFlags     = RIDEV_INPUTSINK;
    rid.hwndTarget  = g_msg_window;
    return RegisterRawInputDevices(&rid, 1, sizeof(rid)) == TRUE;
}

// ─── Вывод через SendInput ──────────────────────────────────────────────────
static void send_vk(DWORD vk, bool down)
{
    // Extended-клавиши: для них SendInput требует KEYEVENTF_EXTENDEDKEY.
    // Добавляя в keys.def новую клавишу из этой группы, допишите её сюда.
    bool ext = (vk == VK_UP || vk == VK_DOWN || vk == VK_LEFT || vk == VK_RIGHT ||
                vk == VK_HOME || vk == VK_END || vk == VK_DELETE ||
                vk == VK_INSERT || vk == VK_PRIOR || vk == VK_NEXT ||
                vk == VK_RCONTROL || vk == VK_RMENU ||
                vk == VK_LWIN || vk == VK_RWIN || vk == VK_APPS ||
                vk == VK_VOLUME_MUTE || vk == VK_VOLUME_DOWN || vk == VK_VOLUME_UP);
    INPUT inp{};
    inp.type       = INPUT_KEYBOARD;
    inp.ki.wVk     = (WORD)vk;
    inp.ki.dwFlags = (down ? 0 : KEYEVENTF_KEYUP)
                   | (ext  ? KEYEVENTF_EXTENDEDKEY : 0);
    SendInput(1, &inp, sizeof(INPUT));
}

// Реализация ka::Output: события ядра превращаются в SendInput.
// Автоповтор (Action::Repeat) на Windows — это просто ещё одно нажатие.
class SendInputOutput : public ka::Output {
public:
    void send(ka::Key key, ka::Action action) override {
        send_vk(ka::to_vk(key), ka::is_down(action));
    }

    // Точное смещение в пикселях через SetCursorPos: SendInput с
    // MOUSEEVENTF_MOVE прошёл бы через ускорение указателя Windows и
    // скорость в px/с не соблюдалась бы.
    void move_mouse(int dx, int dy) override {
        POINT p;
        if (GetCursorPos(&p)) SetCursorPos(p.x + dx, p.y + dy);
    }

    void mouse_button(ka::MouseButton button, ka::Action action) override {
        const bool down = ka::is_down(action);
        INPUT inp{};
        inp.type = INPUT_MOUSE;
        if (button == ka::MouseButton::Left)
            inp.mi.dwFlags = down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP;
        else
            inp.mi.dwFlags = down ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_RIGHTUP;
        SendInput(1, &inp, sizeof(INPUT));
    }

    // WHEEL_DELTA (120) = один щелчок; меньшие значения — плавный скролл.
    void scroll(int units) override {
        INPUT inp{};
        inp.type          = INPUT_MOUSE;
        inp.mi.dwFlags    = MOUSEEVENTF_WHEEL;
        inp.mi.mouseData  = static_cast<DWORD>(units);
        SendInput(1, &inp, sizeof(INPUT));
    }
};

static SendInputOutput g_output;
static ka::Remapper    g_remapper(g_output);

// Таймер работает только пока идёт движение или скролл.
static void update_mouse_timer() {
    const bool need = g_remapper.needs_tick();
    if (need && !g_timer_on) {
        g_timer_on = SetTimer(g_msg_window, kMouseTimerId, 10, nullptr) != 0;
    } else if (!need && g_timer_on) {
        KillTimer(g_msg_window, kMouseTimerId);
        g_timer_on = false;
    }
}

static void on_mouse_timer() {
    g_remapper.tick(GetTickCount());
    update_mouse_timer();
}

// ─── LL Keyboard Hook ───────────────────────────────────────────────────────
static LRESULT CALLBACK LowLevelKeyboardProc(int nCode, WPARAM wParam, LPARAM lParam)
{
    if (nCode < 0)
        return CallNextHookEx(g_hook, nCode, wParam, lParam);

    auto* kb   = reinterpret_cast<KBDLLHOOKSTRUCT*>(lParam);
    bool  down = (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN);

    // Пропускаем события от нашего же SendInput
    if (kb->flags & LLKHF_INJECTED)
        return CallNextHookEx(g_hook, nCode, wParam, lParam);

    // Набор функций зависит от устройства, с которого пришло нажатие.
    g_remapper.set_full_layout(g_last_full_layout);

    ka::KeyEvent ke{
        ka::from_vk(kb->vkCode),
        down ? ka::Action::Down : ka::Action::Up,
        static_cast<uint32_t>(kb->time),
    };

    // Ядро поглотило событие — в систему оно не уходит.
    const bool handled = g_remapper.handle(ke);
    update_mouse_timer();
    if (handled)
        return 1;

    return CallNextHookEx(g_hook, nCode, wParam, lParam);
}

// ─── main ───────────────────────────────────────────────────────────────────
int WINAPI WinMain(HINSTANCE hInst, HINSTANCE, LPSTR, int)
{
    // Физические пиксели: иначе при масштабировании экрана SetCursorPos
    // работает в виртуальных координатах.
    SetProcessDPIAware();

    g_cfg = load_config();
    g_remapper.set_mouse_settings(g_cfg.mouse);

    if (!init_raw_input(hInst))
        return 1;

    g_hook = SetWindowsHookEx(WH_KEYBOARD_LL, LowLevelKeyboardProc, nullptr, 0);
    if (!g_hook) return 1;

    MSG msg;
    while (GetMessage(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    UnhookWindowsHookEx(g_hook);
    return 0;
}