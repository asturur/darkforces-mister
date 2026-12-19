# Dark Forces on MiSTer

An experimental ARMv7 port of [The Force Engine](https://github.com/TheForceEngine/TheForceEngine) for the DE10-Nano. The classic renderer draws at 320 × 200 on ARM. The display backend expands the palette and asks Pinedra SDL2 to scale the picture to 4:3 and draw the ImGui interface. The HDMI profile uses 800 × 600 and the CRT profile uses 640 × 480. The 60 fps cap is a target.

## Status

The ARM executable boots the frontend and shuts down under ARMv7 emulation with dummy SDL video and audio. The tests also check the classic framebuffer, including palette-only changes. Actual gameplay, controllers, audio quality, FPGA performance and analog output still need board testing. The desktop GPU renderer, shader effects, reticle, screenshot and GIF capture are unavailable. Use a keyboard and mouse for initial testing.

## Build

Use Bash, Git, authenticated GitHub CLI, CMake 3.22+, Ninja, shasum, tar, zip and Zig 0.16.0. From this port's root directory run

```sh
bash scripts/setup.sh
python3 -m pip install --no-deps --only-binary=:all: --target .tools ziglang==0.16.0
bash port/package-game.sh
bash port/test-game.sh
```

If Zig is installed elsewhere, export ZIG with the absolute path to the executable and skip the pip step. Tests need unzip and Docker with ARMv7 emulation. The output is `build/darkforces-mister.zip`.

Setup checks out the [tagged source](https://github.com/asturur/TheForceEngine/tree/darkforces-mister-base-de950626) in `TheForceEngine/`, applies `patches/theforceengine.patch` and verifies the Pinedra SDK 0.5.81 archive. The engine checkout is separate from the port repository. Build with `bash port/build-game.sh` while iterating. After intentional changes inside the checkout, run `bash scripts/export-tfe.sh` and review the patch. Packaging checks that the engine matches the pinned source plus patch.

## Development install

1. Extract the ZIP at the root of the MiSTer SD card.
2. Copy your original DOS Dark Forces installation into `/media/fat/darkforces/game-data/`. Put DARK.GOB, SOUNDS.GOB, SPRITES.GOB, TEXTURES.GOB and the LFD directory directly inside it. The game files stay local.
3. Run `/media/fat/darkforces/start-game.sh hdmi` or `/media/fat/darkforces/start-game.sh crt`. Each command loads the matching MGL when necessary and starts the ARM program. Selecting an MGL alone loads only the FPGA core. No boot hook or watcher is installed.

User settings, saves and the engine log go under `/media/fat/darkforces/user/`. The CRT profile uses a 480-line framebuffer. Configure analog output separately in the Pinedra core OSD.

## Credits

The Force Engine and this port use [GPLv2](LICENSE). The launcher follows the [MDK MiSTer project](https://github.com/asturur/mdk-mister). The [Pinedra SDK](https://pinedra.ai/specifications/) supplies the core and runtime under their respective licenses. The SDL2 renderer backend in `port/imgui/` is from Dear ImGui v1.91.0, with its MIT license included. Dark Forces and its assets belong to their respective rights holders.
