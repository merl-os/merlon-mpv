# Merlon Media Player

A video player for Plasma 6 with the look of the Windows 11 Media Player and the manners of MPC-HC: it stays
out of the way and does everything from the keyboard. Underneath it is
[mpv](https://mpv.io). What it adds is that **it tells the truth about what you are seeing**: whether the film
gets to the screen as it is and, if not, why and what can be done about it.

It shares its look with the [Merlon Task Manager](https://github.com/merl-os/merlon-taskmanager) and is part of
[MerlOS](https://github.com/merl-os/merlon-os). The engine is written in Rust; the window, in C++20 and QML on
Qt 6 and KDE Frameworks 6.

![A film with the fidelity panel open](docs/screenshot.png)

## Features

- **Fidelity.** A dot next to the controls gives the verdict, and the panel (`Ctrl+4`) the reasons, one by one,
  with a button to mend each one where there is a way:
  - *Faithful*: nothing changes the picture more than the screen makes necessary.
  - *Adapted*: there is a conversion, such as HDR on a screen that is not in HDR.
  - *Degraded*: quality is lost without need, such as 24 fps at 60 Hz, dropped frames or the night light.

  Below is the whole chain: file, decoding, processing, output, compositor, screen, cadence and audio. What
  cannot be known is said to be unknown, never taken for good.
- **HDR.** On an HDR screen the film goes out as it is, with its own colour description, and the controls do
  not touch it. On any other it is converted with libplacebo, measuring each scene.
- **Colour.** SDR films keep their values, as in MPC-HC. The profile of the screen is applied once, by KWin.
- **Cadence.** Each frame is seen when it is due, and the player counts the ones that are not.
- **Subtitles.** SRT, ASS with its fonts, PGS, VobSub, WebVTT… Those with a similar name are loaded by
  themselves; others, from the menu or by dropping them. Delay, size, height, their brightness in HDR, and two at
  a time.
- **As much work as you want.** By default the graphics card does all it can to scale well; there are two lighter
  levels, for modest ones or for the battery.
- **Audio.** Tracks, delay, output, and Dolby and DTS untouched for a receiver.
- **Keyboard.** The keys of MPC-HC, all of them changeable, and a palette (`Ctrl+K`) with everything that can
  be done. Frame by frame, A-B repeat, speed, jumps of three sizes, go to a time.
- **Daily use.** It goes on where you left off, shows a picture of each moment over the seek bar, follows the
  films of the folder, stays on top, takes pictures of the film, obeys the media keys and the Plasma widget,
  and keeps the screen on while there is a film.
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

This way it carries its own mpv, libplacebo and FFmpeg, about 60 MB in all, and plays the usual formats whatever
the system has.

For a distribution, `scripts/dev.sh rpm` builds the package and `scripts/rpmtest.sh <folder>` checks it without
installing anything on the system. The package carries mpv and libplacebo, because the first mpv whose library
draws with its modern renderer (0.43) is not out yet, and uses the FFmpeg of the system. That of Fedora has
neither H.264 nor HEVC, which most films are in: `libavcodec-freeworld`, of
[RPM Fusion](https://rpmfusion.org), adds them.

```sh
mediaplayer film.mkv                          # or a folder, a list or an address
mediaplayer --fullscreen film.mkv
mediaplayer -o tone-mapping=bt.2390 film.mkv  # any option of mpv
```

## How faithful it is

`scripts/fidelity.sh` checks it in an isolated session, in about a minute, without touching yours:

- No value of a 10-bit test chart changes by more than about one level of 1023: from 0.95 to 1.01 in HDR, on a
  screen that can show the whole film, and from 1.03 to 1.09 in SDR, in four runs of each. mpv keeps its
  intermediate work in 16-bit floats, and that is what it costs.
- 239 frames of a 4K HDR film at 24 fps on a 60 Hz screen, with and without the controls: all of them on time.
- Compared with `mpv --vo=gpu-next`, the picture is the same: see `PLAN.md` (in Spanish), with the measurements
  and the reasons behind each decision.

**The honest limit:** the player can vouch for the signal it hands over, not for what the panel does with it. For
that you need a colorimeter.

## Not done or not tested

- Switching HDR and the refresh rate by itself when a film starts, and leaving them as they were. The panel
  tells when it is worth it and opens the page of the system where it is done.
- 24 fps films stutter on a 60 Hz screen: it is said, but cannot be avoided without changing the mode of the screen.
- KWin always composes the video, even in full screen; it has not been seen to hand it directly to the screen.
- Everything has been developed on an NVIDIA card (RTX 2080 Ti). AMD and Intel are pending.
- Disc menus, and looking for subtitles on the Internet.
- Dolby and DTS to a receiver: written, but there was none to test it with.
- It needs Wayland, and has only been tested on Plasma 6.8.

## Licence

GPL-3.0-or-later. The package includes mpv (GPL-2.0-or-later), libplacebo (LGPL-2.1-or-later) and several Rust
crates, with their licences. The icons are from Microsoft's Fluent System Icons, under the MIT licence
(`src/icons`). This project is not related to Microsoft.

The film of the screenshot is made from the “Altai” wallpaper of Plasma, by Alesya Khoteeva (CC BY-SA 4.0).
