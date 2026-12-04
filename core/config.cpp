#include "config.h"

#include <cstdlib>

#include "key.h"

namespace ka {

namespace {

std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

}  // namespace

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
    }

    return cfg;
}

}  // namespace ka
