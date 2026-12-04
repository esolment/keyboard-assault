#include <linux/input.h>
#include <linux/uinput.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/epoll.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <dirent.h>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <algorithm>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include "core/config.h"
#include "core/remapper.h"
#include "keymap.h"

#define INPUT_DIR "/dev/input"

const std::map<int, char> KEY_CHAR = {
    {KEY_0,'0'},{KEY_1,'1'},{KEY_2,'2'},{KEY_3,'3'},{KEY_4,'4'},
    {KEY_5,'5'},{KEY_6,'6'},{KEY_7,'7'},{KEY_8,'8'},{KEY_9,'9'},
    {KEY_A,'a'},{KEY_B,'b'},{KEY_C,'c'},{KEY_D,'d'},{KEY_E,'e'},
    {KEY_F,'f'},{KEY_G,'g'},{KEY_H,'h'},{KEY_I,'i'},{KEY_J,'j'},
    {KEY_K,'k'},{KEY_L,'l'},{KEY_M,'m'},{KEY_N,'n'},{KEY_O,'o'},
    {KEY_P,'p'},{KEY_Q,'q'},{KEY_R,'r'},{KEY_S,'s'},{KEY_T,'t'},
    {KEY_U,'u'},{KEY_V,'v'},{KEY_W,'w'},{KEY_X,'x'},{KEY_Y,'y'},
    {KEY_Z,'z'},
};

int ui_fd = -1;
ka::Config g_cfg;

// ─── Конфиг ────────────────────────────────────────────────────────────────

std::string config_path() {
    const char* xdg = getenv("XDG_CONFIG_HOME");
    if (xdg && *xdg)
        return std::string(xdg) + "/keyboard-assault/config.ini";
    const char* home = getenv("HOME");
    if (home && *home)
        return std::string(home) + "/.config/keyboard-assault/config.ini";
    return "/etc/keyboard-assault/config.ini";
}

// Если файла нет — работаем со значениями по умолчанию.
ka::Config load_config() {
    std::string path = config_path();
    std::ifstream f(path);
    if (!f.is_open()) {
        fprintf(stderr,
            "keyboard-assault: конфиг не найден (%s), использую значения по умолчанию.\n"
            "Создайте файл со списком vendor:product ID для полного набора функций.\n",
            path.c_str());
        return ka::Config{};
    }
    return ka::parse_config(f);
}

// ─── Вывод через uinput ────────────────────────────────────────────────────

void emit(int type, int code, int value) {
    struct input_event ev{};
    ev.type  = type;
    ev.code  = code;
    ev.value = value;
    write(ui_fd, &ev, sizeof(ev));
}

void syn() { emit(EV_SYN, SYN_REPORT, 0); }

// Реализация ka::Output: события ядра превращаются в события uinput.
class UinputOutput : public ka::Output {
public:
    void send(ka::Key key, ka::Action action) override {
        emit(EV_KEY, ka::to_linux_code(key), ka::evdev_value(action));
        syn();
    }

    // Весь пакет — один SYN_REPORT.
    void send_frame(std::initializer_list<ka::KeyAction> actions) override {
        for (const ka::KeyAction& a : actions)
            emit(EV_KEY, ka::to_linux_code(a.key), ka::evdev_value(a.action));
        syn();
    }
};

// Монотонное время в миллисекундах (переполнение 32 бит безопасно).
uint32_t now_ms() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<uint32_t>(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
}

// Сбрасываем все клавиши именно на виртуальном устройстве (uinput),
// чтобы при дисконнекте физической клавиатуры не залипали обычные буквы.
void release_all_virtual_keys() {
    for (int i = 0; i < KEY_MAX; i++) {
        emit(EV_KEY, i, 0);
    }
    syn();
}

bool is_keyboard(int fd) {
    unsigned char evbit[EV_MAX / 8 + 1]   = {};
    unsigned char keybit[KEY_MAX / 8 + 1] = {};
    ioctl(fd, EVIOCGBIT(0, sizeof(evbit)), evbit);
    ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keybit)), keybit);
    bool has_ev_key = evbit[EV_KEY / 8] & (1 << (EV_KEY % 8));
    bool has_key_a  = keybit[KEY_A / 8]  & (1 << (KEY_A  % 8));
    return has_ev_key && has_key_a;
}

// Возвращает vendor<<16 | product для устройства, либо 0 при ошибке.
uint32_t get_device_id(int fd) {
    struct input_id id{};
    if (ioctl(fd, EVIOCGID, &id) < 0) return 0;
    return ka::make_device_id(id.vendor, id.product);
}

std::vector<std::string> get_event_devices() {
    std::vector<std::string> result;
    DIR* dir = opendir(INPUT_DIR);
    if (!dir) return result;
    struct dirent* ent;
    while ((ent = readdir(dir)) != nullptr) {
        std::string name = ent->d_name;
        if (name.rfind("event", 0) == 0)
            result.push_back(std::string(INPUT_DIR) + "/" + name);
    }
    closedir(dir);
    std::sort(result.begin(), result.end());
    return result;
}

int setup_uinput() {
    int fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK);
    if (fd < 0) { perror("open uinput"); return -1; }

    ioctl(fd, UI_SET_EVBIT, EV_KEY);
    ioctl(fd, UI_SET_EVBIT, EV_SYN);
    for (int i = 0; i < KEY_MAX; i++)
        ioctl(fd, UI_SET_KEYBIT, i);

    struct uinput_setup usetup{};
    usetup.id.bustype = BUS_USB;
    usetup.id.vendor  = 0x1234;
    usetup.id.product = 0x5678;
    strcpy(usetup.name, "virtual-keyboard");
    ioctl(fd, UI_DEV_SETUP, &usetup);
    ioctl(fd, UI_DEV_CREATE);
    return fd;
}

void release_all_keys(int dev_fd) {
    unsigned char keystate[KEY_MAX / 8 + 1] = {};
    if (ioctl(dev_fd, EVIOCGKEY(sizeof(keystate)), keystate) < 0)
        return;
    for (int i = 0; i < KEY_MAX; i++) {
        if (keystate[i / 8] & (1 << (i % 8))) {
            emit(EV_KEY, i, 0);
            syn();
        }
    }
}

// Ждёт ввода секретной последовательности на любой клавиатуре и
// возвращает путь к устройству, на котором она была введена.
std::string detect_keyboard() {
    struct DevState {
        std::string path;
        int fd;
        std::string buf;
    };
    std::vector<DevState> devs;

    auto rescan = [&]() {
        for (auto& d : devs) close(d.fd);
        devs.clear();
        for (auto& path : get_event_devices()) {
            int fd = open(path.c_str(), O_RDONLY | O_NONBLOCK);
            if (fd < 0) continue;
            if (!is_keyboard(fd)) { close(fd); continue; }
            devs.push_back({path, fd, ""});
        }
    };

    rescan();

    int ino    = inotify_init1(IN_NONBLOCK);
    int ino_wd = inotify_add_watch(ino, INPUT_DIR, IN_CREATE | IN_DELETE);

    auto make_epoll = [&]() {
        int ep = epoll_create1(0);
        struct epoll_event ev{};
        ev.events = EPOLLIN;
        for (auto& d : devs) {
            ev.data.fd = d.fd;
            epoll_ctl(ep, EPOLL_CTL_ADD, d.fd, &ev);
        }
        ev.data.fd = ino;
        epoll_ctl(ep, EPOLL_CTL_ADD, ino, &ev);
        return ep;
    };

    int ep = make_epoll();
    std::string found;
    int found_last_keycode = -1;
    const std::string& seq = g_cfg.secret_sequence;
    struct epoll_event events[32];
    struct input_event ie;

    while (found.empty()) {
        int n = epoll_wait(ep, events, 32, 2000);

        char ibuf[4096];
        if (read(ino, ibuf, sizeof(ibuf)) > 0) {
            usleep(100000);
            close(ep);
            rescan();
            ep = make_epoll();
            continue;
        }

        if (n <= 0) continue;

        for (int i = 0; i < n && found.empty(); i++) {
            int efd = events[i].data.fd;
            if (efd == ino) continue;

            DevState* ds = nullptr;
            for (auto& d : devs) {
                if (d.fd == efd) { ds = &d; break; }
            }
            if (!ds) continue;

            while (read(efd, &ie, sizeof(ie)) > 0) {
                if (ie.type != EV_KEY || ie.value != 1) continue;

                auto it = KEY_CHAR.find(ie.code);
                if (it == KEY_CHAR.end()) {
                    ds->buf.clear();
                    continue;
                }

                ds->buf += it->second;
                if (ds->buf.size() > seq.size())
                    ds->buf = ds->buf.substr(ds->buf.size() - seq.size());

                if (ds->buf == seq) {
                    found = ds->path;
                    found_last_keycode = ie.code;
                    break;
                }
            }
        }
    }

    if (found_last_keycode != -1) {
        bool got_keyup = false;
        while (!got_keyup) {
            int n = epoll_wait(ep, events, 32, 1000);
            if (n <= 0) break;
            for (int i = 0; i < n && !got_keyup; i++) {
                int efd = events[i].data.fd;
                if (efd == ino) continue;
                while (read(efd, &ie, sizeof(ie)) > 0) {
                    if (ie.type == EV_KEY && ie.code == found_last_keycode && ie.value == 0) {
                        got_keyup = true;
                        break;
                    }
                }
            }
        }
    }

    for (auto& d : devs) close(d.fd);
    inotify_rm_watch(ino, ino_wd);
    close(ino);
    close(ep);
    return found;
}

bool run_keyboard(const std::string& path) {
    int dev_fd = open(path.c_str(), O_RDONLY | O_NONBLOCK);
    if (dev_fd < 0) { perror("open device"); return false; }

    if (ioctl(dev_fd, EVIOCGRAB, 1) < 0) {
        perror("grab"); close(dev_fd); return false;
    }

    release_all_keys(dev_fd);

    char name[256] = {};
    ioctl(dev_fd, EVIOCGNAME(sizeof(name)), name);

    uint32_t dev_id = get_device_id(dev_fd);
    bool full_layout = g_cfg.full_layout_devices.count(dev_id) > 0;

    fprintf(stderr, "keyboard-assault: устройство '%s' (id=%04x:%04x) — режим: %s\n",
            name, (dev_id >> 16) & 0xFFFF, dev_id & 0xFFFF,
            full_layout ? "полный (split)" : "базовый");

    int ep = epoll_create1(0);
    struct epoll_event ev{};
    ev.events  = EPOLLIN;
    ev.data.fd = dev_fd;
    epoll_ctl(ep, EPOLL_CTL_ADD, dev_fd, &ev);

    UinputOutput output;
    ka::Remapper remapper(output);
    remapper.set_full_layout(full_layout);

    struct epoll_event events[16];
    struct input_event ie;
    bool disconnected = false;

    while (!disconnected) {
        int n = epoll_wait(ep, events, 16, -1);
        if (n < 0) break;

        for (int i = 0; i < n && !disconnected; i++) {
            if (events[i].events & (EPOLLHUP | EPOLLERR)) {
                disconnected = true;
                break;
            }

            ssize_t r;
            while ((r = read(dev_fd, &ie, sizeof(ie))) > 0) {
                if (ie.type != EV_KEY) continue;

                ka::KeyEvent ke{
                    ka::from_linux_code(ie.code),
                    ka::action_from_evdev_value(ie.value),
                    now_ms(),
                };

                // Ядро не занялось событием — пропускаем как есть.
                if (!remapper.handle(ke)) {
                    emit(ie.type, ie.code, ie.value);
                    syn();
                }
            }

            if (r == 0 || (r < 0 && errno != EAGAIN && errno != EINTR)) {
                disconnected = true;
            }
        }
    }

    // Сбрасываем виртуальное устройство при любом дисконнекте, иначе
    // последняя нажатая клавиша залипает до следующего нажатия.
    release_all_virtual_keys();

    ioctl(dev_fd, EVIOCGRAB, 0);
    close(dev_fd);
    close(ep);
    return true;
}

int main() {
    g_cfg = load_config();

    ui_fd = setup_uinput();
    if (ui_fd < 0) return 1;

    usleep(200000);

    while (true) {
        std::string path = detect_keyboard();
        if (!path.empty())
            run_keyboard(path);
    }

    ioctl(ui_fd, UI_DEV_DESTROY);
    close(ui_fd);
    return 0;
}
