# Merlon Media Player

A video player for Plasma 6 with the look of the Windows 11 Media Player and the manners of MPC-HC: it stays
out of the way and does everything from the keyboard. Underneath it is
[mpv](https://mpv.io) (`vo=gpu-next` on Vulkan via [libplacebo](https://libplacebo.org)) embedded directly in a
native Wayland subsurface. What it adds is that **it tells the truth about what you are seeing**: whether the film
gets to the screen as it is and, if not, why and what can be done about it.

It shares its look with the [Merlon Task Manager](https://github.com/merl-os/merlon-taskmanager) and is part of
[MerlOS](https://github.com/merl-os/merlon-os). The player and its engine are written in C++20 and QML on Qt 6 and
KDE Frameworks 6.

![A film with the fidelity panel open](docs/screenshot.png)

## Features

- **Fidelity.** A dot next to the controls gives the verdict, and the panel (`Ctrl+4`) the reasons, one by one,
  with a button to mend each one where there is a way:
  - *Faithful*: nothing changes the picture more than the screen makes necessary.
  - *Adapted*: there is a conversion, such as HDR on a screen that is not in HDR.
  - *Degraded*: quality is lost without need, such as 24 fps at 60 Hz, dropped frames or the night light.

  Below is the whole chain: file, decoding, processing, output, compositor, screen, cadence and audio. What
  cannot be known is said to be unknown, never taken for good. `Ctrl+J`, as in MPC-HC, writes the main figures
  over the film.
- **HDR.** Rendered directly with `vo=gpu-next` over Vulkan and `libplacebo` on its own Wayland subsurface. On an
  HDR screen the film goes out as it is via `wp-color-management-v1`, with its own colour description and mastering
  metadata, and the controls do not touch it. On any other it is tone-mapped with libplacebo, measuring each scene.
- **Colour.** SDR films keep their values, as in MPC-HC. The profile of the screen is applied once, by KWin.
- **Cadence.** Each frame is seen when it is due, synchronized directly by mpv's Wayland presentation clock, and the
  player counts any that are not.
- **Subtitles.** SRT, ASS with its fonts, PGS, VobSub, WebVTT… Those with a similar name are loaded by
  themselves; others, from the menu or by dropping them. Delay, size, height, their brightness in HDR, and two at
  a time.
- **As much work as you want.** By default the graphics card does all it can to scale well; there are two lighter
  levels, for modest ones or for the battery. Custom GLSL/Vulkan shaders are supported via `[mpv]`.
- **Audio.** Tracks, delay, output, and Dolby and DTS untouched for a receiver. If the output does not take them,
  they are decoded as usual and the panel says so.
- **Home.** What you have been watching, with its picture, and the films of your videos folder and of any other
  that you add.
- **Keyboard.** The keys of MPC-HC, all of them changeable, and a palette (`Ctrl+K`) with everything that can
  be done. Frame by frame, A-B repeat, speed, jumps of three sizes, go to a time.
- **Daily use.** It goes on where you left off, shows a picture of each moment over the seek bar, follows the
  films of the folder, stays on top, takes pictures of the film, obeys the media keys and the Plasma widget,
  and keeps the screen on while there is a film.
- **Light.** On the computer it is developed on, a 4K HDR film moves about a second after launching it, with 326 MiB of
  memory. [Compared with six other players](docs/comparison.md), only VLC starts sooner, with almost four times the memory.
- **Shared folders.** Films in those of Windows (`smb://`) and by SSH (`sftp://`), through `kio-fuse`.
- **Settings**, in a page and in a file that can also be written by hand
  (`~/.config/mediaplayer/settings.toml`), where any option of mpv fits under `[mpv]`.

The interface is in English and Spanish.

## Install

You need Podman. It is built in a container without network access, and nothing is installed on the system.

```sh
scripts/dev.sh image        # once: prepares the container (this does need the network)
scripts/dev.sh install      # for this user only, in ~/.local
scripts/dev.sh uninstall
```

This way it carries its own patched `libmpv` (Vulkan + Wayland subsurface embedding), `libplacebo` and FFmpeg,
about 40 MB in all, and plays the usual formats whatever the system has. That FFmpeg is the original one, only with
what a player uses, and links with 200 libraries less than those of the distributions.

For a distribution, `scripts/dev.sh rpm` builds the package and `scripts/rpmtest.sh <folder>` checks it without
installing anything on the system. The package carries our patched `libmpv` (see `patches/`) and `libplacebo`,
because upstream mpv does not yet support attaching `vo=gpu-next` over Vulkan to an external Wayland subsurface,
and uses the FFmpeg of the system. That of Fedora has neither H.264 nor HEVC, which most films are in:
`libavcodec-freeworld`, of [RPM Fusion](https://rpmfusion.org), adds them.

```sh
mediaplayer film.mkv                          # or a folder, a list or an address
mediaplayer --fullscreen film.mkv
mediaplayer -o tone-mapping=bt.2390 film.mkv  # any option of mpv
```

## How faithful it is

`scripts/fidelity.sh` checks it in an isolated session, in about a minute, without touching yours:

- No value of a 10-bit test chart changes by more than 1.2 levels of 1023 at 4K: **0.65 levels** in HDR (on a
  screen that can show the whole film) and **1.06 levels** in SDR. mpv keeps its intermediate work in 16-bit floats
  and hands KWin 10 bits, dithered.
- 239 frames of a 4K HDR film at 24 fps on a 60 Hz screen, with and without the controls: 0 off cadence, 0 gaps,
  exact 3:2 pulldown (`{'2': 119, '3': 120}`), using ~5.4 % of one CPU core with native Vulkan Video (`vulkan`).
- `scripts/codecs.sh` verifies 17 scenarios across 12 generated files and one of Dolby Vision 7 with
  its second layer, which has to come out within 1.5 levels of what it carries (H.264 8-bit/10-bit/portrait/1080i,
  HEVC 8-bit/HDR10 PQ/HLG, VP9 8-bit/10-bit HDR, AV1 8-bit/10-bit HDR, MPEG-2 PAL anamorphic BT.601, ASS
  subtitles, and AAC/Opus/AC-3/E-AC-3/FLAC audio), checking 10-bit captures, hardware Vulkan Video and CPU
  fallback, HDR passthrough and SDR tone-mapping, RAM ceilings, and thumbnails.
- See `PLAN.md` (in Spanish) for the measurements and the architectural decisions behind them.

**The honest limit:** the player can vouch for the signal it hands over, not for what the panel does with it. For
that you need a colorimeter.

## Not done or not tested

- Switching HDR and the refresh rate by itself when a film starts, and leaving them as they were. The panel
  tells when it is worth it and opens the page of the system where it is done.
- 24 fps films stutter on a 60 Hz screen: it is said, but cannot be avoided without changing the mode of the screen.
- KWin always composes the video, even in full screen; it has not been seen to hand it directly to the screen.
- Everything has been developed on an NVIDIA card (RTX 2080 Ti). AMD and Intel are pending, also in
  the [comparison with other players](docs/comparison.md).
- Disc menus, and looking for subtitles on the Internet.
- Dolby and DTS to a receiver: written, but there was none to test it with.
- It needs Wayland, and has only been tested on Plasma 6.8.

## Licence

GPL-3.0-or-later. With the player go, with their licences:

- mpv (GPL-2.0-or-later) and libplacebo (LGPL-2.1-or-later), with all our changes in [`patches/`](patches/mpv/README.md).
- With `scripts/dev.sh install`, but not in the package, also FFmpeg without any change, built under the GPL version 3
  or later and with nothing that is not free (`--enable-nonfree`), and the libraries of Fedora that the system lacks.
  `share/licenses/mediaplayer/LIBRARIES.txt` tells the exact version of each, how FFmpeg is configured, and where the
  source code is.

Some formats, such as H.264 and HEVC, are patented in some countries. The package does not carry their decoders.

The icons are from Microsoft's Fluent System Icons, under the MIT licence (`src/icons`). This project is not related to
Microsoft.

The film of the screenshot is made from the “Altai” wallpaper of Plasma, by Alesya Khoteeva (CC BY-SA 4.0).
