# Building OmniRec

[English](README.md) · [简体中文](README.zh-CN.md)

## Source layout

- `sysmodules/` contains the three background processes listed below.
- `overlay/` contains the Ultrahand menu and recording history.
- `common/` holds shared protocols, settings, naming, timestamps and HUD code. Both the overlay and the system modules use these headers.
- `deps/` pins Atmosphère, libnx and libultrahand as Git submodules.
- `lang/` holds translation files, and `assets/readme/` holds documentation media.
- `tools/` contains packaging, library patching and asset generation scripts.
- `tests/` contains host tests and optional local replay fixtures.

## Toolchain

Use a POSIX shell, Bash, Git, GNU Make, rsync, Python 3 and a configured [devkitPro](https://devkitpro.org/wiki/Getting_Started) environment. Keep the checkout path free of spaces. With devkitPro's package manager, install the Switch toolchain and the portlibs used by the overlay.

```sh
dkp-pacman -S --needed switch-dev switch-curl switch-zlib switch-minizip switch-mbedtls
git clone --recurse-submodules https://github.com/do-kiss/OmniRec.git
cd OmniRec
bash build.sh
```

For an existing clone, run `git submodule update --init --recursive` after pulling. The three gitlinks pin Atmosphère, libnx and libultrahand. The build compiles its own libnx archive under the checkout so it can use newer filesystem interfaces without replacing the system SDK. The installed devkitPro libnx package still supplies the toolchain rules and linker specs. To use a compatible prebuilt library, set `OMNI_LIBNX` to its prefix containing `include/` and `lib/libnx.a`.

The build copies the required Atmosphère libraries into `libraries/` and patches those copies. When changing the toolchain or dependency revisions, use a fresh checkout to avoid reusing cached objects. The generated assets are already in the repository. Ordinary builds do not need Swift, Pillow or system fonts.

## Output

`tools/package.py` checks module identities, versions, the boot flag, overlay metadata and translation consistency. It writes an **uncompressed folder** next to the checkout, currently `OmniRec-v0.9.83-23.6.0/`. The root contains `atmosphere/`, `config/` and `switch/`. C starts before HOME to monitor mapping queries. B's boot flag controls whether the recording module starts automatically. A and C use the System resource group. B keeps the Applet memory pool for transfer memory and closes its SM connection after the initial service lookups. Reboot once after upgrading from a build where C used the Applet resource group so the resident launcher runs with the new process metadata.

| Component | Program ID | Role |
| --- | --- | --- |
| `sysmodules/sys-omnirec` | `420000000524543A` | Capture, H.264 encoding, audio timing, file writing, shortcuts and IPC |
| `sysmodules/omnirec-launch` | `420000000524543C` | Startup checks, core launch and on-screen indicators outside the menu |
| `sysmodules/omnirec-donor` | `420000000524543B` | Managed session and temporary transfer memory during capture |
| `overlay` | Loaded by Ultrahand | Recording controls, settings and history |

## Host tests

Use a host compiler with C++20 and C11 support, and Python with [PyAV](https://pyav.org/) and the libx264 encoder. Run from the repository root.

```sh
python3 -m venv .venv
. .venv/bin/activate
python -m pip install av
bash tests/run.sh
```

GitHub Actions runs the host suite on pushes and pull requests. The packaged update check, local NVENC replay and separate font layout check require extra inputs and run locally.

The tests generate media in temporary directories, decode MKV and MP4, and exercise settings, file splitting, recording history and service transitions. Build first to include package update tests. To test mixed versions, pass an earlier installation directory with `OMNI_PREVIOUS`. The optional M85 replay reads `nvp-index.bin` and `nvp-stream-*.bin` from `tests/trace/`. Those samples are excluded from Git. Host tests cannot verify hardware capture, live memory use or compatibility with a particular title.

## Translations and artwork

Edit the JSON files in `lang/` together. Keep the same keys, placeholders and controller glyphs as `en.json`. Changing the HUD strings for saving, success, failure or missing frames also requires regenerating `common/hud/hud_labels.h`.

The optional asset tools use macOS fonts. Install Pillow for the Python generators. Run only the command corresponding to the artwork you changed.

```sh
python3 tools/hud_labels.py
python3 tools/indicator_font.py
swift tools/brand.swift
```

For the separate font-metric layout check, set `ULTRAHAND_LANG` to the absolute path of the `lang` folder in an Ultrahand Overlay checkout and run `python3 tests/layout.py` on macOS.
