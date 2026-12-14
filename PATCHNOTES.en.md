<h1 align="center">4Dev</h1>

<p align="center">
  <strong>Release notes</strong><br>
  <a href="PATCHNOTES.md">Čeština</a> · <strong>English</strong>
</p>

<p align="center">
  <a href="README.en.md">Back to README</a> ·
  <a href="INSTALLATION.en.md">Installation guide</a>
</p>

**October 25 – December 14, 2026 · Client through GRAFIKA 4.12 · .NET server**

The Windows client now runs exclusively on **64-bit systems**. The optional modern graphics mode adds dynamic shadows, water reflections and wind animation for vegetation. Regular teleports no longer replay the opening cutscene. On two tested routes, loading the destination map alone took 93–110 ms, down from 625–1,125 ms.

[GRAFIKA 4.12](#grafika-412) · [GRAFIKA 4.8.2](#grafika-482) · [For players](#notes-players) · [Added](#notes-added) · [Fixed](#notes-fixed) · [Performance](#notes-performance) · [Removed](#notes-removed) · [Servers and tools](#notes-servers) · [Limitations](#notes-limits) · [History](#notes-history)

<a name="grafika-412"></a>

## GRAFIKA 4.12 · Characters, equipment and shadows

In modern DirectX 12 mode, nearby characters outdoors receive soft light from the sky. The lighting follows the animated surface and fades with distance. Attached equipment gets a broad sky reflection. Armor built into the body mesh shares the character's lighting.

Nearby shadows retain finer details. Ambient occlusion (SSAO) darkens clothing folds less aggressively. Shadow map resolution and sample counts remain unchanged.

### 4.11.1 · Crash fix when changing resolution

The client finishes the frame before switching resolution and updates the camera and interface dimensions only after the switch succeeds. It preserves the viewing direction and zoom level. We also fixed a DirectX 12 issue where an empty texture slot could still reference a previously used texture.

The live client completed four switches between 3440 × 1440 and 1920 × 1080 with FXAA and SMAA. In 4.12, a separate test completed another 24 switches on the GPU and 24 on WARP without validation errors. Losing the graphics device still requires a client restart.

### 4.11 · Antialiasing and model detail transitions

In the **Grafika** (Graphics) tab, choose **FXAA**, **SMAA 1x** or turn antialiasing off. Low keeps it off and the other presets use FXAA. Names and the interface render after world antialiasing. Models switch back and forth less often when the camera moves near a detail threshold.

We measured three one-minute runs per method and resolution on the same camera path with the Ultra preset and a 144 FPS cap. The table shows the median of the three 99th-percentile GPU times (P99). Lower is better.

| Resolution | FXAA | SMAA 1x |
|---|---:|---:|
| 3440 × 1440 | 4.058 ms | 4.245 ms |
| 1920 × 1080 | 2.767 ms | 2.584 ms |

At 3440 × 1440, SMAA added 0.187 ms on the test machine. At 1080p the ranges overlapped and FXAA performed better in two of the three pairs. The lower median for SMAA at 1080p does not establish a consistent advantage.

### 4.10 · Shadows when turning the camera

A nearby shadow can remain on the ground when a tree or another loaded static object moves out of view. We also corrected an offset along shadow edges and aligned the shading of characters and attached equipment.

### 4.9 · Terrain and water

Terrain reflects less glare in sunlight. We adjusted texture filtering for repeating surface details. Where a scene reflection is unavailable, the water near the horizon picks up the map's fog color.

### Client security and documentation

- We removed a DLL disguised as `MON113.TAC` from the Windows package. Pre-deployment checks verify executables, imported assets and all 18 original MON113 animations in the Gameforge archive.
- The client no longer runs commands from `Event.loc`, downloads remote cloak images or installs a global keyboard hook. We restricted web link destinations and removed unused hardware identification and email components.
- The [project overview](README.en.md), [installation guide](INSTALLATION.en.md) and release notes are available in Czech and English. The README clarifies the project's community goal.

<a name="grafika-482"></a>

## GRAFIKA 4.8.2 · Graphics and interface settings

Open **Nastavení** (Settings) to change these options without editing `config.ini`. Version 4.8 added **Grafika** (Graphics) alongside **Hra** (Game) and **Systém** (System). Version 4.8.2 adds **Rozhraní** (Interface).

### Graphics

- **Device and DirectX.** Choose GPU rendering or Microsoft WARP software rendering on the CPU, and DirectX 11 or 12. WARP is slower and mainly useful for troubleshooting. The footer shows the active device.
- **Mode and quality.** DirectX 12 lets you switch between classic and modern graphics while playing. DirectX 11 uses classic mode. Low, Medium, High and Ultra presets preserve your Custom settings, exposure and FPS cap.
- **Effects.** Adjust CSM shadow quality and range, SSAO, water, wind, FXAA, bloom and exposure. A separate switch next to FXAA controls simple shadows beneath characters.
- **Frame rate.** VSync sits beside the FPS cap. The cap applies in menus too. Choose a preset from 30 to 360 FPS or leave the frame rate uncapped.

### Interface

- **Monster names.** Group identical labels, change the distance threshold and grouping strength, or turn grouping off. Changes apply immediately.
- **Fonts.** Choose a font, adjust its size from 90% to 120% and preview smoothing on Czech text. **Výchozí písmo** (Default font) restores the original settings in the preview. Select **Uložit písmo** (Save font) to keep your changes.
- **Layouts.** **Obnovit chat** (Reset chat) restores the default chat windows, tabs and filters. **Obnovit panely** (Reset panels) returns the action bars, gauges, minimap, quest tracker and inventory windows to their original positions. Each action requires confirmation and leaves the other layout intact.

**Restart the client** to apply device, DirectX, VSync and saved font changes.

### Fixes and verification

- The client reuses shadow maps and reflection textures when switching modes and presets. In a gameplay test, switching from Custom to Low twice no longer triggered the previously observed DirectX 12 error.
- Fixed issues with closing the client during loading, font smoothing and text wrapping on the login button at larger font sizes. Reloading a saved layout no longer duplicates detached chat windows.
- Tests on a separate configuration verified persistence after restart, cancellation and confirmation of each layout reset, and restoring default chat from three detached windows.

### In-game measurement

At 3,440 × 1,440 on a GPU with DirectX 12 and a 144 FPS cap, the client averaged **142.9 FPS** during the first uninterrupted foreground interval after entering the world. The sample covered 8,036 frames in 56.25 seconds. 99% of frames took at most 8.09 ms. Two frames exceeded 100 ms (114.4 and 129.1 ms). The initial 525.9 ms world-entry frame was excluded from the average.

## GRAFIKA 4.7.6 · Smoother rendering

The client groups rendering passes and checks which commands the GPU has completed before reusing graphics memory. In the 4.7.4 benchmark, the CPU waited up to 26 times in a single frame. After the change in 4.7.5, the CPU waited at most once per frame. A follow-up run in 4.7.6 confirmed that result.

### In-game comparison

The test ran on Windows x64 at 3,440 × 1,440 with modern graphics and Direct3D 12. After an eight-second warm-up, the client alternated between uncapped rendering and a 240 FPS target over eight 15-second intervals. The table covers the six complete intervals when the game stayed in the foreground for 90 seconds, with 45 seconds in each mode.

| Mode | Frames | Average FPS | 99th percentile frame time | Longest frame | Longest CPU wait for GPU |
|---|---:|---:|---:|---:|---:|
| Uncapped | 23,600 | 524.4 | 4.13 ms | 12.52 ms | 0.473 ms |
| 240 FPS target | 10,284 | 228.5 | 5.44 ms | 29.37 ms | 0.000 ms |

During those 90 seconds, no CPU wait for the GPU exceeded 16.67 ms. Preparing graphics buffers contributed to the longest frame. The number of visible objects varied between intervals. Normal launches retain the existing FPS settings.

Benchmark mode now reports GPU rendering time, CPU wait time and frame presentation time separately. It also reports the percentage of frames recorded while the game was in the foreground. The [benchmark guide](Client/BUILD-CMAKE.md) explains how to run the optional frame pacing comparison.

<a name="notes-players"></a>

## Changes for players

- **Launching the game.** The Windows launcher locates `Game/x64/TClient.exe` and verifies that the client is 64-bit. Game data and settings stay in `Game`.
- **Graphics options.** Classic rendering remains available. Optional modern effects require Windows x64 and Direct3D 12. World effects leave the login screen, text and game interface untouched.
- **Progression.** New characters start at level 1 with no faction affiliation. The level cap is 140 for players and 20 for companions.
- **Login.** Players who enable two-factor authentication can enter a six-digit code sent by email. Returning to character selection with a valid session no longer requires another code.

<a name="notes-added"></a>

## Added

### Graphics and environment

- Two cascades of dynamic sunlight shadows (CSM) with a smooth transition between near and distant regions. Characters and vegetation cast shadows.
- Contact shadows beneath characters and subtle darkening where surfaces meet (SSAO).
- Lighting calculations in linear color space, bloom, FXAA and tone mapping from high dynamic range to SDR. The display stays in SDR mode.
- Water reflections and refraction based on the visible scene. Reflections fade near the screen edges.
- Wind animation for selected vegetation and its shadows. Outdoor fog varies with distance.

### Quests, world and Czech interface

- Additional maps, objects, game data tables, navigation data, Czech text and dictionaries for further translations.
- Previews of up to nine quest rewards, additional NPC dialogue and regional delivery quests.
- Restored six event missions in Gor, **Trojstranný pakt** (Tripartite Pact), the awakening quest and introductory training. Five more missions have working reconstructions.
- Restored training registration in Gripan and added starting skills based on the available sources.
- Configurable welcome mail for new characters. It is off by default and does not apply retroactively to existing characters.

### Accounts, multiplayer and administration

- Optional email verification at login, with the option to retry the code in the client.
- Persistent storage for account security codes and lockouts after repeated failed attempts. Unlocking applies only to the current session.
- Private room rentals, invitation validation and automatic room release when players leave, the rental expires or the server restarts.
- Custom cloak management, guild cloak registration and medal bundle exchanges.
- Travel between channels handled by the Map server.

<a name="notes-fixed"></a>

## Fixed

### Character, equipment and building rendering

- **Translucent blacksmith shop and missing walls.** Scene objects write depth correctly again. The walls and roof hide the interior, and the renderer restores the previous settings after drawing.
- **Flickering surfaces and shadows.** Adjusted shadow map sampling and how shadows meet surfaces. An in-game check showed no further flicker on a stationary character.
- **Hair, outlines and equipment.** Each model part uses the correct set of skeletal transforms. Rigid equipment inherits the character's lighting. Adjusted highlights make individual triangles less visible.
- **Riding.** The mount renders the rider at the saddle. A separate pass should no longer draw the same character a second time.
- **Wind.** Material selection limits movement to verified vegetation. During a camp check, leaves moved while the walls and fence stayed still.
- **Water and fog.** Reduced banding on distant water, distorted silhouettes near water, dark patches and excessive outlines. Distant ridges and outdoor fog render separately from nearby objects.

### Teleports and movement

- Regular travel no longer replays opening cutscenes. The appropriate scenes still play when leaving the tutorial or completing a valid faction change.
- A rejected faction change no longer affects the next portal. Moving a companion or summoned creature leaves the player's pending cutscene intact.
- The server discards stale fall reports after teleports, channel changes or travel through peaceful areas.
- After a successful hit, movement skills now trigger a return, teleport or forced movement according to the target and map rules.
- Fixed companion travel timers and the destinations of two Gor portals leading to the second guard post and Marka's hideout.

### Quests, crafting and navigation

- Corrected references to NPCs who offer quests and accept turn-ins. The Gor review covered **244 definitions** and corrected **80 markers across 40 quests**.
- Houba once again offers and accepts three missions in Tebekut. Players turn in *Diannina přeměna* (Dianna's Transformation) to Karl.
- Crafting consumes materials from the inventory. Players can obtain quest items independently of a merchant's stock. An unknown quest ID no longer bypasses payment.
- Fixed outdated dialogue options, pop-up handling and checks for NPC map and faction membership.
- Adjusted the placement of selected NPCs and Marka's spawn point. Changes to Moray's combat stats apply to training and leave game-wide damage unchanged.

### Combat, loot and progression

- Corrected checks for learned skills, required equipment, ammunition and active effects. Skill 201 once again checks for the required effect on the target.
- Fixed equipment wear during attacks and defense, as well as communication of life drain and reflected damage results between servers.
- Fixed how players receive credit for damage dealt to monsters and how colors vary by viewer.
- Picking up a single item and choosing **Loot All** now follow the same rules for loot access and party money distribution.
- Corrected experience thresholds at login and reconnection. Experience and soul gauge calculations now handle missing data and numeric overflow.
- Corrected monster levels and HP, shop inventories, faction restrictions on items and starting character profiles using the available evidence.
- The 64-bit client sends the correct number of IDs when purchasing or renewing a guild skill.

### Saving, mail and inventory

- The server records character changes in a persistent SQL queue. Added recovery for character state, quests in progress and occupied territories.
- In-game mail and reward delivery now keep persistent processing records. Repeated requests can detect rewards already issued.
- Prepared a database fix for items that an older server saved outside visible container slots. The fix preserves the items.
- Cloak payments, ownership changes and medal exchanges now run in a single transaction.

<a name="notes-performance"></a>

## Performance and loading

- The client loads terrain collision data in a single file read. The original client made **778,832 reads** in one measured interval. A new index locates cells directly in the loaded data.
- Navigation expands only the selected route. In one area, this avoids creating more than 310,000 individual routes on entry. Threads share prepared data without rebuilding the entire table.
- The reader also supports eight older collision files that lack a region ID in the header.
- Direct3D 12 reuses memory for texture and geometry uploads. The client releases resources from completed transfers sooner and processes only the required area when copying a small terrain patch.
- The client reuses calculations for objects that share the same camera view. It prepares some character panel text and images over several frames.

### GRAFIKA 4.7.3 · Map loading benchmarks

The comparison used versions 4.7.2 and 4.7.3 on the same Windows x64 PC with Direct3D 12 and modern graphics. The player traveled through five portals. Two destinations matched the previous benchmark. Map loading time starts when the client releases the previous area and ends when the destination finishes loading.

| Measurement | 4.7.2 | 4.7.3 |
|---|---:|---:|
| Map load at X 2,851, Z 5,005 | 625 ms | 110, 94 and 93 ms |
| Map load at X 1,541, Z 4,360 | 1,109 and 1,125 ms | 109 ms |
| First interval on entering the world | 961.39 ms | 537.22 ms |
| Longest frame with a terrain rebuild, excluding world entry | 77.27 ms across 44 frames | 23.35 ms across 91 frames |

On a third route, the map loaded in **78 ms**. The first interval after teleporting took 128–266 ms in total, including other client work. Map loading accounts for only part of that interval.

The **original 524 ms stall** occurred in version 4.7.1. It did not recur on returning to the world in the new run. Directly measured terrain work accounted for 3.64 ms of the original frame. The old recording did not time waits for the loading thread separately, so the exact contribution of each cause remains unknown.

- **During the first 115 seconds of recording**, before a concurrent client build started, the game rendered 31,241 frames excluding world entry. It averaged 335.8 FPS, and 99% of frames took at most 6.75 ms.
- **Over the full test**, the game rendered 97,508 in-world frames excluding entry. It averaged 335.3 FPS, and 99% of frames took at most 12.62 ms. A concurrent client build affected part of the test.
- The recording showed no texture upload errors, skipped draws or duplicate draws of the player in the main color pass. The client exited with code 0.
- Support for legacy collision files came after the test. A separate check compared all 145 TMH files and 104 PND files, covering 9,551,984 cells and 4,702,801 routes. The final build passed x64 verification and was deployed locally. The in-game measurements predate this final change.

<a name="notes-removed"></a>

## Removed

- Support for the 32-bit Windows client, Win32 projects and the option to launch the old 32-bit executable through the updated launchers.
- Direct3D 9 rendering, its original shaders, client dependencies on D3D9 and D3DX9, and SDL's attempt to load Direct3D 9 during graphics adapter detection.
- The old `4Story.exe`, an obsolete shortcut and local 32-bit copies of `GdiPlus.dll` and `dbghelp.dll` from the game folder.
- An exception in the legacy character save procedure that granted a private gift based on character name.

<a name="notes-servers"></a>

## Servers, tools and operations

- **Docker.** The local setup includes Login, World, Map, Control and Patch, plus SQL Server and Mailpit for test email. Added reusable TLS certificates, a recovery procedure and deployment documentation.
- **Service management.** The Happy operator console, written in Rust, communicates with Control. Process management supports graceful shutdown, recovery after restart and operator permission checks.
- **Login.** The Map server verifies character ownership. Internal control connections authenticate both endpoints with TLS. Updated the cryptography dependency in the database projects.
- **Networking and database.** The server batches outgoing messages, limits queues for slow connections and uses new login indexes. It loads character appearances in batches. Migrations 023–061 accompany these changes.
- **Builds and diagnostics.** Fixed client builds on localized Windows installations, resource loading and address storage in 64-bit crash dumps. The build checks the target architecture and verifies that the client has no Direct3D 9 dependencies.
- **Client settings.** Updated branding text, local connection settings, renderer selection, and chat and inventory layouts. The changes cover ultrawide displays at 3,440 × 1,440.
- **Data checks.** Added tools for comparing client files, exporting audio, translating text, tracking the sources of restored data and checking differences against the reference client. Added tracking for the imported object package on Windows.
- **Profiling.** Graphics comparison tools record frame times, texture uploads, UI preparation, character rendering and now also time spent waiting for map objects to load.

<a name="notes-limits"></a>

## Known limitations

- Switching windows can still cause brief stalls in version 4.7.6. During the first and last intervals of the two-minute comparison, three waits exceeded 16.67 ms after focus changes. The longest lasted 39.02 ms. Further window switching after the comparison produced one wait of 71.73 ms.
- The 4.7.3 run did not cover riding. Diagnostics also recorded models without a valid animation or skeleton binding. The counter includes environmental objects, so the count alone cannot establish whether a defect was visible on screen.
- Water reflections use what is visible on screen. Only loaded static objects can cast additional shadows from outside the camera view, and only in the near shadow map.
- Some Gor content, including selected missions and Moray's defense, is reconstructed. Full parity with the reference version and all playthroughs after a server restart remain unverified.

<a name="notes-history"></a>

## Change history

| Date | Main changes | Commits |
|---|---|---|
| Oct 25 | Game services, account access, builds, Happy and Docker | `683e693` `b7c7fe4` `615043f` `f2f16c7` `5df304a` `6d4b4ef` `a240057` |
| Oct 28 | Reference data, tools and restored content | `c68249f` `308c693` `2e68277` |
| Oct 28 | Characters, quests, movement, Czech interface and display settings | `61006ef` `84018c5` `070673a` `706a8ad` `19feb56` `e2c69c2` |
| Oct 28 | Game rules, channels, skill 201 and deployment verification | `949d26c` `7ec3c81` `4eb9a14` |
| Nov 2–3 | Saving, mail, Gor, client data and server recovery | `9f57407` `f469317` `2f4783c` `fa7ef82` `5bac62a` |
| Dec 13 | SDL3 and bgfx, graphics versions 4.6 through 4.7.2, x64 migration and teleports | `80e32ed` `4139660` |
| Dec 13 | GRAFIKA 4.7.3, map loading and navigation | `00a7c92` |
| Dec 13 | GRAFIKA 4.7.4 through 4.7.6, GPU synchronization and frame pacing benchmarks | `e60d7de` |
| Dec 13 | GRAFIKA 4.8 through 4.8.2, graphics profiles and interface settings | `1106335` |
| Dec 13 | Czech and English guides, 4.8.2 release notes and community goal | `e319855` `f8e4633` |
| Dec 14 | Windows client cleanup and package verification | `8fa6819` |
| Dec 14 | GRAFIKA 4.9 through 4.12, terrain, water, shadows, SMAA, resolution changes and character lighting | `fc78981` |

Supporting documentation includes the [x64 client audit](Client/X64-AUDIT.md), [graphics benchmark guide](Client/BUILD-CMAKE.md), [Gor quest audit](Gameforge/gor-full-audit.json), [game content restoration status](Gameforge/baseline-readiness.json) and [installation guide](INSTALLATION.en.md).
