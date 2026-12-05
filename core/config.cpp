#include "config.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <map>

namespace ka {

namespace {

std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

std::string lower(const std::string& s) {
    std::string r = s;
    std::transform(r.begin(), r.end(), r.begin(),
                   [](unsigned char c) { return std::tolower(c); });
    return r;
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
    std::string v = lower(s);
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
        t["apps"] = t["compose"] = {Key::Menu};
        t["semi"] = {Key::Semicolon};    t["quote"] = {Key::Apostrophe};
        t["lbracket"] = t["leftbrace"] = {Key::LeftBracket};
        t["rbracket"] = t["rightbrace"] = {Key::RightBracket};
        t["backtick"] = t["tilde"] = {Key::Grave};
        t["dot"] = {Key::Period};
        return t;
    }();
    return table;
}

// Клавиши-символы можно писать как есть. Проверяются до нормализации,
// потому что '-' при нормализации вырезается.
const std::map<std::string, Key>& symbol_names() {
    static const std::map<std::string, Key> t = {
        {";", Key::Semicolon},    {"'", Key::Apostrophe},
        {"[", Key::LeftBracket},  {"]", Key::RightBracket},
        {"\\", Key::Backslash},   {"`", Key::Grave},
        {"-", Key::Minus},        {"=", Key::Equal},
        {".", Key::Period},       {"/", Key::Slash},
    };
    return t;
}

// Имя клавиши для сообщений.
const char* key_label(Key k) {
    static const char* const names[] = {
        "None",
#define KA_KEY(name, linux_code, win_vk) #name,
#include "keys.def"
#undef KA_KEY
    };
    return names[static_cast<size_t>(k)];
}

// Параметр конфига ↔ поле KeyBindings. Порядок = приоритет при конфликтах:
// раньше стоящее сочетание клавишу сохраняет, позже стоящее отключается.
struct BindingDef {
    const char* name;
    Key KeyBindings::*field;
};

const BindingDef kBindingDefs[] = {
    {"nav_up_key",              &KeyBindings::nav_up},
    {"nav_left_key",            &KeyBindings::nav_left},
    {"nav_down_key",            &KeyBindings::nav_down},
    {"nav_right_key",           &KeyBindings::nav_right},
    {"nav_home_key",            &KeyBindings::nav_home},
    {"nav_end_key",             &KeyBindings::nav_end},
    {"word_delete_key",         &KeyBindings::word_delete},
    {"copy_key",                &KeyBindings::copy},
    {"paste_key",               &KeyBindings::paste},
    {"cut_key",                 &KeyBindings::cut},
    {"undo_key",                &KeyBindings::undo},
    {"mouse_move_up_key",       &KeyBindings::mouse_up},
    {"mouse_move_left_key",     &KeyBindings::mouse_left},
    {"mouse_move_down_key",     &KeyBindings::mouse_down},
    {"mouse_move_right_key",    &KeyBindings::mouse_right},
    {"mouse_left_click_key",    &KeyBindings::click_left},
    {"mouse_left_click_key2",   &KeyBindings::click_left2},
    {"mouse_right_click_key",   &KeyBindings::click_right},
    {"scroll_up_key",           &KeyBindings::scroll_up},
    {"scroll_down_key",         &KeyBindings::scroll_down},
    {"mouse_toggle_key",        &KeyBindings::mouse_toggle},
};

// Одна клавиша может выполнять только одну роль. При конфликте клавишу
// сохраняет та роль, что идёт раньше (сочетания → ускорение → турбо), остальные
// отключаются с предупреждением.
void resolve_conflicts(Config& cfg) {
    std::map<Key, std::string> owner;
    auto claim = [&](Key k, const std::string& who) {
        auto res = owner.emplace(k, who);
        if (res.second) return true;
        cfg.warnings.push_back(std::string("клавиша ") + key_label(k) + " уже занята (" +
                               res.first->second + "), для " + who + " она отключена");
        return false;
    };

    for (const BindingDef& d : kBindingDefs) {
        Key& k = cfg.keys.*(d.field);
        if (k != Key::None && !claim(k, d.name)) k = Key::None;
    }
    for (auto* set : {&cfg.mouse.fast_keys, &cfg.mouse.turbo_keys}) {
        const char* who = (set == &cfg.mouse.fast_keys) ? "mouse_fast_key" : "mouse_turbo_key";
        for (auto it = set->begin(); it != set->end();) {
            if (claim(*it, who)) ++it;
            else it = set->erase(it);
        }
    }
}

}  // namespace

bool parse_key_set(const std::string& value, std::set<Key>& out) {
    std::set<Key> result;
    size_t pos = 0;
    while (pos <= value.size()) {
        size_t comma = value.find(',', pos);
        std::string item = trim(value.substr(pos, comma == std::string::npos ? comma : comma - pos));
        pos = (comma == std::string::npos) ? value.size() + 1 : comma + 1;

        if (item.empty()) return false;

        auto sym = symbol_names().find(item);
        if (sym != symbol_names().end()) { result.insert(sym->second); continue; }

        std::string name = normalize_name(item);
        if (name.empty()) return false;
        if (name == "none" || name == "off") continue;  // пустой набор

        auto it = key_names().find(name);
        if (it == key_names().end()) return false;
        for (Key k : it->second) {
            if (k == Key::CapsLock) return false;  // Caps — сам модификатор
            result.insert(k);
        }
    }
    out = result;
    return true;
}

bool parse_key(const std::string& value, Key& out) {
    std::set<Key> keys;
    if (!parse_key_set(value, keys)) return false;
    if (keys.empty()) { out = Key::None; return true; }
    if (keys.size() != 1) return false;
    out = *keys.begin();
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
    int lineno = 0;

    auto warn = [&](const std::string& key, const std::string& val) {
        cfg.warnings.push_back("строка " + std::to_string(lineno) + ": неверное значение '" +
                               val + "' для " + key + ", используется значение по умолчанию");
    };

    while (std::getline(in, line)) {
        lineno++;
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

        if (key == "secret_sequence") {
            if (!val.empty()) cfg.secret_sequence = val;
        } else if (key == "mouse_speed") {
            if (!parse_positive_double(val, cfg.mouse.speed)) warn(key, val);
        } else if (key == "mouse_fast_speed") {
            if (!parse_positive_double(val, cfg.mouse.fast_speed)) warn(key, val);
        } else if (key == "mouse_turbo_speed") {
            if (lower(val) == "none") cfg.mouse.turbo_speed = 0.0;
            else if (!parse_positive_double(val, cfg.mouse.turbo_speed)) warn(key, val);
        } else if (key == "scroll_speed") {
            if (!parse_positive_double(val, cfg.mouse.scroll_speed)) warn(key, val);
        } else if (key == "mouse_invert_buttons") {
            if (!parse_bool(val, cfg.mouse.invert_buttons)) warn(key, val);
        } else if (key == "mouse_mode") {
            std::string v = lower(val);
            if (v == "hold")        cfg.mouse.toggle_mode = false;
            else if (v == "toggle") cfg.mouse.toggle_mode = true;
            else warn(key, val);
        } else if (key == "mouse_led") {
            if (!val.empty()) cfg.mouse.led = val;
            else warn(key, val);
        } else if (key == "mouse_fast_key") {
            if (!parse_key_set(val, cfg.mouse.fast_keys)) warn(key, val);
        } else if (key == "mouse_turbo_key") {
            if (!parse_key_set(val, cfg.mouse.turbo_keys)) warn(key, val);
        } else {
            bool known = false;
            for (const BindingDef& d : kBindingDefs) {
                if (key != d.name) continue;
                known = true;
                if (!parse_key(val, cfg.keys.*(d.field))) warn(key, val);
                break;
            }
            if (!known)
                cfg.warnings.push_back("строка " + std::to_string(lineno) +
                                       ": неизвестный параметр '" + key + "'");
        }
    }

    resolve_conflicts(cfg);

    // Турбо без скорости не работает — не перехватываем зря его клавиши.
    if (cfg.mouse.turbo_speed <= 0.0 && !cfg.mouse.turbo_keys.empty()) {
        cfg.warnings.push_back("mouse_turbo_key задан, но mouse_turbo_speed=none: турбо отключено");
        cfg.mouse.turbo_keys.clear();
    }

    return cfg;
}

}  // namespace ka