[![Support on Boosty](https://raw.githubusercontent.com/druidqwerty/GoHFastLoad/7d791baf4facb1e690ce4fa1d7284d3f5281ad43/docs/banner.png)](https://boosty.to/lrgpp)

# GoH Fast-Load Cache (`VERSION.dll`) — v2.0.0

> **Standalone full-pipeline loading accelerator** for *Call to Arms — Gates of Hell: Ostfront* (`v1.0.6.9-fd5c5ce0f`, Steam buildid `26734796`).

![GoH Fast-Load Cache](https://raw.githubusercontent.com/druidqwerty/GoHFastLoad/fa598c5f774cfce6a8aecd7ef45f5f822c33243b/docs/cover.jpg)

![How Fast-Load Cache Speeds Up Loading](https://raw.githubusercontent.com/druidqwerty/GoHFastLoad/fa598c5f774cfce6a8aecd7ef45f5f822c33243b/docs/showcase.jpg)

[English](#english) | [Русский](#русский)

---

<a id="english"></a>
## English

### Why does this mod exist?
With heavy mods — especially **[Code-X](https://steamcommunity.com/sharedfiles/filedetails/?id=3261086933)**, *West-81*, *Horten's Frontline*, *GS2 Gore*, *Valour*, *MACE*, etc. — the GEM2 engine hits severe single-threaded bottlenecks across every loading phase:
- Re-parsing `/set/interaction_entity/entity.set` from scratch on every menu/campaign/battle transition using an O(N) lexer/event table (`30–90+ s` per load).
- O(N²) tag compilation in `eInteractionEntity::CreateCompiledForTags` (which even re-ran 540M+ lookups on cache hits).
- Single-threaded legacy `zlib 1.2.8` decompression + per-read CRC32 + duplicate reads of `~35 GiB` of deflated mod `.pak` assets during battle preload.
- Slow default-level DEFLATE compression during Conquest pre-battle autosaves + 5-second artificial splash wait + intro videos.

**GoH Fast-Load Cache v2.0.0** optimizes the entire loading pipeline end-to-end while preserving bit-exact `root_crc` / `maps_crc` parity and zero gameplay changes.

### Measured Results (Paired A/B on 9-Mod ~52 GiB Pack: Code-X + West-81 + WAVE + GS2 Gore, Conquest Save)
| Loading Stage | Vanilla (`enabled=0`) | Fast-Load `v2.0.0` | Speedup |
|---|---:|---:|---:|
| **Cold Startup (`page_main`)** | `90.64 s` | **`15.95 s`** *(standalone)* / `16.94 s` *(host)* | **`5.68×` (`-74.7 s`)** |
| **Conquest Strategic Map Load** | `162.44 s` | **`7.17 s`** | **`22.65×` (`-155.3 s`)** |
| **Pre-Battle Autosave** | `10.94 s` | **`1.66 s`** | **`6.60×` (`-9.3 s`)** |
| **Battle Loading Screen (`0% → 100%`)** | `249.19 s` | **`57.28 s`** | **`4.35×` (`-191.9 s`)** |
| **Battle Total (Click Start → Live 3D)** | `260.13 s` | **`58.94 s`** | **`4.41×` (`-201.2 s`)** |
| **Full Cycle (Launch → Stratmap → Battle #1)** | **`513.20 s` (8m 33s)** | **`83.05 s` (1m 23s)** | **`6.18×` (`-7m 10s`)** |

*Tested on AMD Ryzen 9 9950X3D2 / 64 GiB RAM. Both runs produced identical `root_crc=94801D45 maps_crc=08926AE5` and 0 crashes.*

### Key Features (`v2.0.0`)
- **InteractionEntity RAM Cache:** First parse drops from `~65 s` to `~6 s` (`10.8×`), and all subsequent menu/stratmap/battle transitions reuse RAM in `0 ms` (auto-flushed on `Core::DoneForMod` when switching mods).
- **Compiled SDL Lexer & O(1) Engine Indexes:** Zero-copy `eSDLParser`/`eSDLReader`, O(1) `IeEvent` interning, O(1) action factories, O(1) duplicate `{on}` check, O(N) macro substitution, lock-free ASCII Unicode/path fast-paths, and bulk TGA loader.
- **O(1) `CreateCompiledForTags`:** Fixes GEM2's cache-hit bug and eliminates 540M-op linear scans during stratmap & battle spawn.
- **Direct `OVERLAPPED` `.pak` I/O + `libdeflate v1.23` + Chunked-Ring RAM Cache:** Single-shot BMI2/AVX-512 DEFLATE decompression + hardware VPCLMULQDQ/PCLMULQDQ CRC32 + lock-free `64 MiB`-slab RAM cache (auto-sized by installed RAM up to `6 GiB` on `>=48 GiB` systems; `3 GiB` on `>=28 GiB`; `1 GiB` on `>=14 GiB`; `256 MiB` on `>=7 GiB`) eliminating ~19 GiB of duplicate texture reads per battle with zero `VirtualFree` stalls.
- **Fast Conquest Saves & Instant Startup:** Switches save ZIP compression to `Z_BEST_SPEED` (100% standard RFC-1951/1952 DEFLATE), skips intro videos and the 5-second splash sleep, removes global `operator new/delete` `lock inc` false sharing, and fixes the `1.0.6.9` `Mod::ParseSpec` stack-init bug.
- **Minimal, Safe & Open Source:** Standalone `VERSION.dll` imports **ONLY `KERNEL32.dll`** (static `/MT`, zero DirectX/ImGui/network code). Verifies exact 16-byte function prologues before hooking and automatically falls back to passive proxy mode on any future game update.

### Manual Installation
> **Why manual install?** Barbedwire Studios' Steam Workshop policy prohibits `.dll` / `.exe` files inside Workshop uploads, so `VERSION.dll` must be installed manually from GitHub Releases.

1. Download **`GoHFastLoad-v2.0.0-win64.zip`** (or `VERSION.dll` directly) from [Releases](https://github.com/druidqwerty/GoHFastLoad/releases/latest) (or build from source below).
2. In Steam, right-click **Call to Arms - Gates of Hell: Ostfront** → **Manage** → **Browse local files**.
3. Open the folder `binaries\x64\` (where `call_to_arms.exe` is located).
4. Copy **`VERSION.dll`** into:
   ```text
   ...\Call to Arms - Gates of Hell\binaries\x64\VERSION.dll
   ```
   > **Important:** Do **not** replace or delete `winmm.dll` or any other existing DLL in `binaries\x64\`.
5. Launch the game as usual.

### How to Verify
Open `%LOCALAPPDATA%\digitalmindsoft\gates of hell\log\goh_fast_load.log` after a session:
```text
[FastLoad] Chunked-Ring .pak RAM cache configured: 6144 MiB (64 MiB slabs, maxEntry=32 MiB)
[FastLoad] Active: 28 hooks ready (splashBypass=1, allocBypass=1, hostMode=0)
[FastLoad] InteractionEntity::Reload executed (#1, wall=5906 ms, populated=1, ...)
[FastLoad] InteractionEntity::Reload skipped (#1, saved ~5906 ms, total ~5906 ms)
```

### Optional Configuration (`goh_fast_load.ini`) & Uninstall
Create `goh_fast_load.ini` next to `VERSION.dll` to customize any toggle (all defaults shown):
```ini
[FastLoad]
enabled=1
cache_ie=1
fast_ie_events=1
fast_sdl_lexer=1
fast_unicode_ascii=1
skip_intro=1
skip_splash_wait=1
fix_mod_parse_spec=1
fast_action_lookup=1
fast_entity_dup_check=1
fast_alloc_counters=1
fast_macro_sub=1
fast_tga_load=1
fast_compiled_tags=1
fast_crc32=1
fast_pak_read=1
direct_pak_io=1
verify_pak_crc=0
pak_cache_mb=-1
fast_save_compress=1
```
- `pak_cache_mb=-1` = automatic by system RAM (`6144 / 3072 / 1024 / 256 MiB`); set `0` to disable `.pak` RAM caching or any value up to `8192`.
- **Uninstall:** delete `binaries\x64\VERSION.dll` (and `goh_fast_load.ini` if created).

### Compatibility & Multiplayer / VAC
- **Supported version:** `call_to_arms.exe v1.0.6.9-fd5c5ce0f` (x64).
- **Multiplayer / VAC:** Intended for Singleplayer, Skirmish, Conquest, and private co-op. Do **not** use native DLL hooks in public VAC-secured multiplayer lobbies.

### Security & Verification (`v2.0.0`)
- **File:** `VERSION.dll` (`297,984` bytes, imports ONLY `KERNEL32.dll`, 17/17 `version.dll` exports)
- **SHA-256:** `2FFA05E26F02238BECAEE2BE69941DC4073DD0A9F030BA64A6199EBCBBAA9CD7`
- **Previous release (`v1.0.0`):** `181,248` bytes, SHA-256 `5CF13B9DD1DA9188FE547A3C84547317250A2E89F655577928565E15C2A20A29` ([VirusTotal Report](https://www.virustotal.com/gui/file/5cf13b9dd1da9188fe547a3c84547317250A2E89F655577928565E15C2A20A29))

### Build from Source
Requires Visual Studio Build Tools (MSVC x64), CMake 3.20+, Ninja:
```cmd
"C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
build\test_version_proxy.exe
build\test_fast_load_core.exe
```

Copyright (c) 2026 druidqwerty. Released under the [MIT License](LICENSE). Includes statically linked `MinHook` (BSD-2-Clause) and `libdeflate v1.23` (MIT).

---

<a id="русский"></a>
## Русский

### Зачем нужен этот мод?
С крупными модами — особенно с **[Code-X](https://steamcommunity.com/sharedfiles/filedetails/?id=3261086933)**, *West-81*, *Horten's Frontline*, *GS2 Gore*, *Valour*, *MACE* и др. — движок GEM2 упирается в тяжёлые однопоточные узкие места на каждом этапе загрузки:
- Повторный парсинг `/set/interaction_entity/entity.set` с нуля на каждом переходе меню/кампания/бой через линейный O(N) лексер и поиск событий (`30–90+ с` на каждый переход).
- Квадратичная O(N²) компиляция тегов в `eInteractionEntity::CreateCompiledForTags` (где баг движка прогонял 540 млн сравнений даже при попадании в кэш).
- Однопоточная распаковка устаревшим `zlib 1.2.8` + пересчёт CRC32 + повторное чтение `~35 ГБ` сжатых текстур/моделей из `.pak`-архивов модов при загрузке боя.
- Медленное сжатие предбоевых автосейвов Conquest + искусственное 5-секундное ожидание заставки и вступительные ролики.

**GoH Fast-Load Cache v2.0.0** комплексно ускоряет весь конвейер загрузки, сохраняя побитово идентичные `root_crc` / `maps_crc` и не меняя геймплей.

### Замеры (парный A/B-тест на сборке из 9 модов ~52 ГБ: Code-X + West-81 + WAVE + GS2 Gore, сейв Conquest)
| Этап загрузки | Без мода (`enabled=0`) | Fast-Load `v2.0.0` | Ускорение |
|---|---:|---:|---:|
| **Холодный запуск (`page_main`)** | `90.64 с` | **`15.95 с`** *(standalone)* / `16.94 с` *(host)* | **`5.68×` (`-74.7 с`)** |
| **Загрузка страткарты Conquest** | `162.44 с` | **`7.17 с`** | **`22.65×` (`-155.3 с`)** |
| **Предбоевой автосейв** | `10.94 с` | **`1.66 с`** | **`6.60×` (`-9.3 с`)** |
| **Экран загрузки боя (`0% → 100%`)** | `249.19 с` | **`57.28 с`** | **`4.35×` (`-191.9 с`)** |
| **Бой итого (кнопка «Начать» → 3D-бой)** | `260.13 с` | **`58.94 с`** | **`4.41×` (`-201.2 с`)** |
| **Весь цикл (Запуск → Страткарта → Бой #1)** | **`513.20 с` (8 мин 33 с)** | **`83.05 с` (1 мин 23 с)** | **`6.18×` (`-7 мин 10 с`)** |

*Замер на AMD Ryzen 9 9950X3D2 / 64 ГБ ОЗУ. Контрольные суммы `root_crc=94801D45 maps_crc=08926AE5` идентичны, 0 вылетов.*

### Основные особенности (`v2.0.0`)
- **Кэш `InteractionEntity` в RAM:** первый парсинг ускорен с `~65 с` до `~6 с` (`10.8×`), все последующие переходы выполняются за `0 мс` (автосброс по `Core::DoneForMod` при смене модов).
- **Быстрый SDL-лексер и O(1)-индексы:** zero-copy `eSDLParser`/`eSDLReader`, O(1) интернирование событий, фабрик действий и проверки дубликатов `{on}`, O(N) подстановка макросов, lock-free ASCII-путь для ICU Unicode/путей, быстрый TGA-загрузчик.
- **O(1) `CreateCompiledForTags`:** исправляет баг кэша движка и убирает сотни миллионов лишних проверок при загрузке страткарты и спавне юнитов.
- **Прямой `OVERLAPPED` I/O для `.pak` + `libdeflate v1.23` + Chunked-Ring RAM-кэш:** распаковка DEFLATE на инструкциях BMI2/AVX-512, аппаратный VPCLMULQDQ/PCLMULQDQ CRC32 и кольцевой slab-кэш в ОЗУ (автобюджет по объёму RAM: `6 ГБ` при `>=48 ГБ`, `3 ГБ` при `>=28 ГБ`, `1 ГБ` при `>=14 ГБ`, `256 МБ` при `>=7 ГБ`), убирающий ~19 ГБ повторных чтений общих текстур без `VirtualFree`-фризов.
- **Быстрые сейвы и старт:** `Z_BEST_SPEED` (стандартный RFC-1951/1952 DEFLATE) для автосейвов, пропуск роликов и 5-секундной задержки заставки, снятие `lock inc` на глобальных `new/delete` и фикс `Mod::ParseSpec` в `1.0.6.9`.
- **Минимализм и безопасность:** standalone `VERSION.dll` импортирует **ТОЛЬКО `KERNEL32.dll`** (статический `/MT`, без DirectX/ImGui/сети). Проверяет точные 16-байтные прологи функций и безопасно отключается при выходе патча игры.

### Ручная установка
> **Почему установка ручная?** Политика Steam Workshop для *Gates of Hell* запрещает загружать `.dll` / `.exe` напрямую в мастерскую, поэтому `VERSION.dll` нужно скачать с GitHub Releases и положить в папку игры вручную.

1. Скачайте **`GoHFastLoad-v2.0.0-win64.zip`** (или сам `VERSION.dll`) на странице [Releases](https://github.com/druidqwerty/GoHFastLoad/releases/latest) (или соберите из исходников).
2. В Steam нажмите ПКМ по **Call to Arms - Gates of Hell: Ostfront** → **Управление** → **Просмотреть локальные файлы**.
3. Откройте папку `binaries\x64\` (там лежит `call_to_arms.exe`).
4. Скопируйте **`VERSION.dll`** в:
   ```text
   ...\Call to Arms - Gates of Hell\binaries\x64\VERSION.dll
   ```
   > **Важно:** не удаляйте и не заменяйте `winmm.dll` или другие существующие DLL в папке `binaries\x64\`.
5. Запускайте игру как обычно.

### Настройка (`goh_fast_load.ini`) и удаление
При необходимости создайте `goh_fast_load.ini` рядом с `VERSION.dll` (см. список параметров в английском разделе выше; `enabled=0` отключает мод, `pak_cache_mb` задаёт лимит RAM-кэша `.pak` в МБ, `-1` = авто).
Для удаления достаточно удалить `binaries\x64\VERSION.dll` (и `goh_fast_load.ini`, если создавали).

### Безопасность и проверка (`v2.0.0`)
- **Файл:** `VERSION.dll` (`297,984` байт, импортирует только `KERNEL32.dll`, 17/17 экспортов `version.dll`)
- **SHA-256:** `2FFA05E26F02238BECAEE2BE69941DC4073DD0A9F030BA64A6199EBCBBAA9CD7`

Copyright (c) 2026 druidqwerty. Лицензия [MIT](LICENSE). Включает статически слинкованные `MinHook` (BSD-2-Clause) и `libdeflate v1.23` (MIT).
