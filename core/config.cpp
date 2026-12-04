#include "config.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <map>
#include <vector>

#include "key.h"

namespace ka {

namespace {

std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

// Положительное конечное число; иначе false и out не меняется.
bool parse_positive_double(const std::string& s, double& out) {
    if (s.empty()) return false;
    char* endp = nullptr;
    double v = strtod(s.c_str(), &endp);
    if (*endp != '\0' || !std::isfinite(v) || v <= 0.0) return false;
    out = v;
    return true;
}

bool parse_bool(const std::string& s, bool& out) {
    std::string v = s;
    std::transform(v.begin(), v.end(), v.begin(),
                   [](unsigned char c) { return std::tolower(c); });
    if (v == "true" || v == "1" || v == "yes" || v == "on")  { out = true;  return true; }
    if (v == "false" || v == "0" || v == "no" || v == "off") { out = false; return true; }
    return false;
}

std::string normalize_name(const std::string& s) {
    std::string r;
    for (unsigned char c : s) {
        if (c == ' ' || c == '\t' || c == '_' || c == '-') continue;
        r += static_cast<char>(std::tolower(c));
    }
    return r;
}

// Имя клавиши (нормализованное) → одна или несколько клавиш.
const std::map<std::string, std::vector<Key>>& key_names() {
    static const std::map<std::string, std::vector<Key>> table = [] {
        std::map<std::string, std::vector<Key>> t;
#define KA_KEY(name, linux_code, win_vk) t[normalize_name(#name)] = {Key::name};
#include "keys.def"
#undef KA_KEY
        // Цифры можно писать просто «5».
        const Key digits[] = {Key::Num0, Key::Num1, Key::Num2, Key::Num3, Key::Num4,
                              Key::Num5, Key::Num6, Key::Num7, Key::Num8, Key::Num9};
        for (int i = 0; i < 10; i++) t[std::string(1, static_cast<char>('0' + i))] = {digits[i]};

        t["lalt"] = {Key::LeftAlt};      t["ralt"] = {Key::RightAlt};
        t["altgr"] = {Key::RightAlt};
        t["alt"]  = {Key::LeftAlt, Key::RightAlt};
        t["lctrl"] = t["lctl"] = t["leftcontrol"] = {Key::LeftCtrl};
        t["rctrl"] = t["rctl"] = t["rightcontrol"] = {Key::RightCtrl};
        t["ctrl"] = t["control"] = {Key::LeftCtrl, Key::RightCtrl};
        t["lshift"] = {Key::LeftShift};  t["rshift"] = {Key::RightShift};
        t["shift"] = {Key::LeftShift, Key::RightShift};
        t["lwin"] = t["lmeta"] = t["lsuper"] = {Key::LeftMeta};
        t["rwin"] = t["rmeta"] = t["rsuper"] = {Key::RightMeta};
        t["win"] = t["windows"] = t["super"] = t["meta"] = {Key::LeftMeta, Key::RightMeta};
        t["esc"] = {Key::Escape};        t["return"] = {Key::Enter};
        t["bksp"] = {Key::Backspace};    t["del"] = {Key::Delete};
        t["ins"] = {Key::Insert};        t["pgup"] = {Key::PageUp};
        t["pgdn"] = {Key::PageDown};     t["spacebar"] = {Key::Space};
        t["/"] = {Key::Slash};           t["apps"] = t["compose"] = {Key::Menu};
        return t;
    }();
    return table;
}

bool is_reserved_for_mouse(Key k) {
    switch (k) {
        case Key::CapsLock:
        case Key::W: case Key::A: case Key::S: case Key::D:
        case Key::E: case Key::Q: case Key::R: case Key::F:
            return true;
        default:
            return false;
    }
}

}  // namespace

bool parse_fast_keys(const std::string& value, std::set<Key>& out) {
    std::set<Key> result;
    size_t pos = 0;
    while (pos <= value.size()) {
        size_t comma = value.find(',', pos);
        std::string item = trim(value.substr(pos, comma == std::string::npos ? comma : comma - pos));
        pos = (comma == std::string::npos) ? value.size() + 1 : comma + 1;

        std::string name = normalize_name(item);
        if (name.empty()) return false;
        if (name == "none" || name == "off") continue;  // пустой набор

        auto it = key_names().find(name);
        if (it == key_names().end()) return false;
        for (Key k : it->second) {
            if (is_reserved_for_mouse(k)) return false;
            result.insert(k);
        }
    }
    out = result;
    return true;
}

bool parse_vendor_product(const std::string& line, uint32_t& out_device_id) {
    size_t colon = line.find(':');
    if (colon == std::string::npos) return false;
    std::string v = trim(line.substr(0, colon));
    std::string p = trim(line.substr(colon + 1));
    if (v.empty() || p.empty()) return false;
    char* endp = nullptr;
    long vend = strtol(v.c_str(), &endp, 16);
    if (*endp != '\0') return false;
    long prod = strtol(p.c_str(), &endp, 16);
    if (*endp != '\0') return false;
    out_device_id = make_device_id(static_cast<uint16_t>(vend), static_cast<uint16_t>(prod));
    return true;
}

Config parse_config(std::istream& in) {
    Config cfg;
    std::string line;
    bool in_devices_section = false;

    while (std::getline(in, line)) {
        std::string t = trim(line);
        if (t.empty() || t[0] == '#') continue;

        if (t[0] == '[') {
            in_devices_section = (t == "[full_layout_devices]");
            continue;
        }

        if (in_devices_section) {
            uint32_t id;
            if (parse_vendor_product(t, id))
                cfg.full_layout_devices.insert(id);
            continue;
        }

        size_t eq = t.find('=');
        if (eq == std::string::npos) continue;
        std::string key = trim(t.substr(0, eq));
        std::string val = trim(t.substr(eq + 1));

        if (key == "secret_sequence" && !val.empty())
            cfg.secret_sequence = val;
        else if (key == "mouse_speed")
            parse_positive_double(val, cfg.mouse.speed);
        else if (key == "mouse_fast_speed")
            parse_positive_double(val, cfg.mouse.fast_speed);
        else if (key == "mouse_invert_buttons")
            parse_bool(val, cfg.mouse.invert_buttons);
        else if (key == "mouse_fast_key")
            parse_fast_keys(val, cfg.mouse.fast_keys);
        else if (key == "scroll_speed")
            parse_positive_double(val, cfg.mouse.scroll_speed);
    }

    return cfg;
}

}  // namespace ka