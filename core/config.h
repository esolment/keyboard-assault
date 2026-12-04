#pragma once
// Конфиг: формат один для всех платформ. Откуда брать файл (путь,
// сообщение об ошибке) решает платформа.

#include <cstdint>
#include <istream>
#include <set>
#include <string>

namespace ka {

struct Config {
    std::string secret_sequence = "1234";
    // Устройства с полным набором функций; значение — make_device_id().
    std::set<uint32_t> full_layout_devices;
};

// Разбирает «vendor:product» (hex без 0x), например "046d:c52b".
bool parse_vendor_product(const std::string& line, uint32_t& out_device_id);

// Читает конфиг из потока. Неизвестные и некорректные строки пропускаются.
Config parse_config(std::istream& in);

}  // namespace ka
