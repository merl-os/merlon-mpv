# Merlon Media Player

A faithful video player for Plasma 6 on top of mpv, a sibling of `../merlon-taskmanager`: same conventions and
the same look. Read `README.md` for what it does and what is missing, and `PLAN.md` (in Spanish) for the
decisions, with the measurements behind them.

## Commands

    scripts/dev.sh build           # builds in Podman, without network; the host has no compilers
    scripts/dev.sh test            # the tests of the engine and of the translations
    scripts/dev.sh lint && scripts/dev.sh format
    scripts/demo-film.sh                          # once: a film with a bit of everything
    scripts/ui.sh <folder> [film] -- <actions…>   # uses the player as a person would, with screenshots
    scripts/fidelity.sh                           # values and cadence, about a minute
    scripts/sandbox.sh <folder> <command…>        # anything else in that isolated session
    scripts/dev.sh rpm && scripts/rpmtest.sh <folder>    # the package and its checks
    scripts/kinoite.sh                                   # installs it on the Kinoite image; this is what CI runs

`ui.sh` takes the actions of `tools/poke` (`key ctrl+k`, `move x y`, `click`, `wheel 1`, `wait ms`, `shot file`,
`run command`), with `UI_ARGS` for options of the program and `SANDBOX_SIZE`/`SANDBOX_SCALE` for the screen.
`SANDBOX_STRICT=1` makes KWin ask for the same permissions as in a real session. At most four sessions at once, and
none while measuring.

`scripts/real-screen.sh` opens windows on the real screen and turns HDR on: **only by hand and with the user's
permission**. No test touches the display settings of the session.

## Structure

- `engine/`, in Rust: everything that is not the window. `include/engine.h` is all that C++ sees: requests and
  answers go in JSON (`request.rs`).
  - `video.rs`, the thread that draws; `color.rs`, what the display wants and what the pixels are;
    `output.rs`, what the film is drawn as; `clock.rs`, how long each frame was seen.
  - `director.rs`, the thread that keeps mpv, the video and the interface in agreement; `control.rs`, what is
    asked of it.
  - `fidelity.rs` only judges, from facts: every finding has its test and its words in `Fidelity.qml`.
  - `actions.rs`: all that can be done and its keys. The texts are in `Actions.qml`.
  - `screens.rs`: what Plasma knows of the screen. `thumbnails.rs`: another mpv, without the GPU.
- `src/`, in C++: `Window` (black, with the round corners), `Film` (what the engine tells, as properties for QML),
  `Mpris`, `NightLight`, `Shadow`.
- `src/qml/`: the interface, a transparent window inside the other. Colours and sizes are in `Look.qml`.

From back to front: the window, the film in a Wayland subsurface of its own, and the interface. KWin gets the film
untouched, with its own colour description, and the interface in sRGB. When the controls go, so does their surface.

## Good to know

- **One Wayland connection per thread** (`VideoSurface::for_player`). It is the same socket, but
  `wayland-client` looks at its queue first and then gets ready to read: if two threads wait on the same
  `Connection`, one can take what the other is about to wait for, forever.
- What mpv draws and the description of the surface have to change in the same commit: `hold` and `release`.
- Films are loaded paused and start when their first frame is seen; otherwise the first ones are lost while the
  colour is agreed on.
- One frame is always queued (`wp_fifo_v1`): KWin starts composing as soon as anything changes and does not wait
  for a video that takes 5 ms to draw. The audio is delayed by the same amount.
- NVIDIA has no 10-bit EGL windows on Wayland: it is drawn in 16-bit floats.
- Every key that the engine tells must be created beforehand in `film.cpp`, or QML does not notice it.
- A click on the interface would take the keyboard from the window: that is why it does not accept the focus and
  the window passes the keys on.
- KWin only lets a program keep its window on top if the installed `.desktop` file has
  `X-KDE-Wayland-Interfaces` and its `Exec` is the path of the program asking for it.
- In `poke`, a click right after a turn of the wheel stops the page instead of clicking: wait 1500 ms.
- FFmpeg only tags a video as PQ if the encoder is told too: check the tags of every test film.
- The mpv of the build is that of the container (`.devcontainer/Containerfile`), copied to `build/runtime`. When
  updating it, run `scripts/fidelity.sh`.

## Conventions

- Rust wherever it makes sense; C++ only for what Qt and KDE demand.
- Everything in the repository is in English: code, comments, documentation, scripts and commit messages. `PLAN.md`,
  which is for the author, is in Spanish.
- All visible text goes through `i18nc()` or `i18ncp()` and is translated by hand in `po/es/mediaplayer.po`, with the
  words of the Spanish Windows. `engine/tests/translations.rs` tells if any is missing or left over.
- No Microsoft logos or artwork that are not free.
- `.clang-format` is that of KDE.
