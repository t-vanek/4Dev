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

### GRAFIKA 4.9 — terrain and water checks

The modern DX12 path now scales the sun highlight on terrain to 25%,
uses a +0.25 mip bias on repeating detail textures that have mipmaps,
and tints the fallback reflection near the horizon using the map fog.
These are initial tuning values. Original textures and presets stay intact.

Run `Client\Merit-grafiku-4.9.cmd full` with DirectX 12 selected.
The optional argument controls only that process. The default is `full`.

| Argument | Difference from the baseline |
|---|---|
| `baseline` | Previous modern lighting, filtering and water |
| `nobloom` | Disable bloom extraction and composition |
| `nosheen` | Suppress the non-actor highlight in the lighting pass |
| `terrain` | Reduce highlights on terrain only |
| `filter` | Adjust detail mip bias only |
| `sky` | Match the outdoor fallback reflection to the horizon |
| `mask` | Show ground in turquoise for inspection |
| `full` | Combine terrain, filter and sky |

Use the same profile, camera, route and resolution for each comparison.
Check the mask around overlapping tiles, characters, fences and foliage.
Compare the portal path and low camera angles over grass. Turn toward a
river bank to check reflection edges. Verify indoors and under water.
For timing, alternate baseline and full runs three times with the game in
focus. The report separates foreground frames and deduplicates delayed
GPU samples by ID. The pass log records the selected variant, terrain
draws, detail draws and detail draws with mipmaps. A zero count for the
last group means the mip adjustment was inactive in those samples.

After building the client, run the embedded shader regression from the
repository root in an x64 Visual Studio developer shell with clang-cl on PATH.
The target is excluded from normal builds. It uses D3D12 WARP offscreen.

```powershell
cmake --build build/clang-x64 --target WorldShaderTest
.\build\clang-x64\bin\WorldShaderTest.exe
.\build\clang-x64\bin\WorldShaderTest.exe --gpu
```

This tests synthetic surface tags with and without a water snapshot, plus
the water shader above and below the surface. The actual map draw order,
texture coverage and frame times still require an in-world run.

### GRAFIKA 4.10 — shadows and characters

Run `Client\Merit-grafiku-4.10.cmd full` in modern DirectX 12. Each run
writes a new `.runtime\graphics\grafika410-*` series. The optional argument
affects that process only. Leave `TCLIENT_WORLD_AB` unset for this test.

| Argument | What to compare |
|---|---|
| `baseline` | 4.9 camera-only casters and the previous shadow sampling offset |
| `selection` | Add off-camera static casters to the near split, keeping the previous offset |
| `full` | Also align sampling to the light projection. This is the default |
| `nocontact` | Compare full with the projected contact patch disabled |
| `noactorao` | Compare full with SSAO disabled on actor pixels only |

Keep the ground in frame and rotate past a tree until the trunk leaves
the view. Compare the same camera path in baseline, selection and full.
Only loaded outdoor scenery outside the camera draw list can contribute
extra depth. The light direction and the camera bound the candidate set.
Inspect `offscreen_draws` and its foliage subset `offscreen_foliage` in
the pass log. They count submissions, not visible shadow pixels. On Low
with CSM disabled both should be zero. Ultra still uses two 1536-square
D32F maps. Check the blend between 16 and 20 world units before considering
a resolution change.

Compare the character at rest and in motion on sunlit ground, in tree
shade and indoors. The model supplies its own lighting and receives no
additional specular term from depth normals. Check the player draw count
and equipment, including mounted poses. Alternate three warmed 60-second
foreground runs of baseline and full at the same FPS cap and camera route.
Repeat the shader test above for the split blend, sampling offset, actor
sheen and off-camera caster geometry. The test does not require game data.

### GRAFIKA 4.11 — antialiasing and model detail

Modern DX12 offers Off, FXAA and SMAA 1x High in the graphics tab. The
saved key `FXAA` accepts 0, 1 or 2. Low still disables AA and the other
presets keep FXAA. Only the world is filtered. Names and HUD follow the
resolve. The shader and lookup tables in `Lib/3rdParty/smaa` are pinned
in its README. Regenerate the embedded shaders after editing them. SMAA
allocates RG8 and RGBA8 targets at world resolution on first use and
falls back to FXAA if the extra programs or targets are unavailable.

Run `Client\Merit-grafiku-4.11.cmd` with one optional argument. The
default `profile` follows the live graphics setting. `baseline` forces
FXAA with the original detail selection. `off`, `fxaa` and `smaa` force
the indicated AA with visual stabilization enabled. These overrides last
for one process. Compare baseline with fxaa for model transitions and
fxaa with smaa for edges. Use the same camera path, profile and FPS cap.
Inspect stationary roof edges and thin fences, move past leaves, then
approach and retreat from characters. Repeat at 1920x1080 and 3440x1440.

The `.runtime\graphics\grafika411-*` pass samples record the actual AA,
stabilization flag and leaf submissions with mip levels available.
The `-lod.csv` trace records first sightings and changes per instance and
mesh. File index and mesh position identify the resource. A previous
level of -1 starts a sequence. Compare raw and shown changes within
continuous sequences. Off-camera shadow draws are marked separately.
Adjacent LODs use a 3% band on either side capped at 0.75 world units and
a quarter of the closest gap. Discontinuous observations, scale changes,
multi-level jumps and unordered thresholds use the original selection.
Picking and collision continue to use their existing mesh queries.

Run WorldShaderTest on WARP and the GPU as above. It checks a shallow
edge against geometric coverage, 1px line brightness, both native
resolutions, repeated camera crossings and discontinuous detail changes.

#### Repeated FXAA and SMAA performance comparison

Run `Client\Merit-grafiku-4.11.cmd orbit` for 3440×1440 and
`Client\Merit-grafiku-4.11.cmd orbit1080` for 1920×1080 in separate
sessions with Modern DX12 on the GPU, Ultra, exposure 100% and the 144 FPS cap. The test
disables VSync for this process only. The settings menu still displays
the saved VSync and AA choices. Close all panels and keep the game in
the foreground. Log in once at a safe outdoor spot. Leave the character,
camera controls and settings alone until the camera stops after the
sixth run (about seven minutes per session). The client sets the test
resolution before creating the device, skipping the resolution write on
exit. The original run logged DXGI_ERROR_DEVICE_HUNG near a planned
resolution switch. Keep the two captures separate so neither includes
the cost of resizing or rebuilding targets.

The test adds a yaw offset to the rendered camera. Each measured minute
contains three 20-second orbits. Each resolution gets 20 seconds to warm
both shaders before the first run, then five unmeasured seconds at each
switch. Six runs alternate FXAA and SMAA with LOD stabilization enabled.
Losing focus, moving, changing camera settings or changing profile
restarts the affected run. A different position between runs makes the
series unsuitable for comparison. Start a fresh series in that case.

Use `python Client/aa_report.py .runtime/graphics/aa411-<id>-<id>` to
repeat the calculation. Pass both prefixes to compare the two series.
The per-frame capture records the resolved AA,
the submitted bgfx frame number and the camera anchor. Match unique
`gpu_sample_frame` values to `submitted` before selecting the time range
so delayed GPU samples stay with their original run. Only complete
foreground intervals from 0 inclusive to 60 seconds exclusive count.
Compare the median of the three run P99 values for each method and
resolution. Inspect GPU sample coverage, frame spikes, the effect log
and run-to-run spread before drawing conclusions. The general capture
summary also includes warming and interrupted attempts.

### GRAFIKA 4.11.1 — live resolution changes

The resolution menu queues the requested size. After rendering, the client
applies the last request and only commits the camera, UI and saved size
after the renderer accepts it. DX12 submits the swap chain reset separately
with `BGFX_FRAME_FLUSH`. The client uses single-threaded bgfx, so the
result is available before the next scene. If DXGI refuses a resize while
the device is still valid, the old buffers and dimensions remain in use.
An actual device removal still requires restarting the client.

The window resize keeps map resources, the minimap and fixed-size shadow
maps. It replaces the depth surface together with its texture cache key.
Screen-sized effects are allocated again on first use.
Only the projection matrices and camera dimensions change during a
resolution switch. The player's camera direction and zoom are preserved.

On D3D12 the renderer clears previously used descriptor slots after the
heap's fence completes. A draw with no bound textures also sets its own
descriptor table. `WorldShaderTest` fills the rotating heaps with a known
texture and verifies that a sparse table and a fully empty draw both
read zero for an unbound 2D texture. The test deliberately keeps the
source alive so an old descriptor can be detected without a GPU fault.

In the configured Windows developer shell with the D3D12 debug layer installed,
run the following from the repository root.

```powershell
cmake --build build/clang-x64 --target ResizeTest
.\build\clang-x64\bin\ResizeTest.exe
.\build\clang-x64\bin\ResizeTest.exe --gpu
```

The hidden window uses the game renderer on WARP or the hardware GPU.
Each run checks invalid sizes and 24 transitions between 3440×1440 and
1920×1080. It covers classic rendering, modern rendering with AA off,
FXAA and SMAA, including consecutive switches and a skipped Present.
The test checks surface sizes, actual submitted dimensions, device status
and validation errors. It requires no account. Separately, check the
resolution menu in the world, camera framing, UI layout and logout.

For the in-world regression, start with a 3440×1440 desktop and client,
then run `Client\Merit-grafiku-4.11.cmd resize`. Log in at a safe outdoor
spot and leave the game in the foreground with the player visible. The test
requests four changes through the game's resolution command. It starts at
3440×1440 with SMAA, visits 1920×1080 and 3440×1440 with FXAA, then
1920×1080 and 3440×1440 with SMAA. The saved AA setting resumes afterward.
The test skips saving the temporary dimensions even on an early exit.

Check `.runtime/graphics/resize4111-*-bgfx.txt` for four successful
`ResizeBuffers1` results and a final `ResizeCheck step=4` line ending in
`PASS`. Each step requires foreground world frames with a player draw,
matching camera, UI basis, scene and output sizes, the expected AA mode,
and zero skipped draws or texture failures. Allow six seconds for the
first step and three for each subsequent step. A step that cannot pass
within 20 seconds of foreground play logs `FAIL`. The companion frames CSV
also records invalid frames for diagnosis.

For diagnosis set `TCLIENT_DRED=1` and `TCLIENT_BGFX_LOG` to a new writable
file path before launch. The log includes the frame, sizes, fence progress
and results of ResizeBuffers1 and GetBuffer. DRED is opt-in to keep its
overhead out of normal play and performance measurements.

### GRAFIKA 4.12 — characters, attachments and shadows

The modern world pass uses animated normals for a soft outdoor fill on
depth-writing characters. Only attached pieces get a broad sky reflection.
Armor in the body mesh uses the body lighting. The fill fades over 12–32
world units. Close shadow maps use cubic weights on the existing 4×4
samples. Character AO rolls off in deep creases. No new render targets,
texture assets or settings are required.

Run `Client\Merit-grafiku-4.12.cmd` with one of these optional arguments.

| Argument | Result |
| --- | --- |
| `baseline` | Disable both 4.12 changes |
| `light` | Enable only the character and attachment lighting |
| `shadows` | Enable only the near filter and actor AO adjustment |
| `full` | Enable both changes (default) |
| `compare` | After 12 seconds in the world, save two consecutive frames in Game/Img, baseline then full, and continue with full |

For comparison, stand outdoors with a close view of the character and
keep the camera still. Animation and particles continue between frames.
The captures use the normal in-game screenshot path and may include UI.
The passes CSV includes the two switches, counts of eligible body and
attachment draws and the capture index. Avoid capture mode for timings.

## Notes

- Do not add `/Gy-`: `/O2` implies `/Gy`, which `/OPT:REF` needs to drop unused functions
  (without it the exe grows by about 490 KB).
- Add source files to the corresponding `CMakeLists.txt`.
