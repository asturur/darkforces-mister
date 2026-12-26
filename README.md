# Dark Forces on MiSTer

An experimental ARMv7 port of [The Force Engine](https://github.com/TheForceEngine/TheForceEngine) for the DE10-Nano. The standard build includes Classic Fixed and Classic Float. Both draw on ARM and use Pinedra SDL2 for presentation. Each GPU build also includes one fixed-function OpenGL renderer. The HDMI profile defaults to 800 × 600 and the CRT profile uses 640 × 480. VSync is on by default for gameplay and menus. The standard profiles refresh at 60 Hz. The driver sleeps while waiting for refresh, so there is no second fixed frame cap. To benchmark uncapped rendering, turn off **VSync** under **Graphics**. The choice is saved on normal exit. Turning it off can cause tearing and higher CPU usage.

## Joypad and menus

Press a button first so MiSTer assigns your pad a player number. Button names follow your MiSTer mapping.

| During a mission | Joypad | Keyboard |
| --- | --- | --- |
| Pause | Start | Esc |
| The Force Engine options | Select or R3 | Alt+F1 |
| PDA | L3 | F1 |

**Primary fire** uses R2 (RT) or the left mouse button. **Secondary fire** uses L2 (LT) or the right mouse button. Try the Imperial Repeater (weapon 5) for a three-shot burst. The Bryar pistol and E-11 rifle have no separate alternate shot.

Open **Select → Input → Input Mapping** to see both fire actions at the top. Use **X/Y** to scroll through the rows, or drag the scrollbar with the right stick and R3. Expand **Controller Options** or **Mouse Options** for sensitivity and axis settings. To add the DOS secondary fire key, select the empty third slot beside **Secondary Fire** and press **Z**. To clear a binding, select its slot and repeat the same input.

**Move the right stick to point and press R3 to left-click.** Hold R3 while moving the stick to drag a slider. The pointer starts in the centre of the TFE menu and stays visible when you switch between mouse and stick. This works in the TFE menus, pause screen, agent selection, briefing and PDA. In gameplay the right stick aims and R3 still opens options.

**Start → A** opens Configuration from pause. Use the D-pad or left stick to move, **A** to choose and **B** to go back. In pause and options, **X** moves up and **Y** moves down. In options, **L1** goes to the sidebar and **R1** enters the current settings panel. Choose **Input** for bindings or **Graphics** for the renderer. The first launch adds the new shortcuts only to unassigned buttons.

**Start** skips an intro. On the agent screen, use left/right to switch columns and up/down to select an agent or mission. Press **A** to begin or **X** to create an agent. If the list is empty, **A** also starts creation. Accept the suggested name with **A**, or use left/right to move the cursor, up/down to change characters and **X** to delete. At the briefing, left/right changes difficulty and **A** starts the mission.

In the PDA, **A** cycles pages and **B** closes it. Pan the map with the D-pad or left stick and zoom with **L1/R1**.

## Switching renderers

Press **F10** during gameplay to switch in place. The HUD briefly shows the new renderer and resolution. Alternatively, open **Alt+F1 → Graphics**, select a renderer and return to the mission. The game saves the selection to `settings.ini` on normal exit. The standard package starts in Fixed on a fresh profile. Each GPU package selects its GPU renderer on a fresh profile and respects earlier Fixed or Float selections.

| Renderer | Internal resolution | HDMI fps | CRT profile fps |
| --- | --- | ---: | ---: |
| Classic Fixed | 320 × 200 | 59.2 | 59.7 |
| Classic Float | 640 × 400 | 43.8 | 43.5 |

These are historical six-second samples with vsync enabled on a DE10-Nano, standing at the start of Secret Base with the 1995 CD data. Pinedra's `framepace` tool ran on CPU 1 and counted new frames displayed. Scene complexity matters. Float reached 56.3 fps near the doors in the same corridor on HDMI. Both modes use the same presentation profile. The standard package excludes all GPU world-rendering code.

Float uses Cortex-A9 NEON for groups of four sector vertices. The most common opaque wall and floor loops use 32-bit wrapping texture coordinates and retain 20 fractional bits. Other textures use the engine's original loops. Palette expansion reads four indices at a time. This was faster than the NEON store variant in a board test.

Both profiles passed in-game switching and HUD checks. Tests used SDL framebuffer captures. A virtual MiSTer pad verified button navigation on HDMI. Physical pad directions, analog video output, audio quality and full mission playthroughs remain unverified. The standard software package omits the desktop reticle. Screenshot and GIF recording are unavailable.

## Pinedra 3D

The active GPU port starts with The Force Engine's desktop 3D renderer. Use **Page Up**, **Page Down** and **C** to look up, look down and center the camera with the default bindings. The current player limit is about 45° both ways. F10 cycles **Pinedra 3D → Classic Fixed → Classic Float → Pinedra 3D**. The two Classic renderers retain the original horizon shift. The GPU setting in an existing profile carries over between GPU packages.

| Build | Command | Package under `build/` |
| --- | --- | --- |
| Desktop traversal and fixed-function GL | `TFE_GPU_3D=1 bash port/package-game.sh` | `darkforces-gpu-3d.zip` |
| Original GPU experiment using Float visibility | `TFE_GPU_PROBE=1 bash port/package-game.sh` | `darkforces-gpu-probe.zip` |
| Software rendering | `bash port/package-game.sh` | `darkforces-mister.zip` |

Only one GPU implementation can be linked at a time. Run `TFE_GPU_3D=1 bash port/test-gpu.sh` after packaging to check the engine sources linked into the executable, sprite decoding, archive integrity and exclusion of retail assets and shaders.

### Graphics and HUD controls

In the Pinedra 3D package, open **Select → Graphics** or **Alt+F1 → Graphics**. Use **R1** to focus settings, **X/Y** to move up and down and **A** to open a list and choose a value. The right stick and R3 also work. Choose **HDMI aspect** first, then **Resolution**. Changes take effect without restarting. The HDMI selection is saved on normal exit. CRT stays at 640 × 480 and leaves the saved HDMI mode intact.

| Aspect | Render resolution | HUD scale |
|---|---|---|
| 4:3 | 640 × 480, 720 × 540, 800 × 600 | 1× or 2× |
| 4:3 | 960 × 720 | 1×, 2× or 3× |
| 16:9 | 640 × 360 | 1× |
| 16:9 | 960 × 540 | 1× or 2× |
| 16:9 | 1280 × 720 | 1×, 2× or 3× |

Widescreen expands the horizontal field of view during 3D play. Weapon art stays centered. Native menus, cutscenes and the software renderers use a centered 4:3 canvas. MiSTer controls final display scaling.

With **Pinedra 3D** selected, use **A** to toggle each option on CRT or HDMI. Close the menu with **B** to resume play.

| Graphics option | Default | Effect |
|---|---|---|
| 2x MSAA | On when available | Smooths polygon edges. The driver determines the sample count. |
| Bilinear filtering | Off | Blends neighbouring texture pixels for smoother close-ups. |
| Mipmapping | Off | Uses smaller texture levels in the distance to reduce shimmer. |
| Weapon filtering | Nearest | Choose Bilinear to smooth weapon frames, including their transparent edges. |
| HUD filtering | Nearest | Choose Bilinear to smooth the status panels and their digits. Messages stay sharp. |
| Lasers | Normal | Choose Cool for white cores, coloured halos and tapered tails on red and green blaster bolts. Works with bloom and dynamic lighting on or off. |
| Dynamic lighting | Off | Casts coloured light on opaque walls, floors and ceilings. Shooting out a lamp removes its light, including after loading a save. Works independently of bloom. |
| Sprite & weapon lighting | Off | Nearby lights tint sprites and the weapon. Fullbright colours stay unchanged. |
| Smooth distance lighting | Off | Blends original colormap rows with distance. Works independently of dynamic lighting. |
| Texture-aware lighting | Off | Multiplies coloured light by the original surface texture. Dark materials reflect less light. |
| Dynamic shadows | Off | Walls and door openings clip light on world surfaces and lit sprites and weapons. |

Try mipmapping alone to keep nearby surfaces pixelated. The world bilinear and mipmapping options apply to opaque world surfaces, textured models and the sky. Weapon and HUD filtering are independent and do not use mipmaps. Sprites, cutouts, signs and menus keep their original sampling.

**HUD scale** also appears under **HUD**. In Pinedra 3D, status panels and message glyphs use whole multiples of their original pixels. The default is 2×. The scale is limited to the largest 320 × 200 multiple that fits, up to 3×. A smaller output temporarily caps the selection. The weapon and aiming reticle scale independently.

**Crosshair** starts on with a green sight. Choose one of TFE's 18 patterns and adjust size, colour and opacity. Change **Thickness** from **Normal** to **Thin** for finer strokes. The crosshair size stays independent of HUD scale. The game hides the sight for native menus, the automap and the PDA.

### Lighting cost on MiSTer

The indented options require **Dynamic lighting**. Disabling it preserves the individual selections. Smooth distance lighting also works on its own. All four options default to off.

The estimates use the animated Secret Base projector room at 960 × 720, with 2× MSAA, mipmaps, bloom and uncapped output. Low means under 5% fewer FPS, Med means 5–12% and High means more than 12%. The scene and number of lights matter. In particular, the weapon was outside the light radius and one sprite received light in the timed view.

After optimization, two 1,000-frame samples per setting gave these uncapped rates in the same scene. Dynamic lighting stayed on in both columns. The four switches remain independent. They share polygon clipping, and unchanged light sources reuse their portal traversal and shadow planes. Movement, changes to sector geometry and loading a save refresh the relevant data.

| Renderer | Four options off | Four options on |
|---|---:|---:|
| Before optimization | 74.6 FPS | 63.6 FPS |
| Shared clipping and distance calculations | 76.2 FPS | 66.3 FPS |
| With light and sector caches | 77.6 FPS | 67.7 FPS |

With all four enabled and VSync on, the optimized build repeated 6 of 1,198 HDMI refreshes in 20 seconds. The earlier build repeated 12 of 1,199. Results vary with the scene and system load. The labels below come from the original testing. A shorter sweep of all 16 combinations after optimization gave the same cost categories.

#### Original feature measurements

| Option | Estimated cost | FPS reduction |
|---|---|---:|
| Dynamic lighting alone | Med | 6.3% |
| Sprite & weapon lighting | Low | 1.0% |
| Smooth distance lighting | Med | 5.1% |
| Texture-aware lighting | Med | 5.8% |
| Dynamic shadows | Low | 1.2% |

Dynamic lighting alone measured 80.3 FPS off and 75.2 on in a separate run. For each new option, dynamic lighting stayed on. Every combination available at that stage ran twice in opposite orders after warm-up, counting 120 new world frames per sample. Each option’s estimate compares pooled frame times with the switch off and on across all stages that included it. These percentages do not add directly.

| Options available | Combinations tested | All new options off | All available options on |
|---|---:|---:|---:|
| Sprite & weapon lighting | 2 | 72.6 FPS | 70.9 FPS |
| Plus smooth distance lighting | 4 | 72.6 FPS | 66.7 FPS |
| Plus texture-aware lighting | 8 | 73.4 FPS | 66.3 FPS |
| Plus dynamic shadows | 16 | 70.3 FPS | 61.4 FPS |

**Dynamic lighting** is optional. Pinedra 3D adapts the [21 light profiles from TFE's true colour renderer](https://github.com/TheForceEngine/TheForceEngine/blob/92cbdc3ec6ca75c90fed231c1ed50264b08dcc58/TheForceEngine/Definitions/lights.txt) and adds 19 projectile and explosion profiles. The renderer follows live objects, selects up to 12 lights and checks up to 16 connected sectors per light. It projects the light through open doorways and draws the affected surfaces with additive blending. Texture-aware lighting groups those draws by material. Try switching it on and off in front of the Secret Base hologram.

The fixed-function pass approximates the shader's falloff with a texture atlas. Opaque world surfaces receive light. Sprite and weapon lighting is optional. Masked walls and 3D models do not receive it. Dynamic shadows use the current wall and door geometry to clip the light, including above and below partially open doors. These are hard shadows. Sprites and 3D models do not cast shadows. A complex area may still show light leaks when it exceeds 16 sectors per light or 32 fragments per lit polygon. No extra data files are needed.

**Bloom** starts off. It uses TFE's indexed emissive range (palette entries 1–31), a small depth-tested scene pass, a filtered downsample and an additive blend before the HUD. Intensity sets the added light and spread adjusts the filter radius. The shader-free approximation can miss fine lights and costs extra GPU time. Leave it off for the most consistent 60 Hz output.

The original light tables preserve the glowing colors. Bloom draws each clipped polygon before the main renderer splits it into distance bands, so all light levels share a glow texture. Custom light tables that remap those colors keep the per-band pass. The renderer reuses the filtered glow while geometry, materials, camera, projection, palette, filters and spread match. Moving objects and animated holograms still update the glow.

Room lights change the sector brightness or wall offset. The first use of a texture at a new light level can upload another indexed copy. Subsequent visits reuse it until eviction. At the four-million-texel limit, the cache evicts the least recently used textures first.

### How the 3D path works

The build compiles upstream `RClassic_GPU/rclassicGPU.cpp`, `frustum.cpp`, `sbuffer.cpp` and the traversal portion of `rsectorGPU.cpp`. The desktop camera rotates around both axes. The ARM walks portals, culls and clips segments, selects sprite frames and computes texture coordinates. `port/Gpu3D.cpp` consumes those visible segments and objects directly. It clips polygons against the current portal in world space, builds floor and ceiling triangles, and splits surfaces when their distance lighting changes. OpenGL receives world-space vertices, the view and projection matrices, and indexed batches. Depth testing and alpha testing handle occlusion. The driver performs part of the GL processing on ARM. The FPGA rasterizes textured triangles.

The GPU builds share the NEON overlay clear and scan, indexed texture cache, sprite decoder and HUD and weapon drawing. The renderer reuses polygon scratch space during portal traversal. The driver sampling profiler remains available with `TFE_PINEDRA_PROFILE=ON`. The timing, compiler and memory optimizations apply to both GPU packages.

Holograms use the model’s vertex positions and the first polygon’s palette colour. Each vertex becomes a small camera-facing square with depth testing, portal clipping and full brightness. The squares contribute to bloom when enabled. The rotating green projection at the end of Secret Base is a useful check.

### Messages and screen flashes

The GPU draws HUD messages as transparent glyphs. Classic Float uses the software scaler. Press F10 to see a renderer name and check for a thin line underneath it.

Pickups tint the screen blue, shield hits green and health hits red. The GPU blends one full-screen rectangle over the game and HUD before drawing the TFE interface. A uniform brightness fade uses the same overlay in black. This avoids rebuilding texture palettes as the effect changes strength. The GPU keeps the original effect priority and duration. Rounding can differ slightly from the original 6-bit palette. Software rendering and fades that coincide with flashes still use the palette path.

### Hardware checks and limits

In Secret Base, look at the top and bottom of the doorway, center the view, walk towards the switch and turn right to face the guard. Walls should converge when the camera tilts. The HUD stays fixed. Switch through both software modes with F10 and return to 3D. Talay and Gromas exercise a moving 3DO ship, sprites and the cylindrical sky. Set `PND_STATS=120` to log 120-frame intervals. `GPU world` counts newly drawn game frames. The `Pinedra 3D` diagnostic reports the camera's vertical direction component, visible geometry and GL error status.

With VSync enabled, the launcher keeps the game and Pinedra driver on CPU 0 and the high-priority SDL mixer on CPU 1. Set `PND_DRIVER_CORE` or `PND_AUDIO_CORE` before launch to override the defaults. This separates audio work from frame submission without an extra frame queue or an overclock.

On a DE10-Nano in Secret Base, Pinedra's `framepace` counted 16 repeated refreshes out of 479 on CRT before the scheduling change. With the new placement and 48 kHz audio, it counted 1,079 new frames in 1,079 CRT refreshes while stationary and 1,798 in 1,798 HDMI refreshes during a 30-second test that included walking and turning. These samples cover the opening area only.

At 960 × 720 with VSync off, 2× MSAA, mipmapping and bloom enabled (strength 0.77, spread 0.17), a DE10-Nano produced these short Secret Base measurements. Rates count new world frames. The walk uses the keyboard sequence described below. Movement timing varies a little between runs.

| Scene | Frames per run | Before bloom changes | With bloom changes |
|---|---:|---:|---:|
| At spawn | 480 | 75.3 fps | 91.1 fps |
| Walk and turn | 360 | 86.1 fps | 94.5 fps |
| Rotating hologram and pulsing lights | 1,320 | 72.0 fps | 74.9 fps |

An earlier uncapped build produced the following fresh world frames per second on a DE10-Nano in Secret Base. The samples use complete 120-frame intervals from the seven seconds before movement and from the walk and turn described below. HDMI used 720 stationary frames and CRT used 840. Each movement sample contained 480 frames. Display refresh was left at the standard profile settings. These are short rendering benchmarks. They do not measure unique frames shown on the monitor.

| Pinedra 3D | Stationary | Walk and turn |
| --- | ---: | ---: |
| HDMI, 800 × 600 | 132.4 fps | 131.4 fps |
| CRT profile, 640 × 480 | 132.2 fps | 132.6 fps |

This is an experimental translation of shader effects. The sky uses the first visible sky texture for a camera-centered cylinder. Animated or unusual sector combinations, overlapping portals, transparent signs and masked walls need further testing. Models use per-face palette lighting. Smooth vertex lighting, true-color effects and the desktop post-processing stack are absent. The map and text still use the indexed CPU overlay, where index zero is transparent. Use F10 to compare a difficult scene with Classic Float.

## Archived GPU experiment using Float visibility

Build with `TFE_GPU_PROBE=1 bash port/package-game.sh` for `build/darkforces-gpu-probe.zip`. F10 cycles **Pinedra GPU → Classic Fixed → Classic Float → Pinedra GPU**. The GPU selection is stored as `classicFloat=true` and `pinedraGpu=true`. The standard executable reads this combination as Float. Both packages use the same SD layout. Keep the game data and user files when switching builds.

The [Pinedra Hexen port](https://github.com/pinedra-collection/collection/tree/46bf2cae8c3b75a5747e447e9da3861159bba899/ports/hexen) uses dsda-doom's fixed-function GL renderer. It [prepares geometry at level load](https://github.com/kraflab/dsda-doom/blob/v0.25.6/prboom2/src/gl_preprocess.c#L1025-L1066), uses a BSP tree for visibility and [groups opaque surfaces by texture](https://github.com/kraflab/dsda-doom/blob/v0.25.6/prboom2/src/gl_main.c#L2965-L3100). The Force Engine's desktop renderer relies on shaders. The Pinedra prototype uses fixed-function GL and keeps Dark Forces' portal traversal.

The [Pinedra Quake II port](https://github.com/pinedra-collection/collection/tree/8e709efec6368f39da99b58def14c4d0dc55295b/ports/quake2) uses Yamagi's GL1 renderer. Its [batching code](https://github.com/yquake2/yquake2/blob/6b011734793e8e887cdea1afe2d2032a335fb20b/src/client/refresh/gl1/gl1_buffer.c#L281-L391) and [model drawing](https://github.com/yquake2/yquake2/blob/6b011734793e8e887cdea1afe2d2032a335fb20b/src/client/refresh/gl1/gl1_mesh.c#L146-L222) informed this implementation. Each quad uses four vertices and six 16-bit indices. Convex model faces use triangle fans converted to indexed triangles. Batches split before an index can overflow.

Classic Float clips the visible sectors and computes lighting on the ARM. The prototype projects opaque wall sections, floors and ceilings directly from those boundaries, splitting them at portal edges and changes in light level. The GPU draws perspective-correct textured triangles grouped by texture and light table. The depth buffer stores submission order to preserve overlaps when grouping draws. It does not represent distance from the camera.

The wall and sector fast paths accept power-of-two textures up to 1024 × 1024. Masked walls, wall signs and their supporting walls use clipped columns. Both Pinedra and the desktop GPU texture packer call the same indexed WAX/FME helper extracted from `TFE_RenderShared/texturePacker.cpp`. Pinedra decodes a sprite on a texture cache miss and pads it to a power of two. Light level and source cell identify the texture within the current palette. The GPU draws the visible parts as textured rectangles with an alpha test. Float still provides object sorting, portal clipping, depth checks and targeting information. The build omits the desktop atlas, shaders and shader buffers.

The sky follows Float's panorama table. The GPU draws flat, shaded and textured 3DO faces. For partial occlusion and changing light levels, Float computes clipped columns or rows and GL draws the strips. Weapons and the gas mask use cached, transparent quads. The ARM composes the two status panels at their original size, and GL scales them. The driver accepts eight-bit texture indices and a 256-entry palette per material. A palette change updates the table without decoding the sprite again. The SDK still expands indices on the ARM.

The remaining CPU layer handles text messages, the automap, menu graphics and unsupported surfaces. NEON clears the layer and checks for empty frames to skip unnecessary copies and uploads. Floor and ceiling rendering reuses scratch buffers across sectors. If the driver lacks the palette extension the game falls back to Classic Float.

This is a performance experiment. It treats palette entry zero as transparent in the overlay. Black details, layer ordering, menu snapshots and palette effects can differ. The texture cache assumes immutable world textures within a level. The HUD buffers are checked for changes. The prototype keeps Float's 640 × 400 visibility grid and rasterizes at the output resolution. Texture samples can differ from Float's nearest-neighbor enlargement. Use F10 to return to Fixed if a scene renders incorrectly.

### Earlier measurements with Float visibility

Tests used a DE10-Nano with SDK 0.5.81 at 125 MHz and the 1995 CD files. Launch Secret Base with `-c0 -lsecbase -skip_load_delay`. The walk test holds W for 2.25 seconds, turns right for 0.61 seconds and holds W for another 0.8 seconds. The route and timing vary slightly across runs.

The uncapped build waits for the next eligible Jedi tick before polling input when a frame finishes early. This avoids submitting a duplicate frame and keeps the original 145 Hz game clock. Set `PND_STATS=120` to log elapsed time per 120 fresh world draws. Divide 120,000 by the logged milliseconds to get render fps.

| Uncapped GPU profile | Spawn (720 world frames) | Walk and turn (480 world frames) |
| --- | ---: | ---: |
| HDMI | 121.7 fps | 101.8 fps |
| CRT | 119.9 fps | 103.3 fps |

These are averages of complete 120-frame intervals within the stationary and movement windows on the installed build. Both runs dipped to about 94 fps in the corridor. A separate HDMI test averaged 96 fps during movement. The game can exceed 100 fps here, but it does not sustain that rate everywhere.

The following historical measurements count new frames displayed with vsync enabled. Pinedra's `framepace` tool ran on CPU 1 for six seconds per sample. These values measure display output and cannot be compared directly with render fps.

| Build and profile | Stationary at spawn | Walk and turn |
| --- | ---: | ---: |
| Previous GPU with software HUD, HDMI | 55.0 fps | 49.8 fps |
| Previous GPU with software HUD, CRT | 56.7 fps | 49.7 fps |
| Fixed-function GPU, HDMI | 56.8 fps | 52.0 fps |
| Fixed-function GPU, CRT | 56.7 fps | 51.7 fps |

At spawn the renderer handled 57 wall sections, 23 fallback columns including signs, 94 floor or ceiling submissions and three screen quads. This used 495 quads in 34 batches. Turning towards the guard exercises WAX sprites and weapon movement. Talay exercises a moving 3DO ship and portal clipping. Gromas exercises the sky and multiple sprites. These are short hardware tests. Moving doors, more complex overlapping objects, palette effects and extended play still need testing.

### Testing the experimental package

Run `bash port/test-gpu.sh` after packaging with `TFE_GPU_PROBE=1`. This requires a host C++14 compiler. It verifies compressed and raw sprite packing, row stride, the packaged executable and exclusion of retail files and the desktop renderer. On hardware, walk towards the door in Secret Base, turn right and approach the guard. Check the guard against the lit panels, the sign by the door, weapon animation and the HUD. Use F10 twice to compare the same view in Float. The log reports visible sprites, texture uploads and GL errors every 120 frames.

## Audio

The Pinedra builds retain all 36 OPL3 operators. The synth caches waveform and envelope tables, updates pitch when registers or vibrato change, and mixes both stereo channels in one pass. The stereo path keeps the original integer interpolation.

Pinedra's MrAudio device takes 48 kHz stereo on both CRT and HDMI. Music and video audio target that rate directly. The iMUSE effects mixer still advances at 11,025 Hz. Its point and linear filters carry the fractional sample position across 512-frame output periods. SDL converts the final float samples to 16-bit integers without resampling the whole mix.

At the original 44.1 kHz, replaying 17 seconds of Secret Base register writes on a DE10-Nano took 9.23 seconds of CPU user time before the change and 5.79 seconds afterward. All 749,700 stereo frames matched byte for byte. This measures the synth alone. Run `bash port/test-opl3.sh` with a host C compiler to compare the optimized and scalar paths at 44.1 and 48 kHz using synthetic instruments and check stereo effect timing, filtering and silence at 48 kHz. No game files are required.

## Build

Use Bash, Git, curl, CMake 3.22+, Ninja, shasum, tar, zip and Zig 0.16.0.

```sh
git clone https://github.com/asturur/darkforces-mister.git
cd darkforces-mister
bash scripts/setup.sh
python3 -m pip install --no-deps --only-binary=:all: --target .tools ziglang==0.16.0
TFE_GPU_3D=1 bash port/package-game.sh
TFE_GPU_3D=1 bash port/test-gpu.sh
```

If Zig is installed elsewhere, export ZIG with the absolute path to the executable and skip the pip step. The output is `build/darkforces-gpu-3d.zip`. For the software renderer tests, run `bash port/package-game.sh` and `bash port/test-game.sh` with unzip and Docker with ARMv7 emulation.

Setup clones the [public Pinedra branch of The Force Engine](https://github.com/asturur/TheForceEngine/tree/pinedra-mister), checks out the commit pinned in `scripts/versions.sh` and verifies the Pinedra SDK 0.5.81 archive. No GitHub login is needed. The standalone build uses this repository's `port/` folder. Collection builds the platform sources in the engine fork directly.

For development use `TFE_GPU_3D=1 bash port/build-game.sh`. Keep engine changes on `pinedra-mister` and reserve `master` for upstream updates. After an engine change, update `TFE_PORT_REV` and run `bash scripts/export-tfe.sh` to refresh the reviewable diff against `TFE_REV`. Packaging checks the engine source against that diff.

## Testing with your game files

Place the four GOB files and the LFD directory under `game-data/` or set `DF_DATA_DIR` to their parent directory. Run `bash port/test-mission.sh` after packaging. The test mounts the data read-only in a network-disabled ARMv7 container, launches SECBASE directly, checks the HUD and forward movement in Fixed, switches to Float with F10, repeats the checks and switches back to Fixed. A separate SDL test helper captures frames and sends input. The helper and retail files stay out of the ZIP. Logs and captures go to the printed directory under `build/`.

The tested CD contains 58 item records in SECBASE.INF despite declaring 60. SECBASE.LEV also references two absent textures, ZWIMP10L.BM and ZWIMP11.BM. The engine reports these warnings and uses its default texture. The same warnings occurred before the renderer changes.

## Development install

1. Extract the ZIP at the root of the MiSTer SD card.
2. Copy your original DOS Dark Forces installation into `/media/fat/darkforces/game-data/`. Put DARK.GOB, SOUNDS.GOB, SPRITES.GOB, TEXTURES.GOB and the LFD directory directly inside it. The game files stay local.
3. With Pinedra Collection installed and its launcher running, select **Pinedra Collection → Dark Forces CRT** or **Pinedra Collection → Dark Forces HDMI**. The shortcuts load the shared Collection core. Its launcher reads `pinedra/cores.d/darkforces.txt` and starts the corresponding game script. The port adds no boot hook. If only the core starts, check `/tmp/pinedrad.log` and `/tmp/pinedra_launch.log`.

For standalone use or custom arguments, run `/media/fat/darkforces/start-game.sh hdmi` or `/media/fat/darkforces/start-game.sh crt`. These commands load the bundled SDK core through private shortcuts in `darkforces/core/` and start the ARM program directly. This path works without Pinedra Collection.

User settings, saves and the engine log go under `/media/fat/darkforces/user/`. The CRT profile uses a 480-line framebuffer. Configure analog output separately in the Pinedra core OSD.

For a first playthrough, press Esc to skip the intro, press N to create an agent, type a name and press Enter. Press Enter to select Secret Base and again to accept the briefing. Use W to walk forward. For a quick rendering test, append `-c0 -lsecbase -skip_load_delay` to the launch command. Direct loading skips agent setup and can start with different equipment.

## Credits

The Force Engine and this port use [GPLv2](LICENSE). The launcher follows the [MDK MiSTer project](https://github.com/asturur/mdk-mister). The [Pinedra SDK](https://pinedra.ai/specifications/) supplies the core and runtime under their respective licenses. The SDL2 renderer backend in `port/imgui/` is from Dear ImGui v1.91.0, with its MIT license included. Dark Forces and its assets belong to their respective rights holders.
