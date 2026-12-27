# Merlon Media Player

A faithful video player for Plasma 6 on top of mpv and libplacebo, a sibling of `../merlon-taskmanager`: same
conventions and the same look. Read `README.md` for what it does and what is missing, and `PLAN.md` (in Spanish)
for the decisions, with the measurements behind them.

## Commands

    scripts/dev.sh build           # builds patched libmpv and the app in Podman, without network; the host has no compilers
    scripts/dev.sh test            # the C++20 engine tests and the translation checks (CTest)
    scripts/dev.sh lint && scripts/dev.sh format
    scripts/demo-film.sh                          # once: a film with a bit of everything
    scripts/ui.sh <folder> [film] -- <actions…>   # uses the player as a person would, with screenshots
    scripts/fidelity.sh                           # values and cadence, about a minute
    scripts/codecs.sh                             # multi-codec HDR/HLG/SDR playback, fallback, and thumbnails matrix
    scripts/sandbox.sh <folder> <command…>        # anything else in that isolated session
    scripts/dev.sh rpm && scripts/rpmtest.sh <folder>    # the package and its checks
    scripts/dev.sh upstream                       # whether patches/ still fit the mpv and libplacebo of today, and build
    scripts/kinoite.sh                                   # installs it on the Kinoite image; this is what CI runs

`ui.sh` takes the actions of `tools/poke` (`key ctrl+k`, `move x y`, `click`, `wheel 1`, `wait ms`, `shot file`,
`run command`), with `UI_ARGS` for options of the program and `SANDBOX_SIZE`/`SANDBOX_SCALE` for the screen.
`SANDBOX_STRICT=1` makes KWin ask for the same permissions as in a real session. At most four sessions at once, and
none while measuring.

`scripts/real-screen.sh` opens windows on the real screen and turns HDR on: **only by hand and with the user's
permission**. No test touches the display settings of the session.

## Structure

- `patches/mpv/`: our patch against upstream mpv (`0001-wayland-embed-subsurface.patch`, documented in
  `patches/mpv/README.md`) exposing `mpv_wayland_embed_*` in `<mpv/wayland_embed.h>` so `vo=gpu-next` over Vulkan
  (`waylandvk`) attaches directly as a `wl_subsurface` to Qt's `wl_display` and parent `wl_surface`, with
  rounded-corner clipping, SDR gamma-keep tagging, presentation/color callbacks, and 10-bit capture. Published in
  the repository for GPL-2.0-or-later compliance and applied automatically by `scripts/dev.sh`,
  `.devcontainer/Containerfile`, and `packaging/mediaplayer.spec`.
  `0002-ten-bit-swapchain.patch` asks for 10 bits instead of 16-bit floats.
- `patches/libplacebo/`: only the Vulkan queues that are used (0.6 s less to start on NVIDIA), and 10-bit swapchains
  when asked for, and the list of surface formats asked for again when it grows. Patches are applied with `--fuzz=0`:
  keep them small, and one matter each.
- FFmpeg is upstream **without changes**, reduced with options of `configure` in `.devcontainer/Containerfile`
  (`/opt/ffmpeg`), GPLv3 and never `--enable-nonfree`. `scripts/licences.sh` installs the licences of all that goes with
  the player, and fails if there is a library without one.
- `.github/workflows/updates.yml`: every week, `scripts/update.sh` moves to the new versions of mpv, libplacebo, FFmpeg
  and the headers of NVIDIA; if it builds and passes, `scripts/propose.sh` opens a pull request with a package to try.
  What needs a graphics card (`fidelity.sh`, `codecs.sh`) is run by hand before merging it.
- `protocols/`: Wayland protocol XMLs (`kde-output-device-v2`, `plasma-window-management`, `fake-input`,
  `wlr-layer-shell-unstable-v1`), generated via `wayland-scanner` at CMake configure time.
- `src/engine/`, in C++20: everything that is not the window.
  - `director.{h,cpp}` and `control.cpp`: the thread that keeps mpv, Wayland helpers, and the interface in
    agreement, plus actions and commands.
  - `output.{h,cpp}`: display color model and what the film is drawn as (`target-trc`, `target-prim`, `target-peak`).
  - `clock.{h,cpp}`: presentation timestamps and cadence accounting from `wp_presentation`.
  - `fidelity.{h,cpp}`: pure verdict engine from measured facts; every finding has its test and its words in
    `Fidelity.qml`.
  - `actions.{h,cpp}`: all that can be done and its keys. The texts are in `Actions.qml`.
  - `settings.{h,cpp}`: comment-preserving TOML parser/writer for `~/.config/mediaplayer/settings.toml`.
  - `history.{h,cpp}`, `playlist.{h,cpp}`, `library.{h,cpp}`: recent films, playlists, and home library scanning.
  - `wayland.{h,cpp}`: `Screens` (`kde_output_device_v2`), `Awake` (`zwp_idle_inhibit_v1`), and `toggleOnTop`
    (`org_kde_plasma_window_management`) on private Wayland event queues.
  - `sound.{h,cpp}`: what PipeWire reports the audio output takes untouched.
  - `drivers.{h,cpp}`: with only NVIDIA cards, keeps EGL and Vulkan from loading Mesa and LLVM.
  - `thumbnails.{h,cpp}`: direct single-keyframe CPU decoder (`libavformat`/`libavcodec`/`libswscale`, 4 slice threads,
    per-decode codec teardown, 16-entry LRU cache) for seek previews and Home covers.
  - `mpv.{h,cpp}`: RAII wrapper around `mpv_handle`.
  - `memory.{h,cpp}`: glibc arena tuning (`mallopt`), `malloc_trim`, and `/proc/self/status` memory reporting for `--measure`.
- `src/`, in C++20: `Window` (one pixel stretched by the compositor when it is square, `PlainPixel`; painted only for
  the rounded corners), `Film` (`QQmlPropertyMap` exposing engine state directly
  to QML), `Mpris`, `NightLight`, `Shadow`, `CaptionGlyph`.
- `src/qml/`: the interface, a transparent `QQuickView` window above the video subsurface. Colours and sizes are in
  `Look.qml`.
- `tests/test_engine.cpp`: C++20 unit tests for the engine modules, property coverage, and `po/es/mediaplayer.po`.
- `tools/poke/main.cpp`: C++20 isolated-session UI test driver.

From back to front: the window, the film in a Wayland subsurface owned directly by `vo=gpu-next` over Vulkan, and
the QML interface. KWin gets the film untouched with its own `wp-color-management-v1` description, and the interface
in sRGB. When the controls go, so does their surface.

## Good to know

- **Sharing Qt's `wl_display` across threads**: every non-Qt thread (mpv's VO thread, `Screens`, `Awake`,
  `toggleOnTop`) uses its own `wl_event_queue` via `wl_proxy_create_wrapper()` and `wl_proxy_set_queue()`. Never
  invoke a Wayland destructor request on a proxy wrapper — wrap the parent factory instead so the child proxy
  inherits the queue.
- **Native Vulkan presentation & color management**: `vo=gpu-next` on `waylandvk` handles `wp_presentation`,
  `wp_fifo_v1`, `VOCTRL_GET_DISPLAY_FPS`, and `wp-color-management-v1` directly (10-bit swapchains,
  no OpenGL/EGL bridge and no artificial audio-delay offset), with `hwdec=vulkan,vaapi` sharing the Vulkan
  device and falling back cleanly to CPU (capped at 6 `vd-lavc-threads`, avoiding dead CUDA context leaks on
  unsupported codecs). `target-colorspace-hint-mode=source` preserves the film's mastering display metadata while
  `target-trc`/`target-prim`/`target-peak` control output conversion.
- **SDR shadows untouched (`sdr-gamma=keep`)**: `Director` sets `target-trc=<film curve>` and calls
  `mpv_wayland_embed_set_sdr_gamma22(mpv, true)` so mpv skips BT.1886-to-2.2 lifting while the Wayland surface is
  still tagged `gamma22` + `sRGB` so KWin does not lift it either.
- **Order of the start**: the window and the film first, and the interface (QML, Kirigami) while mpv opens the file.
  `Film` keeps what the engine tells until `start()`. Anything slow before `window.show()` is seen by the user.
- **Memory**: the engine is only awoken by a frame when somebody is measuring; what is freed goes back to the system one
  second after the film is closed; the file dialogs, whatever loads image plugins, and the pages load when used.
- The image has the hash of its recipe: after changing the Containerfile, `scripts/dev.sh image`.
- Films are loaded paused and start when their first frame is drawn; otherwise the first frames can be lost while
  colour is agreed on.
- `PlaybackRestart` on Vulkan can arrive before the second `track-list` notification marks the video track selected;
  `makeFace()` therefore runs from both `PlaybackRestart` and `track-list` updates (guarded by `m_faceRequested`).
- Every key that the engine tells must be created beforehand in `film.cpp`, or QML does not notice it
  (`tests/test_engine.cpp` checks this).
- A click on the interface would take the keyboard from the window: that is why it does not accept the focus and
  the window passes the keys on. Never pass it a `FocusOut`: Qt Quick would take the focus from its item, and only
  gives it back to the window that has the keyboard, so every key would be lost after an Alt+Tab or a file dialog.
- Always pass `needed ? nativeSurface(m_over) : nullptr` to `Director::placeBelow()` so `embed->below_sibling` never
  dangles when Qt hides or destroys the overlay window.
- KWin only lets a program keep its window on top if the installed `.desktop` file has
  `X-KDE-Wayland-Interfaces` and its `Exec` is the path of the program asking for it.
- Sending Dolby to an output that does not take it does not fail in mpv: it tries again and again, in silence, and
  stays silent for a while after going back. Only a seek or choosing the track again brings the sound back;
  `ao-reload` does not. That is why `settlePassthrough` asks PipeWire first and seeks to where it is.
- A 4K film from a Blu-ray takes substantial VRAM in the hardware decoder. With several sessions, or with another
  video player open on the host, the GPU can run out of memory (`VK_ERROR_OUT_OF_DEVICE_MEMORY` /
  `CUDA_ERROR_OUT_OF_MEMORY`): test in one session or use a smaller `SANDBOX_SIZE`.
- In `poke`, a click right after a turn of the wheel stops the page instead of clicking: wait 1500 ms.
- FFmpeg only tags a video as PQ if the encoder is told too: check the tags of every test film.
- The mpv of the build is compiled from `/src/mpv` inside the container (`.devcontainer/Containerfile`) with
  `patches/mpv/*.patch` applied, cached in `build/mpv-install` by patch checksum, and copied to `build/runtime`.
  When updating mpv or the patch, run `scripts/fidelity.sh`.

## Conventions

- Pure C++20, Qt 6, KDE Frameworks 6, and QML (plus C in `patches/mpv/`).
- Everything in the repository is in English: code, comments, documentation, scripts and commit messages. `PLAN.md`,
  which is for the author, is in Spanish.
- All visible text goes through `i18nc()` or `i18ncp()` and is translated by hand in `po/es/mediaplayer.po`, with the
  words of the Spanish Windows. `tests/test_engine.cpp` tells if any is missing or left over.
- No Microsoft logos or artwork that are not free.
- `.clang-format` is that of KDE.
