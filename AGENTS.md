# AGENTS.md

LEET-Modular: open-source Eurorack module. Hardware is built and immutable — this
is a hardware project where the only code an agent edits lives under `firmware/`
(see below). Working base is **`main`** (the `rework`/`modules` branches have
been merged into it).

The target is a **Sipeed Longan Nano (GD32VF103)** board: 2 CV in, 2 CV out,
3 potentiometers, 1 rotary encoder, 1 240×240 ST7789 TFT. Build/flash with
PlatformIO.

## Layout
- `firmware/` — the code. Three **separate** PlatformIO projects (see below).
- `firmware/tools/` — Python generators (frequency LUT / menu / images) **and**
  the bench-measurement tools (`usbaudio_test.py`, `usbaudio_loopback.py`,
  `capture_noise.py` — run with the `firmware/tools/.venv-audio` venv; their
  captures land in `firmware/tools/reports/`, gitignored).
- `hardware/pcb/`, `hardware/3Dpcb/` — KiCad/gerber/3D design files. **Do not
  modify** — hardware is already built.
- `accessories/`, `power/` — build support docs only.
- `documentation/` — per-module docs (`README.md`, `modules/vca.md`, ...).
  `documentation/user/` holds the user-guide generator (`make_user_guide.py`,
  renders the faceplate STL + builds FR/EN PDFs). Python venv lives in
  `documentation/user/.venv` (gitignored); regenerate the PDFs after any
  faceplate or module change, not by hand.

## The three firmware projects (they are NOT one workspace)
- `firmware/generic` — the live synthesizer firmware (VCO/VCF/VCA/LFO/Env/Delay/
  Noise + calibration + TFT menu). C++. This is the actively developed one and
  the default working target.
- `firmware/usbaudio` — a **test/diagnostic** firmware (USB CDC, versioned
  UA.x.y.z, commands `ID/G/V/S/D/P/R/W/B`) used by the `firmware/tools`
  measurement scripts to test the I/O path and write the per-card compensation
  flash page (0x0801F800). Not a product firmware.
- `firmware/midi2cv` — a separate USB-C MIDI→CV firmware (C, derived from
  nano_midi). Not integrated with generic. Leave it alone unless the task is
  about MIDI.

Each has its own `platformio.ini` and `src/`. You must `cd` into the one you are
working on before running any `pio` command.

## Build
Target MCU is GD32VF103 (Sipeed Longan Nano) via the `gd32v` PlatformIO platform.
Single env: `sipeed-longan-nano`.

- Build: `pio run`   (or `pio run -e sipeed-longan-nano`)
- Flash: `pio run -t upload`   (protocol = DFU)

There is **no** test, lint, typecheck, CI, or codegen-orchestration infrastructure.
It is bare embedded C++/C. "Verification" = a clean `pio run` build, not a test run.

### Required pre-build setup (verified on this machine)
1. `pio` is not on PATH — use `~/.platformio/penv/bin/pio` (or export that dir).
2. `platformio.ini` references the SDK, toolchain, OpenOCD and flasher as **local**
   packages (`@ file://packages/...`), but those dirs are gitignored/empty in a
   fresh clone. On this machine they exist in `~/.platformio/packages/` — symlink
   each into `firmware/generic/packages/` (already done). Otherwise download from
   the SourceForge link in `packages/README.md`.
3. `firmware/generic/src/gd32vf103_libopt.h` (standard GigaDevice template) is
   committed in `src/`, and `platformio.ini` carries
   `build_flags = -I${platformio.src_dir}` so the SDK's own sources find it.
   (The platform already adds `RISCV/drivers` etc. — no extra flags needed.)

Build result (generic, verified): SUCCESS — RAM ~53%, Flash ~38%.

## firmware/generic source layout
- `src/main.cpp` — hardware init (rcu/gpio/dma/ADC/DAC/display) and the two
  runtime loops: `OnTimer()` (audio @ 44.4 kHz, timer-driven — keep it fast) and
  the `while(1)` screen loop. The big `switch (Menu.mainMode)` here is the mode
  dispatch; each mode calls the matching `module_*` then `DACS.dac_out(...)`.
- `src/drivers/` — low-level hardware: `adc`, `dac`, `display`, `encoder`, `spi`,
  `SysTick`, `timer`.
- `src/lib/` — cross-cutting: `menu` (TFT menu navigation/enc handling) and `scope`
  (oscilloscope buffer + draw).
- `src/modules/` — the DSP/function blocks, one class per file: `module_vco`,
  `module_vcf`, `module_vca`, `module_lfo`, `module_env` (ADSR/ADR), `module_delay`,
  `module_noise`, `module_cal` (calibration).
- `src/res/` — resources: `modes.h` (main-mode ids), `colors.h` (RGB theme),
  `images.h` (welcome/arrow images), `font.h`, `frequency.cpp` (`freq[2113]` LUT).

Each `module_*` exposes its own `subMenuText[]`, `potsName[3]`, a `*Image[]` logo
and a `*Color`, which `main.cpp` wires into the `Menu` object per mode. Adding a
mode = new `module_*.cpp/h` + a `case` in `main.cpp`'s dispatch + a `modeXxx` id
in `res/modes.h`.

## Generated code — edit the source of truth, not the output
Artifacts are produced by `firmware/tools/` and **pasted by hand** into the
firmware (the scripts print to stdout; nothing is wired into the build). Do not
hand-edit the generated arrays — regenerate them. All three scripts use paths
**relative to the current directory**, so `cd firmware/tools/` before running them.

- **Frequency LUT** → `firmware/generic/src/res/frequency.cpp` (`freq[2113]`).
  `python3 generateLUT.py`, paste the `const float freq[...]` line.
- **Menu** → historical; the rework now keeps submenu text **per module** in
  `subMenuText[]` (see above) rather than one generated global block. `menu.txt`
  + `generateMenu.py` still exist for reference. If touching them: `menu.txt` uses
  **TABS** for nesting (spaces break it); `label|number` assigns a fixed jump
  address; each parent's first child is its `< back` entry.
- **Images** → module logos live in each `module_*.h` (`<name>Image[]`); welcome
  + arrow images in `res/images.h`. `python3 img.py` (needs
  `pip install numpy opencv-python`; reads `in.png`, 1-bit XOR+RLE compression of
  a 240px image), paste the `const uint8_t img[...]` line. There is a GIMP source
  (`in.xcf`) plus per-module `in-*.png` inputs (e.g. `in-vco.png`, `in-env.png`).

`generateMenu.py` and `generateLUT.py` are stdlib-only; only `img.py` needs extras.

## Hardware-revision switch
`firmware/generic/src/main.cpp` has `#define pcb_version 1` near the top
(`0` = first 3DPCB, `1` = rev1 PCB). It flips the encoder direction and inverts
P2/P3 potentiometers. Do not toggle it unless the task is about PCB revisions.
