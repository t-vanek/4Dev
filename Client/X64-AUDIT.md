# Windows client x64 migration — 2026-12-13

Starting revision `5bac62a`. The tested machine uses Windows x64, Visual Studio 18
and the bundled LLVM tools. See [build and rollback](BUILD-CMAKE.md).

## Findings and changes

| Check | Finding | Change |
|---|---|---|
| Architecture | The original `Game/TClient.exe` was I386 and imported `d3d9.dll` and `d3dx9_43.dll`. The repository already had an x64 preset. | Select `clang-nod3d9-x64` by default in `build.ps1`. Retain x86 for rollback. |
| Dynamic loading | The first x64 link had no D3D9 imports but retained SDL's `D3D_LoadDLL` and `Direct3DCreate9` probe. | Disable only that adapter query for bgfx-only Windows builds and preserve its SDL entry point as unsupported. |
| Deployment | The two local DLLs in `Game` are x86. The first side-by-side run also wrote a separate settings file. | Place the x64 EXE in its own folder, use system DLLs, resolve settings from the game working directory and select the new relative path in the launcher configuration. |
| Wire format | Both guild-skill callers supplied one WORD. Counting a decayed pointer sent two words on x86 or four on x64, reading beyond the array. Map rejects more than two. | Serialize action, count 1 and a single skill ID. Map tests exercise both the single-word and older two-word forms. No server runtime changes. |
| Memory | The word filter freed an array with scalar delete. The loading scene cleared two constructed CT3DImage objects with ZeroMemory. | Use delete[] and value-initialize the scene to preserve its image objects. |

## Verification and limits

- The linked PE is AMD64 PE32+. The Ninja graph excludes the legacy SDK path,
  TRenderD3D9.cpp and the d3d9/d3dx9 import libraries. The verification target checks
  the executable, including known ASCII DLL and loader strings. It rejected the old x86
  executable and a test copy of the x64 image with a D3D9.DLL marker appended.
- Two 24-second startup checks used separate copies of the game configuration and the
  same game data. Each resolved the launcher path, started the executable directly with
  loopback arguments and no renderer override, observed a responsive 4Story window,
  and closed with exit code 0. D3D12 and D3D11 loaded respectively. Neither process
  showed D3D9 or D3DX9 in the sampled module list. These samples cover startup only.
- All 11 GuildSkillTests passed. They exercise server handling of constructed packets.
  They do not capture traffic from a live game session.
- The legacy code, compatibility types in TD3D9Types.h and old SDK files are retained
  for other build profiles. D3D11 and D3D12 are still valid bgfx backends.

## Remaining checks

1. Exercise the WPF patch-and-play flow and log in to a test server. Check character
   selection, first map, inventory, guild skill buy/renew, zone change, logout and reload.
   Verify saved state after a test server restart. No live account or SQL writes were used here.
2. Run a longer map transition and texture-loading test. Compare frame times and memory
   with x86 under identical conditions. Startup checks do not establish an FPS improvement.
3. Review the remaining compiler warnings, especially CTChart::Format variadic argument
   promotion and typed destruction in T3D.h. Review the resource ID conversions in
   CTClientWnd separately from live pointers. Test Vulkan and OpenGL before claiming parity.
