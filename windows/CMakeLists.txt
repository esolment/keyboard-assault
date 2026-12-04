add_executable(keyboard_assault main.cpp keymap.h)
target_link_libraries(keyboard_assault PRIVATE keyboard_assault_core user32)
target_link_options(keyboard_assault PRIVATE -mwindows -static -static-libgcc -static-libstdc++)
