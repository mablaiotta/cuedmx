# CueDMX

**English** · [Español](README.es.md)

CueDMX is an open-source, real-time stage lighting console written in C++20, built for independent theatre and
technical education. A deterministic 40 Hz engine drives up to 256 DMX universes over Art-Net and sACN, plus one over USB.

> The user interface, the user manual and the code comments are currently written in **Spanish**.

## Why CueDMX

Small theatres, rehearsal rooms and technical schools need a console that runs on the computers they already have,
costs nothing and can be studied and modified. CueDMX offers two ways to work on the same engine:

- **Simple mode**: a guided, touch-friendly view for students and occasional operators (group faders, quick scenes,
  GO / PAUSE / BACK).
- **Pro mode**: a dockable console with a command line, attribute families, executors and a tracking sheet.

## Features

- **Output**: Art-Net 4 and sACN (E1.31) for up to 256 universes; USB DMX (Enttec DMX USB Pro, Open DMX / FTDI) for
  one universe.
- **Cues**: tracking with *Cue Only*, individual fade and delay times, GO / Follow / Time triggers, Move In Black,
  per-cue commands and notes.
- **Programming**: command line, presets, groups, macros, executor pages and a 2D stage layout.
- **FX engine**: phasers on dimmer, position and RGB with BPM speed masters.
- **Fixtures**: GDTF import, built-in fixture editor, multi-cell fixtures and a library converter (CueDMX, GDTF,
  grandMA2 XML, QLC+, Freestyler).
- **CueDMX Remote**: touch web interface for phones and tablets, served by the application on port 8080, with LAN
  discovery.
- **Control surfaces**: USB MIDI with learn mode and feedback (Windows and Linux).
- **Theatre script**: script and cue notes window linked to lighting cues.

## Download

Installers and portable builds are published on the [Releases page](https://github.com/mablaiotta/cuedmx/releases).

| System | Installer | Portable |
| --- | --- | --- |
| Linux (x86_64) | `.deb` | `.tar.gz` |
| Windows | `_setup.exe` | `.zip` |
| macOS (Universal, ad-hoc signed) | `.dmg` | `.zip` |

## Quick start

```sh
cuedmx-gui                    # desktop console
cuedmx-gui --simple           # force Simple mode
cuedmx-engine                 # headless engine with a command prompt
```

The `.deb` package installs the desktop console as `cuedmx`; the Linux portable starts it with `./cuedmx.sh`.

With the application running, open `http://<computer-ip>:8080` on a device in the same network to use CueDMX Remote.
The full guide is the [user manual](docs/MANUAL_DE_USUARIO.md) (Spanish), also available from the application's
help menu.

## Building from source

Requirements: CMake 3.25+, a C++20 compiler (GCC 11+, Clang 14+ or MSVC 2022) and, for the GUI, OpenGL. A system
GLFW is used if present, otherwise CMake downloads GLFW 3.4. Dear ImGui (docking) is always fetched by CMake.

On Debian / Ubuntu (`libasound2-dev` is optional and enables MIDI):

```sh
sudo apt install build-essential cmake libgl1-mesa-dev libglfw3-dev libasound2-dev
```

```sh
cmake -B build
cmake --build build -j$(nproc)
ctest --test-dir build --output-on-failure
```

CMake options: `-DCUEDMX_BUILD_GUI=OFF` builds only the headless engine; `-DCUEDMX_BUILD_TESTS=OFF` skips the tests.
Binaries are written to `build/`.

## Architecture and tests

| Part | Target | Role |
| --- | --- | --- |
| Core engine | `cuedmx_core`, `cuedmx-engine` | Patch, programmer, cuelists, tracking and DMX output on a 40 Hz (25 ms) thread. |
| Desktop UI | `cuedmx-gui` | Dear ImGui + GLFW + OpenGL 3. |
| CueDMX Remote | `src/net/remote/` | HTML, CSS and JavaScript embedded in the binary; works offline. |
| Converter | `cuedmx-converter` | Command line fixture library converter. |

The core does not depend on the UI and uses only the C++ standard library, native sockets and platform APIs.

The repository has 21 test suites. They include a stress test that patches all 256 universes and measures cycle time,
allocations and overruns, and a simulation of a 90-minute theatre performance. Those two are excluded from the CI
release workflow; run them locally with `ctest`. Set `CUEDMX_STRICT_BUDGET=1` to make the real-time budget a failure.

## Security

**CueDMX Remote has no password and no encryption.** Anyone who can reach port 8080 can control the lights. Use it
only on trusted, isolated networks and never expose it to the internet. `cuedmx-gui --no-web` disables it.

## Project status and contributing

Current version: 1.0.0. Areas where help is welcome:

- English translation of the interface and the manual.
- MIDI support on macOS.
- Optional authentication for CueDMX Remote.

Bug reports and pull requests are welcome through GitHub. Please keep the core independent from the UI, add or update
tests with every behaviour change and avoid new dependencies unless clearly necessary. Contact:
<contacto@matiasblaiotta.ar>.

## License

CueDMX is free software under the [GNU Affero General Public License v3.0 or later](LICENSE).
Third-party components are listed in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

**Section 13 (remote network interaction).** CueDMX Remote lets other users interact with the program over a network.
If you modify CueDMX and offer that version this way, you must offer those users its source code. The web interface
does so with a link in its footer; in a modified version, point that link (in `src/net/remote/remote.html`) to your
own source.

CueDMX is not affiliated with or endorsed by MA Lighting (grandMA2, grandMA3), the QLC+ project or Freestyler. Their
names are used only to describe file format compatibility.

Copyright © 2026 Matías Alejandro Blaiotta.
