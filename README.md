[![Support on Boosty](https://raw.githubusercontent.com/druidqwerty/GoHFastLoad/7d791baf4facb1e690ce4fa1d7284d3f5281ad43/docs/banner.png)](https://boosty.to/lrgpp)

# GoH Fast-Load Cache (`VERSION.dll`)

> **Standalone loading accelerator** for *Call to Arms — Gates of Hell: Ostfront* (`v1.0.6.9-fd5c5ce0f`, Steam buildid `26734796`).

![GoH Fast-Load Cache](https://raw.githubusercontent.com/druidqwerty/GoHFastLoad/fa598c5f774cfce6a8aecd7ef45f5f822c33243b/docs/cover.jpg)

![How Fast-Load Cache Speeds Up Loading](https://raw.githubusercontent.com/druidqwerty/GoHFastLoad/fa598c5f774cfce6a8aecd7ef45f5f822c33243b/docs/showcase.jpg)

[English](#english) | [Русский](#русский)

---

<a id="english"></a>
## English

### Why does this mod exist?
Every time you switch between the main menu and a Skirmish or Dynamic Campaign (Conquest) battle, the GEM2 engine destroys and re-parses `/set/interaction_entity/entity.set` and all of its `.inc` files from scratch. With heavy mods — especially **[Code-X](https://steamcommunity.com/sharedfiles/filedetails/?id=3261086933)** (as well as *Horten's Frontline*, *GS2 Gore*, *Valour*, *MACE*, etc.) — that single step can freeze the loading screen for **30–90+ seconds on every transition**.

**GoH Fast-Load Cache** keeps the parsed scripts in RAM across battle/menu transitions — dramatically eliminating loading stalls between menus and matches and making **[Code-X](https://steamcommunity.com/sharedfiles/filedetails/?id=3261086933)** fully playable! The cache automatically resets whenever you change or reload mods (`Core::DoneForMod`).

### Key Features
- **Drastically faster loading after the first load:** First load parses scripts normally once; every subsequent transition skips re-parsing and saves 30–90+ seconds per load.
- **Minimal & Open Source:** Contains **only** the 3 Fast-Load Cache hooks. No overlay, no ImGui, no DirectX hooks, no network calls, no gameplay modifications. Imports only `KERNEL32.dll`.
- **Safe Mod Switching:** Automatically flushes and rebuilds the cache when you enable, disable, or change mods in the Mods menu.
- **Update-Safe:** Verifies exact 16-byte function prologues before hooking. If a future game patch updates `call_to_arms.exe`, the DLL safely disables itself and acts as a passive `version.dll` proxy without crashing your game.
- **Zero Save / Game File Changes:** Does not modify game archives or save files. Uninstall by deleting one file.

### Manual Installation
> **Why manual install?** Barbedwire Studios' Steam Workshop policy prohibits `.dll` / `.exe` files inside Workshop uploads, so `VERSION.dll` must be installed manually from GitHub Releases.

1. Download **`GoHFastLoad-v1.0.0-win64.zip`** (or `VERSION.dll` directly) from [Releases](https://github.com/druidqwerty/GoHFastLoad/releases/latest).
2. In Steam, right-click **Call to Arms - Gates of Hell: Ostfront** → **Manage** → **Browse local files**.
3. Open the folder `binaries\x64\` (where `call_to_arms.exe` is located).
4. Copy **`VERSION.dll`** into:
   ```text
   ...\Call to Arms - Gates of Hell\binaries\x64\VERSION.dll
   ```
   > **Important:** Do **not** replace or delete `winmm.dll` or any other existing DLL in `binaries\x64\`.
5. Launch the game as usual.
   - The **first** load parses scripts normally (once per game launch).
   - Every **subsequent** transition reuses the RAM cache.

### How to Verify
Open `%LOCALAPPDATA%\digitalmindsoft\gates of hell\log\goh_fast_load.log` after a session:
```text
[FastLoad] Active: all 3 hooks enabled cleanly
[FastLoad] InteractionEntity::Reload executed (#1, wall=68420 ms, populated=1)
[FastLoad] InteractionEntity::Done skipped (keeping cached scripts in RAM)
[FastLoad] InteractionEntity::Reload skipped (#1, saved ~68420 ms, total ~68420 ms)
```

### Optional Configuration & Uninstall
- **Temporarily disable without deleting:** create `goh_fast_load.ini` next to `VERSION.dll`:
  ```ini
  [FastLoad]
  enabled=0
  ```
- **Uninstall:** delete `binaries\x64\VERSION.dll` (and `goh_fast_load.ini` if you created one).

### Compatibility & Multiplayer / VAC
- **Supported version:** `call_to_arms.exe v1.0.6.9-fd5c5ce0f` (x64).
- **Multiplayer / VAC:** Intended for Singleplayer, Skirmish, Conquest, and private co-op. Do **not** use native DLL hooks in public VAC-secured multiplayer lobbies.

### Security & Verification (`v1.0.0`)
- **File:** `VERSION.dll` (`181,248` bytes)
- **SHA-256:** `5CF13B9DD1DA9188FE547A3C84547317250A2E89F655577928565E15C2A20A29`
- **VirusTotal:** [VirusTotal Report](https://www.virustotal.com/gui/file/5cf13b9dd1da9188fe547a3c84547317250A2E89F655577928565E15C2A20A29)
- **Note on VirusTotal (1 false positive):** 1 minor heuristic engine flags unsigned `VERSION.dll` proxies that use `MinHook` (`VirtualProtect` / thread suspension for runtime hooks) — the exact same false positive pattern seen in ReShade, BepInEx, UE4SS, and ASI loaders. All major antivirus engines report it clean, it imports only `KERNEL32.dll` (zero network/overlay code), and the entire source code is open under MIT so you can audit or compile it yourself.

### Build from Source
Requires Visual Studio Build Tools (MSVC x64), CMake 3.20+, Ninja:
```cmd
"C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
build\test_version_proxy.exe
```

Copyright (c) 2026 druidqwerty. Released under the [MIT License](LICENSE).

---

<a id="русский"></a>
## Русский

### Зачем нужен этот мод?
При каждом переходе между главным меню и боем в Skirmish или динамической кампании (Conquest) движок GEM2 удаляет и заново парсит `/set/interaction_entity/entity.set` со всеми `.inc`-файлами. С крупными модами — особенно с **[Code-X](https://steamcommunity.com/sharedfiles/filedetails/?id=3261086933)** (а также *Horten's Frontline*, *GS2 Gore*, *Valour*, *MACE* и др.) — это подвешивает загрузку на **30–90+ секунд на каждом переходе**.

**GoH Fast-Load Cache** сохраняет разобранные скрипты в оперативной памяти между боями и меню — очень сильно устраняет прогрузки между меню и матчами и делает **[Code-X](https://steamcommunity.com/sharedfiles/filedetails/?id=3261086933)** полностью играбельным! При смене модов кэш автоматически сбрасывается (`Core::DoneForMod`).

### Основные особенности
- **Мгновенные повторные загрузки:** первая загрузка после старта игры проходит как обычно (один раз), а все последующие переходы пропускают повторный парсинг и экономят 30–90+ секунд каждый раз.
- **Минимализм и открытый код:** внутри **только** 3 хука кэширования загрузки. Никаких оверлеев, ImGui, перехвата DirectX, сетевых обращений или изменений геймплея. Единственный импорт DLL — `KERNEL32.dll`.
- **Корректное переключение модов:** при включении/отключении модов в меню кэш автоматически сбрасывается и пересобирается.
- **Безопасность при патчах игры:** перед установкой хуков проверяются точные 16-байтные прологи функций. Если выйдет новый патч `call_to_arms.exe`, мод безопасно отключится сам и не сломает игру.
- **Не трогает файлы игры и сохранения:** для удаления достаточно удалить один файл `VERSION.dll`.

### Ручная установка
> **Почему установка ручная?** Политика Steam Workshop для *Gates of Hell* запрещает загружать `.dll` / `.exe` напрямую в мастерскую, поэтому `VERSION.dll` нужно скачать с GitHub Releases и положить в папку игры вручную.

1. Скачайте **`GoHFastLoad-v1.0.0-win64.zip`** (или сам `VERSION.dll`) на странице [Releases](https://github.com/druidqwerty/GoHFastLoad/releases/latest).
2. В Steam нажмите ПКМ по **Call to Arms - Gates of Hell: Ostfront** → **Управление** → **Просмотреть локальные файлы**.
3. Откройте папку `binaries\x64\` (там лежит `call_to_arms.exe`).
4. Скопируйте **`VERSION.dll`** в:
   ```text
   ...\Call to Arms - Gates of Hell\binaries\x64\VERSION.dll
   ```
   > **Важно:** не удаляйте и не заменяйте `winmm.dll` или другие существующие DLL в папке `binaries\x64\`.
5. Запускайте игру как обычно.
   - **Первая** загрузка после запуска игры разово соберёт кэш.
   - Все **последующие** переходы будут использовать кэш в RAM.

### Как проверить работу
После игровой сессии откройте `%LOCALAPPDATA%\digitalmindsoft\gates of hell\log\goh_fast_load.log`:
```text
[FastLoad] Active: all 3 hooks enabled cleanly
[FastLoad] InteractionEntity::Reload executed (#1, wall=68420 ms, populated=1)
[FastLoad] InteractionEntity::Done skipped (keeping cached scripts in RAM)
[FastLoad] InteractionEntity::Reload skipped (#1, saved ~68420 ms, total ~68420 ms)
```

### Отключение и удаление
- **Временно отключить без удаления:** создайте рядом с `VERSION.dll` файл `goh_fast_load.ini`:
  ```ini
  [FastLoad]
  enabled=0
  ```
- **Удалить:** удалите `binaries\x64\VERSION.dll` (и `goh_fast_load.ini`, если создавали).

### Совместимость и мультиплеер / VAC
- **Поддерживаемая версия:** `call_to_arms.exe v1.0.6.9-fd5c5ce0f` (x64).
- **Мультиплеер / VAC:** мод предназначен для одиночной игры, Skirmish, динамической кампании (Conquest) и приватного коопа. Не используйте нативные DLL-моды в публичных лобби с защитой VAC.

### Безопасность и проверка (`v1.0.0`)
- **Файл:** `VERSION.dll` (`181,248` байт)
- **SHA-256:** `5CF13B9DD1DA9188FE547A3C84547317250A2E89F655577928565E15C2A20A29`
- **VirusTotal:** [Отчёт VirusTotal](https://www.virustotal.com/gui/file/5cf13b9dd1da9188fe547a3c84547317250a2e89f655577928565e15c2a20a29)
- **Примечание про VirusTotal (1 ложное срабатывание):** 1 эвристический движок срабатывает на неподписанный `VERSION.dll`-прокси с `MinHook` (типичный false positive для всех нативных модов вроде ReShade, BepInEx, UE4SS и ASI-лоадеров). Все крупные антивирусы показывают чистый результат, DLL импортирует только `KERNEL32.dll` (без сети и оверлеев), а весь код открыт под MIT — можно проверить и собрать самому.

Copyright (c) 2026 druidqwerty. Лицензия [MIT](LICENSE).
