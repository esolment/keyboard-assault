# keyboard-assault

Низкоуровневый ремаппер клавиатуры для Linux и Windows. На Linux работает через `/dev/input` и `uinput`, перехватывает события на уровне ядра — функционирует в любом окружении (X11, Wayland, TTY). На Windows использует Low-Level Keyboard Hook.

Набор активных функций зависит от конкретного устройства: базовый remap работает на любой клавиатуре, а расширенный набор (заточенный под сплит-клавиатуры с нестандартным расположением клавиш) включается только для устройств, явно перечисленных в конфиге.

---

## Возможности

### Базовые (работают на любой клавиатуре)

| Сочетание           | Действие                             |
| ------------------- | ------------------------------------ |
| `Caps + I/J/K/L`    | Стрелки ↑ ← ↓ →                      |
| `Caps + U`          | Home                                 |
| `Caps + O`          | End                                  |
| `Caps + Backspace`  | Удалить слово назад (Ctrl+Backspace) |
| `Shift + Backspace` | Delete                               |

Caps Lock используется исключительно как модификатор и не переключает регистр.

### Расширенные (только для устройств из `full_layout_devices`)

| Сочетание      | Действие                 |
| -------------- | ------------------------ |
| `Ctrl + F1`    | Mute / Unmute             |
| `Ctrl + F2`    | Громкость —               |
| `Ctrl + F3`    | Громкость +               |
| `Alt + Space`  | Super+Space / Win+Space   |
| `RightShift`   | / ?                       |
| физический `/` | ↑                         |

С зажатым `Caps` физические `↑` и `/` остаются обычными клавишами (замена не применяется).

Эти сочетания рассчитаны на сплит-клавиатуру, где соответствующие клавиши находятся в неудобных местах. На обычной клавиатуре они не нужны и мешают — поэтому включаются автоматически только для устройств, ID которых указан в конфиге, и не затрагивают остальные клавиатуры.

---

## Конфиг

Секретная последовательность и список устройств хранятся в `config.ini`.

**Linux:** `~/.config/keyboard-assault/config.ini` (или `$XDG_CONFIG_HOME/keyboard-assault/config.ini`)
**Windows:** `config.ini` рядом с `keyboard_assault.exe`

```ini
# Последовательность символов (a-z, 0-9) для привязки к устройству
secret_sequence=1234

# Устройства (vendor:product, hex), для которых включён полный набор функций
[full_layout_devices]
046d:c52b
1234:5678
```

Если файла нет, используются значения по умолчанию: `secret_sequence=1234` и пустой список устройств (то есть везде работает только базовый remap).

### Как узнать vendor:product своей клавиатуры

**Linux:**

```bash
cat /proc/bus/input/devices | grep -A5 -B2 "Vendor"
```

Формат вывода: `Vendor=046d Product=c52b` — это и есть нужные значения.

**Windows:**

Диспетчер устройств → Клавиатуры → нужное устройство → Свойства → Сведения → «ИД оборудования». Там будет строка вида `HID\VID_046D&PID_C52B...` — берите `VID_` и `PID_` в hex.

Добавьте пару в секцию `[full_layout_devices]` конфига в формате `vendor:product` (без `VID_`/`PID_`/`0x`, только hex-цифры, регистр не важен).

---

## Привязка клавиатуры к устройству (Linux)

Программа не использует фиксированный путь к устройству и не требует указывать `eventX` в конфиге — она определяет, к какой клавиатуре привязаться, по вводу секретной последовательности, а полный или базовый набор функций выбирается автоматически по vendor:product ID устройства.

**Как это работает:**

1. Слушает все устройства в `/dev/input`
2. Ожидает ввод секретной последовательности (по умолчанию `1234`)
3. Привязывается к устройству, на котором она введена
4. Определяет vendor:product ID устройства и включает полный или базовый набор функций согласно конфигу
5. При отключении устройства — возвращается в режим ожидания
6. Новые устройства отслеживаются через `inotify`

Ввод последовательности не требует фокуса окна. Привязка идёт не по имени файла устройства (`eventX` может меняться между переподключениями), а по vendor:product ID, который остаётся постоянным.

---

## Linux

### Зависимости

```bash
# Debian / Ubuntu
sudo apt install cmake g++ linux-headers-$(uname -r)

# Arch
sudo pacman -S cmake gcc
```

### Сборка

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

Бинарник:

```
./build/linux/keyboard_assault
```

### Установка как сервис (systemd)

**1. Установка бинарника и конфига:**

Сервис работает от root, поэтому конфиг должен лежать в домашнем каталоге root. Пишите путь `/root/...` явно: `~` раскрывается в вашей оболочке до `sudo` и указал бы на ваш каталог, а не на `/root`.

```bash
sudo cp build/linux/keyboard_assault /usr/local/bin/keyboard-assault
sudo chmod +x /usr/local/bin/keyboard-assault

sudo mkdir -p /root/.config/keyboard-assault
sudo cp config.example.ini /root/.config/keyboard-assault/config.ini
```

Отредактируйте конфиг под свои устройства:

```bash
sudo nano /root/.config/keyboard-assault/config.ini
```

**2. Создание сервиса:**

```bash
sudo nano /etc/systemd/system/keyboard-assault.service
```

```ini
[Unit]
Description=Keyboard remapper
After=systemd-udev-settle.service
Wants=systemd-udev-settle.service

[Service]
Type=simple
ExecStart=/usr/local/bin/keyboard-assault
Restart=always
RestartSec=3

[Install]
WantedBy=multi-user.target
```

**3. Запуск:**

```bash
sudo systemctl daemon-reload
sudo systemctl enable --now keyboard-assault
```

**4. Управление:**

```bash
sudo systemctl stop keyboard-assault
sudo systemctl restart keyboard-assault
sudo journalctl -u keyboard-assault -f
```

### Устранение неполадок

**Нет доступа к клавиатуре:**

Системный сервис работает от root, и этой проблемы у него нет. Она возможна только при ручном запуске от обычного пользователя:

```bash
sudo usermod -aG input $USER
```

После этого перелогиниться.

**Пересборка и обновление:**

```bash
cmake --build build
sudo cp build/linux/keyboard_assault /usr/local/bin/keyboard-assault
sudo systemctl restart keyboard-assault
```

**Проверка устройств:**

```bash
cat /proc/bus/input/devices | grep -A5 "EV="
```

**Проверка событий клавиш:**

```bash
sudo evtest
```

### Как это работает

- **evdev** — чтение событий с `/dev/input/eventX`
- **uinput** — создание виртуального устройства
- **epoll** — эффективное ожидание событий
- **inotify** — отслеживание новых устройств
- **EVIOCGID** — получение vendor:product ID устройства для выбора набора функций

CPU в простое ≈ 0%.

---

## Windows

Работает для всех подключённых клавиатур. Raw Input используется для определения vendor:product ID устройства, с которого пришло нажатие (сам `WH_KEYBOARD_LL` этой информации не предоставляет) — набор функций выбирается по этому ID согласно конфигу, как и на Linux.

### Права администратора

`WH_KEYBOARD_LL` — user-mode хук, запускается от обычного пользователя. Однако Windows не доставляет события хука в процессы с более высоким уровнем привилегий, чем у самого хука. Это означает:

| Ситуация | Нужны права администратора? |
| --- | --- |
| Обычные приложения (браузер, редактор, терминал) | Нет |
| UAC-диалоги | Да |
| Приложения, запущенные от администратора | Да |

Если ремаппинг нужен везде — запускайте от администратора.

### Зависимости

Для кросс-компиляции из Linux:

```bash
# Debian / Ubuntu
sudo apt install cmake mingw-w64

# Arch
sudo pacman -S cmake mingw-w64-gcc
```

### Сборка из Linux (кросс-компиляция)

```bash
cmake -B build-win \
  -DCMAKE_SYSTEM_NAME=Windows \
  -DCMAKE_CXX_COMPILER=x86_64-w64-mingw32-g++
cmake --build build-win
```

Бинарник:

```
./build-win/windows/keyboard_assault.exe
```

### Сборка на Windows

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

### Запуск

Положите `config.ini` рядом с `keyboard_assault.exe` (см. `config.example.ini`), затем запустите `keyboard_assault.exe` — окна не появится, программа работает в фоне. Для остановки — завершить процесс через Диспетчер задач.

### Автозапуск при входе в систему

**Без прав администратора** — через папку автозагрузки:

```
Win+R → shell:startup → скопировать ярлык на keyboard_assault.exe
```

**С правами администратора** — через Планировщик задач (иначе программа стартует без повышения, даже если вы администратор):

1. `Win+R` → `taskschd.msc`
2. «Создать задачу» → вкладка «Общие»
3. Поставить галку **«Выполнять с наивысшими правами»**
4. Вкладка «Триггеры» → «Создать» → **При входе в систему**
5. Вкладка «Действия» → «Создать» → указать путь к `keyboard_assault.exe`

### Как это работает

- **WH_KEYBOARD_LL** — системный хук, перехватывает нажатия со всех клавиатур до того, как они достигают приложений
- **Raw Input (`WM_INPUT`)** — определение vendor:product ID устройства, с которого пришло нажатие
- **SendInput** — генерация виртуальных нажатий взамен перехваченных

---

## Настройка

Изменения в `config.ini` применяются со следующего запуска программы — после правки перезапустите процесс или сервис (`sudo systemctl restart keyboard-assault`).

Навигационная таблица (Caps+I/J/K/L/U/O) и задержка повтора удаления слова задаются в исходном коде ядра и одинаковы для Linux и Windows:

```cpp
// core/remapper.cpp
constexpr uint32_t kDeleteRepeatDelayMs = 150;

const std::map<Key, Key> kCapsNav = {
    {Key::I, Key::Up},
    // ...
};
```

После изменений пересоберите проект:

```bash
cmake --build build
```

---

## Устройство проекта

```
core/                  общая логика, не зависит от ОС
  keys.def             таблица клавиш: имя, код evdev (Linux), virtual-key (Windows)
  key.h                Key / Action / KeyEvent
  remapper.h/.cpp      все сочетания и состояние модификаторов
  config.h/.cpp        разбор config.ini
linux/                 evdev + uinput: поиск клавиатуры, чтение событий, вывод
windows/               WH_KEYBOARD_LL + Raw Input + SendInput
tests/core_test.cpp    тесты ядра (без железа и без ОС)
```

Платформа превращает «родное» событие в `KeyEvent` и передаёт его в `Remapper::handle()`. Если вернулось `true` — ядро уже само отправило замену через `Output`, а исходное событие нужно проглотить; если `false` — пропустить исходное как есть.

### Как добавить новое сочетание

1. Если нужной клавиши нет в `core/keys.def` — добавьте строку `KA_KEY(Имя, KEY_..., VK_...)`.
2. Допишите метод `handle_...` в `Remapper` (`core/remapper.cpp`) и вызовите его в `Remapper::handle()`. Порядок вызовов важен: первый, кто вернул `true`, забирает событие.
3. Добавьте тест в `tests/core_test.cpp`.

Код `linux/` и `windows/` при этом менять не нужно. Исключение — Windows: если новая клавиша «extended» (стрелки, Insert, правый Ctrl/Alt и т.п.), добавьте её в список в `send_vk()` в `windows/main.cpp`.

Для новых типов вывода (например, управление мышью) расширьте интерфейс `Output` и реализуйте новые методы в обеих платформах (`UinputOutput` в `linux/main.cpp`, `SendInputOutput` в `windows/main.cpp`); логика при этом остаётся в ядре.

### Тесты

```bash
cmake -B build -DKEYBOARD_ASSAULT_BUILD_TESTS=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

---

## Вдохновение

https://github.com/DreymaR/BigBagKbdTrixPKL