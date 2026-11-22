# MODLOG — GoH Fast-Load Cache

## v1.0.0 (2026-11-22)

### Summary
- Initial standalone, 100% cheat-free release of **GoH Fast-Load Cache** (`VERSION.dll`) for *Call to Arms — Gates of Hell: Ostfront* (`call_to_arms.exe v1.0.6.9-fd5c5ce0f`, Steam buildid `26734796`).
- Caches parsed `InteractionEntity` scripts (`/set/interaction_entity/entity.set` and includes) in RAM across scene/menu transitions while preserving automatic invalidation on `Core::DoneForMod`.

### Architecture & Security
- Minimal x64 `VERSION.dll` proxy forwarding all 17 `C:\Windows\System32\version.dll` exports.
- Imports ONLY `KERNEL32.dll` (static MSVC `/MT` runtime + static MinHook). Zero ImGui, zero DirectX/DXGI hooks, zero network calls, zero cheat features.
- Activates strictly inside `call_to_arms.exe` (passive proxy in editor, server, workshop uploader, and all other processes).
- Verifies 16-byte prologues of all 3 hooked functions (`Core::DoneForMod`, `InteractionEntity::Done`, `InteractionEntity::Reload`) under SEH before hooking; falls back to safe passive proxy mode on any future game update.
- Optional `goh_fast_load.ini` (`[FastLoad]` `enabled=0/1`) next to `VERSION.dll`.
- Concurrent-readable UTF-8 log at `%LOCALAPPDATA%\digitalmindsoft\gates of hell\log\goh_fast_load.log` (`_wfsopen(..., _SH_DENYNO)`).

### Verification
- Build: MSVC 14.51 (`VS 2026 BuildTools 18.6.2`) + CMake 4.4.4 + Ninja 1.13.2, `/W4 /WX /MT` — 0 errors, 0 warnings.
- Artifact: `VERSION.dll` — `181,248` bytes, SHA-256 `5CF13B9DD1DA9188FE547A3C84547317250A2E89F655577928565E15C2A20A29`.
- Binary audit: 17/17 exports, `KERNEL32.dll` only import, 0 cheat/overlay strings.
- Unit tests (`test_version_proxy.exe`): 6/6 PASS.
- Live engine validation: Fast-Load Cache logic verified in-game on `v1.0.6.9-fd5c5ce0f` with heavy modpack (Horten's Frontline + GS2 Gore).
