# Building the client with CMake

The Windows default in `Client/build.ps1` is `clang-x64` (Release). SDL3 handles
the window and input. Only bgfx renders the game. D3D11 and D3D12 remain available.

## Requirements

Install Visual Studio with Desktop development with C++, the Windows SDK, CMake tools
and the C++ Clang compiler including clang-cl, lld-link and llvm-readobj. Import the
repository's `.vsconfig` in Visual Studio Installer. No June 2010 DirectX SDK is needed
for either Windows preset. CMake rejects 32-bit and non-x64 compiler targets.
Use the Client folder in Visual Studio with CMake. The old Win32 solution is retired.

## Build and run from the repository root

```powershell
.\Client\build.ps1           # build and verify without deploying
.\Client\build.ps1 -Deploy   # also stage Game\x64\TClient.exe
cd Game
.\x64\TClient.exe 127.0.0.1 4816
```

The script selects the developer shell and temporarily uses UTF-8 output for Ninja.
The default build writes to `build\clang-x64\bin`. The VerifyClient target
checks AMD64, PE32+, imports and legacy D3D9 loader strings before deployment.
In a configured x64 developer shell, the equivalent build from `Client` is

```powershell
cmake --preset clang-x64 -DTCLIENT_DEPLOY_TO_GAME=OFF
cmake --build --preset clang-x64
```

The launcher reads `exe=x64\TClient.exe` under `[Launcher]` in `Game\config.ini`.
Keep the working directory at `Game` for data and settings. Do not copy the x86
`dbghelp.dll` or `GdiPlus.dll` into `Game\x64`. Windows supplies the x64 libraries.
This build uses the caller's privileges and needs write access to the settings file.

## Measure rendering

The debug overlay and per-view profiling are off by default. To enable them for a
diagnostic session, set `$env:TCLIENT_BGFX_PROFILE = '1'` before launching the client.
Use the separate CSV capture for benchmarks. It works with the overlay off, uses
exclusive file creation and records one row per completed frame interval. A new
filename is required for every run. Only numeric rendering counters are recorded.

From the repository root, use a short run of at least 20 seconds, then close the game
normally. Keep the resolution, renderer, camera, scene and window focus consistent.

```powershell
$trace = Join-Path $env:TEMP ("4dev-" + [guid]::NewGuid() + ".csv")
$env:TCLIENT_FRAME_CSV = $trace
$env:TCLIENT_BGFX_PROFILE = '0'
try {
    Start-Process -FilePath (Resolve-Path .\Game\x64\TClient.exe) -WorkingDirectory (Resolve-Path .\Game) -ArgumentList '127.0.0.1','4816' -Wait
} finally {
    Remove-Item Env:TCLIENT_FRAME_CSV, Env:TCLIENT_BGFX_PROFILE -ErrorAction SilentlyContinue
}
python .\Client\frame_times.py --start 8 --end 15 $trace
```

The Python 3 script accepts multiple CSV paths and groups samples by elapsed time.
For a gameplay capture, select a window after entering the world. The median and
nearest-rank p99 are milliseconds between presents. Submit time includes driver
waits. Texture bindings count calls to bgfx, while UV builds count CPU preparation
of texture-coordinate uniforms. The failure counter is cumulative since startup.

### World comparison

To measure the same scene twice per pair, add `$env:TCLIENT_WORLD_AB = '1'` before
the launch above and clear it in the same finally block. Leave the client in the
foreground and the camera stationary for at least 30 seconds from entering the
map. Use one client. Close the client normally and run the following command.

```powershell
python .\Client\world_times.py $trace
```

Only the gameplay object pass marks a world frame. Period 0 warms up for 4 s,
then periods 1/3/5 use the reference paths and 2/4/6 the optimized paths for
4 s each. Period 7 resumes optimized rendering. The first six timed periods of
the first visit are analyzed. The comparison shares the same binary, common
bookkeeping and warmed resources. It does not measure a cold map load.

Mean FPS uses elapsed time. The summary shows median per-frame counters except
for totals and peak failures. Objects time is CPU wall time for the BSP and map
object passes including lighting. Static objects include vegetation and scenery,
dynamic objects include actors, and skinned draws may include more than one
draw per character. Camera hits count reused camera calculations for static
objects. Direct levels count supplied BGRA upload levels written straight to
bgfx memory. Compressed uploads keep their previous path. Compare counts and
timings together, since the world keeps animating during a capture.

### D3D12 texture transfers

Set `$env:TCLIENT_WORLD_AB = 'upload'` instead of `'1'` for this test on D3D12.
Keep the client in the foreground and run back and forth along the same route
for a minute. Allow 8 seconds of warmup and six 8-second periods. The title
contains `[TEREN A/B]`. The same world_times.py command reads both capture types.
This mode leaves the earlier camera, skeleton and decoding changes on in every
period. Odd periods use the original staging allocations and surface blits.
Even periods enable the transfer pool, small texture reuse, and terrain fast
paths. Period 7 continues with these optimizations enabled.

Compare frames with similar transfer sizes and copy counts. An upload frame
has nonzero D3D12 staging bytes, including row padding. Pooled and dedicated
copies count subresources. New pages are lazy allocations of 2 MiB each, up to
32 pages (64 MiB). Each command list allows 8 MiB for geometry copies up to
256 KiB and 8 MiB for larger geometry. Both use the same pages as textures.
The released_resources column counts resources released from completed command
lists in the frame. Large transfers and busy pages use dedicated allocations without
waiting for reuse. Reused textures count small single-level BGRA handles. The
terrain counter counts eligible equal-size R5G6B5 and A8 surface rectangles in
both modes. It does not identify a specific asset. The slow-frame threshold
is 1/60 s. Results include all timed frames, including spikes.

### Profiling long frames on D3D12

Set `$env:TCLIENT_WORLD_AB = 'stalls'` with the CSV settings above for the
[SPIKY A/B] test. Keep the same route through the world for one minute.
The warmup lasts 8 seconds. Odd 8-second periods use the earlier implementation,
even periods add shared staging for geometry, faster page retirement when the
fence has completed, more reusable texture sizes and terrain index scratch
storage. Previous texture optimizations stay on. Period 7 leaves the new paths
on. The normal client uses these paths by default and does not record timings.

```powershell
python .\Client\world_times.py $trace
python .\Client\frame_spikes.py $trace --count 10
```

The second command reports the largest three measured intervals per frame.
Frame numbers start at one after warmup. Timings are CPU wall times, including
waits and scheduling delays. They are not GPU execution times. The fence wait
times waiting on the completion event, present measures the swap chain call,
and latency measures the separate frame latency wait. Buffer creation and data
transfers are separate. The submission and game residuals are uninstrumented
work plus timer rounding. CPU texture upload may be inside the object or UI
pass and is intentionally excluded from the sum. A missing or interrupted
period invalidates a comparison.

For a Windows x64 CRT invalid-parameter failure, optionally set
`TCLIENT_CRT_TRACE` to a new local path before launch. The handler writes only
64-bit little-endian executable-relative return addresses on that error. Use
the exact build's PDB for symbolization. The CRT's failure handling is retained.

## Windows builds

The other supported Windows preset is `.\Client\build.ps1 -Preset msvc-x64`.
Run `.\scripts\build-client.ps1 -Deploy` to publish the x64 client and WPF launcher.
Publishing the launcher requires the .NET 10 SDK and running it requires the x64 .NET 10
Desktop Runtime. Both WPF and CLI select x64/TClient.exe when the launcher setting is
missing or still names the old root executable. Windows overrides must be native x64 images.

## clang-cl

Needs the *C++ Clang Compiler for Windows* component (in `.vsconfig`). clang is the compiler of
the Linux/macOS port, so keep this preset building. What it requires from the code:

- No `&Type(...)` on temporaries: use `TTEMP(Type(...))` (T3D.h), valid until the end of the
  full expression like before.
- No `CString` passed to `...` (Format, printf, CTChart::Format): cast it, `(LPCTSTR)str`. With
  clang the call would abort at runtime.
- No non-ASCII narrow string literals that reach the game: clang only has a UTF-8 execution
  charset, so write CP949 bytes as `\x` escapes (TRACE/ASSERT texts and comments may stay).
- No temporaries bound to non-const references, no narrowing in `{...}` initializers,
  `&Class::Method` in message maps, no `struct X()` constructors.

## Experimental world graphics (Windows x64, D3D12)

After building with -Deploy, run Client/Merit-grafiku-4.7.cmd from the
repository with Python 3 on PATH and the local server running. Use the classic
argument for a comparison run. Each run writes a fresh trace and summary under
.runtime/graphics. Wait ten seconds in the world, open and close the character
panel twice and walk the same route. Compare the first opening separately
from subsequent openings. The panel report uses changes in draw count, skinned
geometry and views to identify a likely opening. The exact transfer size can
change with equipment, UI content and incremental preparation.

For 4.7, turn the camera near NPCs, select a character, change equipment,
then mount and dismount if available. Check for detached equipment, duplicate
outlines, missing riders and unstable hair shadows. Exit normally after about
a minute. The report counts player color passes including mounted draws,
excluding UI and transparent depth prepasses. A missing pose can also be
a non-character object. Counters do not verify the final pixels.

### Graphics and interface tabs (4.8.2)

Use `Client/Merit-grafiku-4.8.cmd` to capture a session. Open Nastavení > Grafika.
The first row selects the rendering device (GPU or Microsoft WARP on the CPU)
and DirectX version. Both changes apply after restarting the client. The footer
reports the active device and any pending change. The optional `TCLIENT_DEVICE_LOG`
records the active renderer, vendor and device IDs in a new file.

`[Settings]` in `Game/config.ini` stores the pair in `BGFXRenderer`. Values are
`D3D11`, `D3D12`, `WARP11` or `WARP12`. To recover from a slow software launch,
start with `TCLIENT_RENDERER=D3D12` and select the desired hardware setting
or edit the key with the client closed. The environment overrides the file.
The existing Auto, Vulkan and OpenGL selections remain available in the file.

VSync beside the FPS cap stores PresentationInterval (1 or -2147483648)
and takes effect on restart. The character contact shadow toggle beside
FXAA changes ObjSHADOW live, independently of CSM and the map shadow.
The original engine detail level can still suppress these shadows.

Nastaveni > Rozhrani controls same-name monster labels (GroupMonNames,
GroupMonNamesNear in world units and GroupMonNamesRatio as a percentage).
These changes apply live. The sample previews Font, FontSize and FontQuality.
Use the save button to commit the three together for the next launch.
Switching tabs discards an unsaved font preview. Selecting the default font
restores the skin face, 100% and antialiasing in the preview.

Regression check with a disposable copy of config.ini:
1. Move a gauge and rename a chat tab. Select each reset and cancel it.
   Confirm that the custom gauge and title remain.
2. Confirm chat reset. Check default tabs, filters and one result window.
   The gauge position must remain. Rename a chat tab again.
3. Confirm panel reset. Check gauge, minimap, hotkeys and inventory anchors.
   The chat title must remain. Restart to verify both layouts.
4. Toggle grouping off and verify the distance and strength are disabled.
   Turn it on and change both. Set the font to Verdana 120%, toggle smoothing,
   save and restart. Check the sample, login label and all four tabs.
5. Check VSync and the shadow toggle after restart and restore defaults.

The second row selects classic or modern rendering and a quality preset.
Modern effects require DirectX 12. Ghost scenes keep the standard path.
Switching to classic skips the modern passes immediately. Once allocated,
their render targets remain cached until logout, device reset or shutdown
so toggling back can reuse the same buffers. Water and each CSM resolution
are allocated on demand. All three CSM pairs together use about 30 MiB
before driver allocation overhead.
Click the left or right half of a control to step backward or forward.
Hover over a row to see its description. Effect changes are live and saved
under `[Graphics]`. The measurement launcher prefers modern rendering on
first use and respects the saved mode thereafter. Pass `classic` or `modern`
to force that startup mode for a diagnostic run.

| Preset | CSM size / range | SSAO samples | Water reflection steps | Wind | FXAA | Bloom |
| --- | --- | --- | --- | --- | --- | --- |
| Low | Off | Off | Legacy water | Weak | Off | 0% |
| Medium | 768 / 32 | 4 | 8 | Normal | On | 50% |
| High | 1024 / 52 | 7 | 16 | Normal | On | 75% |
| Ultra | 1536 / 76 | 10 | 16 | Normal | On | 100% |

Changing an effect creates a custom profile from the displayed values.
Switching presets preserves this custom profile, exposure and FPS limit.
Restore graphics resets effects to Ultra, exposure to 100% and FPS to
uncapped. It retains custom values and the selected rendering device.
Bloom at zero disables extraction. Wind changes motion only. The System
map shadow setting is for classic terrain and is disabled in modern mode.

The FPS limit applies to menus and gameplay even without CSV logging.
Explicit pacing tests override it without changing settings. Check for
16.7 ms frames at 60 FPS. Test CSM outdoors by toggling off and back on.
Check that shadow draws fall to zero and return while wind stays active.
Verify a saved renderer by comparing the device log after relaunch.
Check closing the client both during initial loading and at the login screen.

If requested, `TCLIENT_FX_LOG` must point to a new file.
It records the first and each 120th processed world frame, resolution, submitted
shadow/water/wind draws and view count at resolve. Use `TCLIENT_FRAME_CSV` for
frame times and leave `TCLIENT_WORLD_AB` unset for a continuous test.

The two D32F sun views share visible scene geometry, with a 16–20 unit blend
and a 60–76 unit fade. Off-camera casters are not added. The camera target is
RGBA16F with sampleable depth. Water reads a separate pre-water snapshot, with
screen-space reflections and refraction. Wind uses alpha-tested non-colliding
map props with reviewed foliage materials as candidates. Lighting and SSAO use normals reconstructed from depth.
Quarter-resolution bloom and FXAA precede the SDR resolve. This does not switch
the monitor into HDR mode. Rebuild the generated shader header with
`Client/build-shaderc.ps1 -Compile` after editing the shaders.

On Windows D3D12, compare equal in-world intervals with the same route and foreground
window. Exclude the first interval on each entry. The CSV's fence_us measures CPU
blocking on the queue, including event setup. flip_wait_us and reuse_wait_us are
subsets of that time, not extra costs. Other waits can occur on queue exhaustion,
readback or reset. fence_waits counts blocking attempts and fence_deferred counts
nonblocking returns. queue_submissions counts submitted lists, not draws. The GPU
timestamps in gpu_sample_us arrive asynchronously. Deduplicate gpu_sample_frame
and do not attribute a value to the CPU row on which it arrived.

For a pacing comparison, set TCLIENT_PACING=compare in the environment of the
measurement launcher. Keep the game in the foreground with a fixed camera for
at least 128 seconds. Each world entry starts with 8 seconds of warmup, then
eight 15-second periods alternating uncapped and 240 FPS, then uncapped again.
TCLIENT_PACING=240 selects a steady 240 FPS target during world captures only.
Without this variable the renderer adds no delay. pace_us measures time spent
in the limiter. foreground is 1 for the active Windows game, 0 in background,
and -1 if unavailable. No window titles or other process data are recorded.

For visual QA compare matching routes and camera angles with each profile.
Check moving shadows near the split, water at screen edges, stationary roots,
rigid props, sharp text and resize. Compare P99 and long frames as well as mean FPS.

## Notes

- Do not add `/Gy-`: `/O2` implies `/Gy`, which `/OPT:REF` needs to drop unused functions
  (without it the exe grows by about 490 KB).
- Add source files to the corresponding `CMakeLists.txt`.
