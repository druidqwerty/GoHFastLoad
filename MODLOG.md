# MODLOG — GoH Fast-Load Cache

## v2.0.0 (2026-11-26)

### Summary
- Major full-pipeline loading optimization for *Call to Arms — Gates of Hell: Ostfront* (`call_to_arms.exe v1.0.6.9-fd5c5ce0f`, Steam buildid `26734796`) across cold startup, Conquest strategic map, pre-battle autosave, and heavy modded battle loading.
- Extracted reusable static library `goh_fast_load_core` (`include/fast_load_api.h`) linked identically by both standalone `goh-fast-load\build\VERSION.dll` (28 hooks + 2 binary patches) and host `goh-cheat-menu\build\VERSION.dll` (27 hooks + splash patch, preserving `goh-battle-perf` allocator ownership).
- Vendored static C99 **`libdeflate v1.23`** (MIT, decompression + CRC32 only, MSVC BMI2 + AVX-512 VPCLMULQDQ / PCLMULQDQ runtime dispatch) while preserving **`KERNEL32.dll`-only** imports on standalone `VERSION.dll`.

### Optimizations Implemented (Waves 1–8)
1. **InteractionEntity RAM Cache (v1.0 core):** `Core::DoneForMod` (`0x6A7A70`), `InteractionEntity::Done` (`0x775A60`), `InteractionEntity::Reload` (`0x775AF0`).
2. **O(1) `IeEvent::Create` (`0x774D00`):** Flat open-addressed `FlatEventMap` + compact built-in shadow vector + single-pass lexing (7.2M custom event lookups in O(1)).
3. **Compiled SDL Lexer & Zero-Copy Reader:** `eSDLParser::NextToken` (`0x67D2C0`), fused zero-copy `eSDLReader::NextToken` (`0x680F10`), read-only `eSDLReader::CheckTokenType` (`0x67EE50`), `eSDL::UnescapeString` (`0x6AB180`) fast-path.
4. **O(1) Action Factory & Duplicate `{on}` Check:** `FlatActionFactoryMap` (`Action::CreateByName 0x767D10`, `Action::LoadChildren 0x767EC0`, 115 factories) + generation-stamped `FlatPtrSet` (`EntityInfo::Load 0x77E570`).
5. **Lock-Free ASCII Fast-Paths:** `eUnicode::ToLowerBuf/ToUpperBuf/ToLowerStr/ToUpperStr` (`0x3F72E0/570/800/B70`), `ePath::Normalize` (`0x6874C0`), `eString::ToLower` (`0x565210`).
6. **Startup Polish & Contention Fixes:** Intro video skip (`0xBEE810`), 1-byte splash 5.0s `Sleep(20)` bypass (`0x6A91CF`), `Mod::ParseSpec` stack-init fix (`0x6ADF90`, standalone), 4×8-byte `lock inc` NOP on global `operator new/delete` (`0x373653/83/A3/D3`, standalone).
7. **O(N) Macro Substitution & Bulk TGA Loader:** `eSDLParser::SubMacroParams` (`0x67D620`), `eBitmapImageTGA::Load` (`0x148660`).
8. **O(1) `eInteractionEntity::CreateCompiledForTags` (`0x77D6A0`):** Fixes GEM2 bug where cache hits still scanned all 2,942 `eInteractionEntityInfo` entries + 540M `std::find` loop; adds shared-lock `FlatCompiledTagCache`, CSR inverted tag index, generation-stamped `FlatPtrToIdxMap`, and zero-init single-pass matrix fill.
9. **Hardware SIMD IEEE 802.3 `CRC32` (`0x4191F0`):** Runtime-dispatched AVX-512 VPCLMULQDQ / AVX2 / PCLMULQDQ via `libdeflate_crc32`.
10. **Direct `OVERLAPPED` Win32 `.pak` Reader + Single-Shot `libdeflate` + Chunked-Ring RAM Cache:** `ePakArchive::ReadEntry` (`0x407770`), `ReadCurrentEntry` (`0x407CA0`), `minizip::zopen64` (`0x422C60`), `zclose` (`0x422C40`).
    - Opens parallel lock-free `FILE_FLAG_OVERLAPPED` Win32 `HANDLE` per read-only `.pak` with monotonic `pakGenId`.
    - Checks RAM cache **before** seeking (bypassing `unzSetOffset`'s 14× `fread`/`_fseeki64` per cache hit).
    - Backed by `ChunkedRingPakCache` (`64 MiB` lazy `VirtualAlloc` slabs, zero `memset`, zero `VirtualFree` TLB shootdowns on eviction, `maxEntry=32 MiB` for shared 4K `.dds` textures; auto-budget up to `6144 MiB` on `>=48 GiB` RAM, configurable via `pak_cache_mb`).
11. **Fast Save Compression (`zlib::deflateInit2_ 0x41AB70`):** Clamps default/high save compression levels to `1` (`Z_BEST_SPEED`, 100% standard RFC-1951/1952 DEFLATE).

### Paired A/B Live Benchmark (Ryzen 9 9950X3D2, 64 GiB RAM, 9-Mod Pack ~52 GiB: Code-X + West-81 + WAVE + GS2 Gore, Conquest Save)
| Stage | True Baseline (`enabled=0`) | Fast-Load `v2.0.0` (`enabled=1`) | Speedup / Saved |
|---|---:|---:|---:|
| Cold Startup (`page_main`) — Host / Standalone | `90.640 s` | `16.938 s` / `15.953 s` | **`5.35×` / `5.68×` (`-73.7` / `-74.7 s`)** |
| Conquest Stratmap Load | `162.438 s` | `7.172 s` | **`22.65×` (`-155.27 s`)** |
| Battle #1 Pre-Battle Autosave | `10.937 s` | `1.656 s` | **`6.60×` (`-9.28 s`)** |
| Battle #1 Loading Screen (`0% → 100%`) | `249.188 s` | `57.282 s` | **`4.35×` (`-191.91 s`)** |
| Battle #1 Total (Start → Live 3D) | `260.125 s` | `58.938 s` | **`4.41×` (`-201.19 s`)** |
| **Full Cycle (Launch → Stratmap → Battle #1)** | **`513.203 s` (8m 33s)** | **`83.048 s` (1m 23s)** | **`6.18×` (`-430.16 s` / -7m 10s)** |

- `InteractionEntity::Reload` cold parse: `~65 s → 5.91–6.09 s` (`~10.8×`), subsequent transitions `0 ms` (cached).
- `Core.InitMission` (`Stuff::Init` + 8,000 `breeds`): `7.57–8.09 s → 1.53–1.56 s` (`~5.1×`); parallel `breeds` parse `5,475 ms → 313 ms` (`17.5×`).
- `.pak` direct I/O + 6 GiB Chunked-Ring cache during Battle #1: `120,000+` direct reads (`15.8+ GiB` deflated via `libdeflate`) + `115,200+` RAM cache hits (`19.2+ GiB` skipped), **`fallback=0`**.
- Bit-exact integrity: `root_crc=94801D45 maps_crc=08926AE5` identical across Baseline, Standalone, and Production Host; `0` new minidumps; `verify-saves 30/30 OK`.

### Verification & Artifacts
- Build: MSVC `14.51` (`VS 2026 BuildTools 18.6.2`) + CMake `4.4.4` + Ninja `1.13.2`, `/W4 /WX /MT` — 0 errors, 0 warnings.
- Standalone `build\VERSION.dll`: `297,984` bytes, SHA-256 `2FFA05E26F02238BECAEE2BE69941DC4073DD0A9F030BA64A6199EBCBBAA9CD7`, 17/17 exports, imports **ONLY `KERNEL32.dll`**.
- Unit tests: `test_version_proxy.exe` `6/6 PASS`, `test_fast_load_core.exe` `14/14 suites PASS` (incl. `FastCrc32Pclmul`, `libdeflate v1.23`, `MappedZip64`, real Code-X `entity.set`).
- Production host (`goh-cheat-menu\build\VERSION.dll`, `GOH_TEST_CAPTURE=OFF`): `3,023,872` bytes, SHA-256 `B5DA346B64B9F40F475FCF7489E635F81629CB1CA195FF7CB1235D9E7136B421`; `test_version_proxy` PASS, `test_squad_ai 264/264 PASS`, `test_battle_perf 47/47 PASS`.

## v1.0.0 (2026-11-22)

### Summary
- Initial standalone release of **GoH Fast-Load Cache** (`VERSION.dll`) for *Call to Arms — Gates of Hell: Ostfront* (`call_to_arms.exe v1.0.6.9-fd5c5ce0f`, Steam buildid `26734796`).
- Caches parsed `InteractionEntity` scripts (`/set/interaction_entity/entity.set` and includes) in RAM across scene/menu transitions while preserving automatic invalidation on `Core::DoneForMod`.

### Architecture & Security
- Minimal x64 `VERSION.dll` proxy forwarding all 17 `C:\Windows\System32\version.dll` exports.
- Imports ONLY `KERNEL32.dll` (static MSVC `/MT` runtime + static MinHook). Zero ImGui, zero DirectX/DXGI hooks, zero network calls.
- Activates strictly inside `call_to_arms.exe` (passive proxy in editor, server, workshop uploader, and all other processes).
- Verifies 16-byte prologues of all 3 hooked functions (`Core::DoneForMod`, `InteractionEntity::Done`, `InteractionEntity::Reload`) under SEH before hooking; falls back to safe passive proxy mode on any future game update.
- Optional `goh_fast_load.ini` (`[FastLoad]` `enabled=0/1`) next to `VERSION.dll`.
- Concurrent-readable UTF-8 log at `%LOCALAPPDATA%\digitalmindsoft\gates of hell\log\goh_fast_load.log` (`_wfsopen(..., _SH_DENYNO)`).

### Verification
- Build: MSVC 14.51 (`VS 2026 BuildTools 18.6.2`) + CMake 4.4.4 + Ninja 1.13.2, `/W4 /WX /MT` — 0 errors, 0 warnings.
- Artifact: `VERSION.dll` — `181,248` bytes, SHA-256 `5CF13B9DD1DA9188FE547A3C84547317250A2E89F655577928565E15C2A20A29`.
- Binary audit: 17/17 exports, `KERNEL32.dll` only import, minimal clean binary.
- Unit tests (`test_version_proxy.exe`): 6/6 PASS.
- Live engine validation: Fast-Load Cache logic verified in-game on `v1.0.6.9-fd5c5ce0f` with heavy modpack (Horten's Frontline + GS2 Gore).
