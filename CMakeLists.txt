cmake_minimum_required(VERSION 4.2)
project(keyboard_assault VERSION 2.0.0 LANGUAGES CXX)

# Общее ядро: вся логика ремаппинга и разбор конфига.
add_subdirectory(core)

# Платформенная часть: чтение событий и вывод.
if(CMAKE_SYSTEM_NAME STREQUAL "Windows")
    add_subdirectory(windows)
else()
    add_subdirectory(linux)
endif()

option(KEYBOARD_ASSAULT_BUILD_TESTS "Собрать тесты ядра" OFF)
if(KEYBOARD_ASSAULT_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
