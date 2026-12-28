# Notes for coding agents

**hdslave Foundry** is a 16-voice drum machine with 808, 909 and 606 models for each voice: a CLAP plug-in for the Akai MPC Sample. It is made to run in hdslaveOS, the hdslave fork of Kerem Kiliç's Melodee. Its CLAP id is `com.hdslave.foundry`, and it builds to `build/Foundry.clap`.

The SP-16 target shares the CLAP ID, state, presets and sound. Its screen uses sp16plugins. See [Build for SP-16](README.md#build-for-sp-16) and the [touch guide](docs/control-guides/sp16/README.md).

The desktop CLAP targets also compile `src/foundry.cpp` through `mac-clap/CMakeLists.txt`. Keep fixes in that shared engine. The desktop wrapper owns its CC table and panel. Run the desktop host test and audio checks when the shared code changes.

## Read the workspace guide first

On the author's machine, this repository sits in one folder beside the other hdslave projects. That folder's `../AGENTS.md` and `../Workflow/` hold the shared workflow:
- building in the Linux VM;
- what hdslaveOS does to plug-ins;
- screen pages;
- reviews;
- publishing, the hub repository and staging for the SD card.

Read `../AGENTS.md`, then `../Workflow/plugins.md` and `../Workflow/host-facts.md`, before you change anything. The rules below hold either way.

## Build and test

- `./build.sh` builds the plug-in in a Linux arm64 container (image `melodee-builder`, Colima VM `melodee`). It runs `make all test`: the host tests in `tests/host.cpp` and the sound's fingerprint. Pass make targets to run others, for example `./build.sh sanitize` (ASan and UBSan over the host tests and fingerprint scenarios).
- `tools/bench.sh` counts the instructions of a 128-frame block with callgrind. A block is about 4.8 M cycles on one of the MPC's Cortex-A55 cores.
- Check the build's own exit code: `./build.sh | grep …` hides a failure.

- For SP-16 work, use `make sp16-test` in the SP-16 toolchain and check the unit binary and ZIP with sp16plugins. `make sp16-sanitize` runs the same tests under AddressSanitizer and UBSan. Keep `tests/fingerprint-sp16.txt` separate from the MPC hashes. Package only the ARMv7 binary with `tools/package-sp16.sh`. The preview uses ARM64.

## Rules

- **Fixed for saved projects.** Parameter ids, preset keys and choice orders never change once released, because saved projects and presets refer to them.
  - Add new ones at the end.
  - Ranges stay as they are too: the host stores bindings normalized to the range.
- **The sound is held to the bit** by `tests/fingerprint.txt`.
  - A refactor or speed-up must leave every hash unchanged. With `-ffp-contract=fast`, even reshaping a loop can change the last bit, so check after every edit.
  - Only a change meant to change the sound runs `make fingerprint-update`, and its commit says which hashes moved and why.
- **Real-time and determinism.** The output is the same at every block size. No allocation, locks or file I/O on the audio thread.
- **Notes** must survive how hdslaveOS sends them:
  - every MIDI event of a block arrives at frame 0;
  - a re-pressed key arrives as on, on, off;
  - CC 120 and 123 arrive at 0 on every channel when the host silences.
- **Commits** are made as `hdslave <111106843+hdslave@users.noreply.github.com>`, with Conventional Commits. Never push, publish or stage for the card without the owner's word.
- **Other agents' work.** Others may be working here. Check `git status` and `git worktree list`, and never edit, commit or reset files you did not change.
- **Names and art.** No trademarked names in the plug-in's names, presets, UI text or art. Art is original; fonts are OFL, with their licences in `licenses/`.
- **Read the README** before you change the sound. It lists the sources, the inferred values and the deliberate deviations. Keep it current: version, costs, and "not yet run on the MPC" until it has been.

## This plug-in

- **Voice order.** Voice indices and ids are BD RS SD CP LT MT HT CH OH CY RD CB CL MA CG B2: never renumber them.
  - The pad layout comes from `padVoice[]` in `src/params.h`.
  - Tests address voices with `padKey(v)`.
- **Parameter ids.** The kit's are 0-63. Voice v's are at 64 + 64v + offset; slots past 8 are at `V::slot8`. Every voice block is a multiple of three and starts with its Level.
- **The drums' own files** (MPC and SP-16, `FOUNDRY_WAVES`). Keep desktop independent. On MPC keep the original parameter rows in place, append new controls after Humanize, and keep Overlap off for existing projects.
  - `src/wave_file.h` reads and lists files on the host's main thread and never writes to the stick. `src/wave.h` plays one inside a `Voice`. The engine takes a file over in `takeWaves()` and hands the old one back through `retired`; the audio thread never opens, allocates or frees.
  - On MPC, push the wheel on either Wave bank to browse Samples. Plus on a WAV previews through the main stereo output. Preserve the kit and SC Key during preview. Only assignment or confirmed removal should call the host’s mark_dirty callback. On SP-16, **LOAD** asks the host for its own sample menu (`org.sixteen.sample-menu/1`). The page's list is for hosts without one.
  - The state names files by their path below the shared folder, or by a whole path when they are kept elsewhere, in a `WAVE` section after the parameter pairs that is written only when a drum has a file. A missing file loads, keeps its path and leaves the synth drum playing.
  - A drum with no file renders the same bits as before. Test MPC file selection and restore in `tests/host.cpp`. `tests/sp16_waves.h` and `tests/wave_file.cpp` cover all of this.
- **The SP-16's vector loops.** `src/voice_neon.h`, `Engine::chunkFast` and what it calls, `Reverb::block`, `Delay::echoes` and `WaveVoice::resample` give, to the bit, what the plain loops give.
  - They run for four samples or more while the audio thread rounds to nearest and flushes subnormals (`Shared::neon`). The plain loops play shorter runs, other rounding modes and the other editions.
  - A change to the sound goes into both. `make sp16-test` holds 64 random patches to the 0.8.0-sp16.1 build's sound (`tests/sp16_patches.h`).
- **Drum map.** `drumMapJson` in `src/foundry.cpp` tells hdslaveOS to play the pads as drums (notes 36-51). The SP-16 build leaves it out: DriftOS sets the pads itself, and `clap.note-name` names their keys.
- **Side-chain key.** A second stereo output port, "SC Key", carries the SC Source voice before its Level. hdslaveOS keys its master compressor from it.
- **Reference recordings** used for fitting stay in ignored `build/ref/`: never commit them.

## Release packaging

Every release ZIP includes the full repository `LICENSE.txt` beside the third-party notices, outside signed plug-in bundles. Preserve both when packaging the plug-in for another project.
