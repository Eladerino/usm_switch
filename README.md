# Ultimate Spider-Man (Nintendo Switch Native Port)

A native Nintendo Switch port of **Ultimate Spider-Man (PC, 2005)**, built by statically recompiling the original PC binary (`USM.exe`) directly into optimized C code (translating every x86 instruction to portable, equivalent C, similar to N64Recomp and XenonRecomp), coupled with custom Direct3D 9, DirectInput, DirectSound, and Win32 runtime emulation layers targeting modern OpenGL / EGL and Nintendo Horizon OS (`libnx`).

> [!NOTE]
> **AI-Assisted Port**: This Nintendo Switch port, including its memory virtualization architecture, OpenGL 4.3 core translation pipeline, crash diagnostics, native Joy-Con input subsystem, and SwitchWaker-inspired overlay menu, was developed with the assistance of **Google DeepMind's Antigravity AI agent**.

---

## Performance & Resolution Profiles

- **720p Handheld (1280x720)**: Runs at a solid, locked **30 FPS** at stock Nintendo Switch clocks (1020 MHz CPU / 307 MHz GPU). Delivers crisp 1:1 native pixel mapping on the Switch internal display with zero blurry scaling.
- **1080p Docked / Enhanced (1920x1080)**: Native full HD 1080p rendering. **Needs overclocking** (e.g., Boost/High CPU clock and High GPU profile via the in-game overlay menu) to achieve a stable **30 FPS**.
- **Changing Resolutions**: To change internal rendering resolution:
  1. Open the in-game overlay menu by pressing **Minus (`-`)**.
  2. In the **Graphics** tab, select your preferred resolution (720p Native, 1080p Docked, 544p, or 480p).
  3. Navigate to the **System** tab and select **Save settings to SD** (`[ Press A to Save ]`).
  4. **Restart the game** for the new resolution to take effect.
- **Frame Generation (Experimental 40 FPS Boost)**: An experimental frame generation mode that synthesizes 10 intermediate frames per second (1 generated frame every 3 real frames) to boost presentation from 30 FPS to 40 FPS.
  > [!WARNING]
  > Frame generation is strictly experimental and does not work smoothly just yet. For the best and smoothest gameplay experience, leave Frame Generation **Off** and play at native 30 FPS.

Note: choosing the 40 FPS frame-rate cap also enables Frame Generation, the game runs 30 real frames per second and presents 40 by blending every 3rd frame with the previous one. There is no 40-real-frames mode on this hardware. The blended frames can ghost slightly on fast motion.

---

## Features

- **Native Horizon OS Execution**: Runs as a standard Homebrew NRO application (`usm_switch.nro`) directly on Nintendo Switch hardware.
- **High-Definition Rendering (720p / 1080p)**: Native 1280x720 internal rendering for crisp handheld play, with optional 1920x1080 mode for docked play.
- **Framerate Targets & Overclocking Profiles**: Configurable frame rate caps (20 / 30 / 40 FPS) with integrated official Nintendo GPU performance profiles (Stock 307 MHz / Boost 384 MHz / High 460 MHz) and CPU clocks (Stock 1020 MHz / Boost 1224 MHz / High 1581 MHz / Max 1785 MHz via `clkrst`), automatically restored to stock on exit.
- **SwitchWaker In-Game Overlay Menu**: Accessible at any moment during gameplay by pressing **Minus (`-`)**. Grouped tabs in the game's comic palette (maroon banners, yellow titles, orange values), with real Switch button icons in the Controller Map:
  - **Graphics**: Resolution Mode (720p Crisp / 1080p Docked / 544p / 480p), Anti-Aliasing (FXAA), Sharpening, View Distance, and Menu look: Classic, or Comic, which inks the overlay like a comic panel: slanted tabs, yellow caption boxes, a NOW card with the four settings that cost frame rate, a speech-bubble help line and a spider web behind the list (changes at once, saved as `menu_look`).
  - **Controls**: Camera Stick Sensitivity, Swap A/B buttons, plus a complete controller button mapping table (Swap-aware; camera invert lives in the game's own Options menu).
  - **Performance**: Frame rate cap (20 / 30 / 40 FPS), Frame Generation toggle (Experimental), VSync, On-Screen FPS Counter, GPU Performance Profile, CPU Overclock, Traffic & Pedestrian Density.
  - **QoL**: Skip intro movies and Fast map pause are shown as not on Switch yet (they had no effect, so they are hidden until they work).
  - **System**: Save settings to SD, Reset all settings (deletes `settings.ini`, `registry.txt` and `resolution.txt`), Quit Game, plus a read-only Session section showing the build commit, selected clocks, and settings file.
  - **Debug**: Session logging (`log.txt`), Test prompts (shows the button prompts with real icons), live FPS / frame-time rows.
  The overlay also shows the build commit on the System tab, applies GPU/CPU clock changes when you release the button (not on every step), and requires Confirm twice within 2 seconds for Quit and Reset.
- **Native Joy-Con & Pro Controller Mapping**: Native Switch button layout with dedicated buttons for Jump, Web Zip, Web Swing, Attacks, Pause, and Map on Left Stick Click.
- **Clean In-Game Exit**: Selecting "Quit" from the in-game main menu cleanly restores hardware clocks and exits the application back to Horizon OS / Home menu without freezing.
- **Full Video & Audio**: Integrated Bink video cutscenes (via FFmpeg) and full 3D positional DirectSound streaming.

---

## Requirements

### To Play on Nintendo Switch:
1. A Nintendo Switch console running Atmosphere custom firmware with Homebrew Launcher access (or HOME-menu forwarder).
2. Your legally owned PC install files of *Ultimate Spider-Man (2005)*:
   - `USM.exe` (SHA-256: `5d554ef69e8066eed9e327a4fe331992124aee6de16af54bd7ac5c5dcb0488b8`).
   - The entire `Data/` folder (including `Data/movies`, `Data/Sound`, and `Data/packs`).

### To Build the Port from Source:
- Linux or Windows Subsystem for Linux (WSL2, Ubuntu recommended).
- **Docker** (recommended — automatically pulls the official `devkitpro/devkita64` toolchain) OR a local installation of **DevkitPro** (`devkitA64`).
- **Python 3** with `capstone`:
  ```bash
  pip install capstone
  ```
- `cmake`, `ninja`, and `git`.
- **switch-glad** (`sudo dkp-pacman -S switch-glad`): the port links against glad for its OpenGL loader; without it the build fails on a missing `glad/glad.h`. If you install glad into a local prefix instead of the standard portlibs location, pass its include/lib paths to CMake (e.g. `-DCMAKE_C_FLAGS="-I<glad-prefix>/include"` and add `<glad-prefix>/lib` to `CMAKE_EXE_LINKER_FLAGS`).
- **Linker specs (TEXTREL)**: the link uses a generated specs file (`switch/usm_switch.specs.in` → `usm_switch.specs`) that routes libstdc++/newlib `.rodata` into `.data.rel.ro`. Do not add `-z,notext` to the link, it reintroduces the `2168-0002` startup crash (text relocations into read-only `.rodata`) that this setup eliminates. Verify with `readelf`: the NRO must show no `DT_TEXTREL`.

---

## Step-by-Step Porting & Build Guide

Follow these exact steps to compile your own working Nintendo Switch NRO from scratch:

### Step 1: Clone the Repository
```bash
git clone https://github.com/the-deshpande/usm_switch.git
cd usm_switch
```

### Step 2: Static Recompilation of `USM.exe`
Place your legally obtained PC `USM.exe` into the repository root:
```bash
# 1. Verify the SHA-256 hash of your executable
sha256sum USM.exe
# Expected output: 5d554ef69e8066eed9e327a4fe331992124aee6de16af54bd7ac5c5dcb0488b8

# 2. Run the static recompiler to translate x86 instructions to C:
python3 tools/recomp/recomp.py USM.exe data/cfg.txt src/recomp/gen/
```
*Note: This process analyzes the control flow graph and generates ~230 MB of translated C files in `src/recomp/gen/`.*

### Step 3: Compile the Nintendo Switch NRO
Run the automated build script. If Docker is installed, it will automatically pull and run inside the official `devkitpro/devkita64` container:
```bash
chmod +x build_switch.sh
./build_switch.sh
```

If building on a machine with a local devkitPro installation, ensure `$DEVKITPRO` and `$DEVKITA64` are exported in your environment:
```bash
export DEVKITPRO=/opt/devkitpro
export DEVKITA64=/opt/devkitpro/devkitA64
export PATH=$DEVKITA64/bin:$DEVKITPRO/tools/bin:$PATH

cmake -S switch -B build-switch -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=/opt/devkitpro/cmake/Switch.cmake \
  -DCMAKE_BUILD_TYPE=Release
ninja -C build-switch -j$(nproc)
```

Upon a successful build, the following executables are generated in `build-switch/`:
- `build-switch/usm_switch.nro` — Homebrew NRO application.
- `build-switch/main` — Native NSO executable binary for NSP packaging.

---

### Step 4: Build the Standalone NSP (Optional, Recommended)

You can package the compiled binary and your game assets into a **self-contained Standalone NSP** that installs directly to the Switch HOME Menu (just like a standard retail Switch game, eliminating the need to keep files in `sdmc:/switch/usm/`).

#### Prerequisites for NSP packaging:
1. **`hacbrewpack`**: Download `hacbrewpack` (or place `hacbrewpack.exe` in your `PATH` or `tools/`).
2. **`prod.keys`**: Your dumped Nintendo Switch keys file (from Lockpick_RCM).
3. **PC Game Files**: Your PC install folder containing `Data/` and `USM.exe`.

#### Run the NSP Builder:
```bash
python3 scripts/build_nsp.py \
  --game-dir "/path/to/Ultimate Spider-Man" \
  --keys "/path/to/prod.keys"
```
*(On Windows PowerShell)*:
```powershell
python scripts\build_nsp.py --game-dir "D:\ROMS\Ultimate-Spider-Man_Win_EN_Full-Rip\usm" --keys "D:\ROMS\prod.keys"
```

The script automatically stages the ExeFS (`main`, custom NPDM with 39-bit memory space and full RAM pool), Control romfs (title icon, NACP metadata, 64 MB save allocation), and RomFS (case-insensitively resolved game data), producing the finalized NSP inside `dist/`:
```
dist/Ultimate Spider-Man [01c483a5b2b53000][v0].nsp
```

---

## Installation & Playing

You can install and run the port in either of two ways:

### Method A: Standalone NSP (Recommended)
1. Transfer `Ultimate Spider-Man [01c483a5b2b53000][v0].nsp` to your Switch using **DBI** (via MTP Responder / Title install), **Tinfoil**, or **Goldleaf**.
2. Launch **Ultimate Spider-Man** directly from the **Nintendo Switch HOME Menu**.
3. **Features of Standalone NSP**:
   - **Zero SD Clutter**: All assets and executables live inside the game's internal RomFS package; no files are needed in `sdmc:/switch/usm/`.
   - **Native Save Partition**: Game saves and settings are stored directly in your Switch user account partition (`save:/`), supporting standard Atmosphere and DBI save management and backups.
   - **Full Memory Allocation**: Automatically granted full retail application RAM (~3.1 GB DRAM) and native OS priority.

---

### Method B: Homebrew NRO
1. Copy `usm_switch.nro` to your Nintendo Switch SD card:
   - Location: `sdmc:/switch/usm/usm_switch.nro`
2. Copy `USM.exe` and the `Data/` folder from your PC installation into `sdmc:/switch/usm/`:
   ```
   sdmc:/
   └── switch/
       └── usm/
           ├── usm_switch.nro
           ├── USM.exe
           ├── settings.ini         (optional, auto-generated on first save)
           ├── resolution.txt       (optional, defaults to 1280x720)
           └── Data/
               ├── movies/
               │   └── pc/          (*.dat Bink video cutscenes)
               ├── Sound/           (*.pck audio archives)
               ├── packs/           (*.pkg asset packs)
               └── usm_lte.usm      (English text dictionary)
   ```
3. Launch `usm_switch` from the Homebrew Launcher.
   > [!IMPORTANT]
   > For the best performance and stability when running the NRO, launch via **title-override mode** (hold `R` while launching any installed Switch game from the HOME menu) so that the Homebrew Launcher grants full RAM access.

## Controls

The port uses the native Switch button layout. Tutorial prompts and the in-game Controls table show Switch buttons (B/A/Y/X/L/R icons, Plus and stick clicks as words); the overlay's Controller Map follows the Swap A/B setting for Jump and Wall Crawl.

| Switch Button | In-Game Action |
|---|---|
| **B** (or **A** if swapped) | **Jump** / Release Web Swing / Confirm |
| **A** (or **B** if swapped) | **Wall Crawl** / Web Action / Sprint / Cancel |
| **Y** | **Punch** / Light Combo Attack |
| **X** | **Kick** / Heavy Combo Attack |
| **L / ZL** | **Web Zip** |
| **R / ZR** | **Web Swing** / Shoot Web |
| **Left Stick** | Move Spider-Man / Navigate Menus |
| **Right Stick** | Rotate Camera |
| **Left Stick Click (LS)** | **Open City Map** |
| **Right Stick Click (RS)** | **Center Camera Behind Player** |
| **Plus (`+`)** | **Pause Game** / In-game Menu |
| **Minus (`-`)** | **This overlay menu** (Settings & Performance) |

---

## Technical Details

- **Direct3D 9 to OpenGL 4.3 Core**: D3D9 state, shaders, textures, and vertex/index buffers are translated on the fly to modern OpenGL 4.3 Core via EGL and libnx.
- **Memory Virtualization**: 32-bit x86 pointer operations are mapped into Horizon OS 64-bit virtual memory space using native `svcQueryMemory` memory boundary checks.
- **Hardware Clocks & Performance Profiles**: Uses official Horizon OS `apm` (`apmSetPerformanceConfiguration`) and `clkrst` (`clkrstSetClockRate`) APIs to adjust handheld CPU/GPU frequencies safely.

---

## Credits & Acknowledgments

- **usm_vita**: Heartfelt thanks and credit to the **usm_vita** project and its authors. Without their groundbreaking work on the x86-to-C static recompilation pipeline, control-flow graph analysis, D3D-to-GL translation research, and Win32/DirectX runtime shims, this Nintendo Switch port would not have even started off the ground.
- **SwitchWaker**: Sincere gratitude to the **SwitchWaker** (*The Legend of Zelda: The Wind Waker* Switch decompilation) project and team. Their in-game overlay architecture, options menu design, clkrst / apm hardware clock tuning implementations, and performance profiling methodology directly inspired and formed the foundation for this port's in-game overlay and hardware controls.
- **Treyarch, Activision & Marvel** for *Ultimate Spider-Man* (2005).
- **Rinnegatamante** for vitaGL and initial recompilation research.
- **Kenney**: Switch button icons in tutorial prompts use Kenney's Input Prompts 1.5A (CC0, kenney.nl), vendored with its licence in `tools/button-art/`.
- **Google DeepMind Antigravity AI**: Developed and engineered the Nintendo Switch port, including crash diagnostics, OpenGL shader pipeline, Horizon memory virtualization, input mapping, and SwitchWaker-inspired UI and overclocking implementations.
