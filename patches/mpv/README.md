# Patched mpv for Merlon Media Player

Merlon Media Player embeds `libmpv` running `vo=gpu-next` (libplacebo) directly over **Vulkan** inside a dedicated `wl_subsurface` attached to the application's Wayland window, with the QML controls rendered in a transparent overlay above it.

Upstream `libmpv` does not yet support attaching a native `vo=gpu-next` Vulkan/Wayland output to an external `wl_display` and parent `wl_surface` (issues `#1242` and `#18343`). This directory publishes the complete patch set applied on top of upstream `mpv` so that every binary distributed by this project has its corresponding complete source code available under the **GPL-2.0-or-later** / **LGPL-2.1-or-later** licence of `mpv`.

## Upstream base

- Repository: `https://github.com/mpv-player/mpv`
- Commit: `af4a2cd74959d5f734f3d772dae7362c661cf740`

## Patches

1. [`0001-wayland-embed-subsurface.patch`](0001-wayland-embed-subsurface.patch)
   - Adds public header `include/mpv/wayland_embed.h` (`mpv_wayland_embed_set`, `mpv_wayland_embed_resize`, `mpv_wayland_embed_place_below`, `mpv_wayland_embed_set_sdr_gamma22`, `mpv_wayland_embed_capture`, `mpv_wayland_embed_get_info`).
   - Uses a dedicated `wl_event_queue` and `wl_proxy_create_wrapper` on the host's `wl_display` so mpv shares the Wayland connection safely with Qt 6.
   - Creates a `wl_subsurface` attached to the host's parent `wl_surface` (desynchronized, empty input region) instead of an `xdg_toplevel`, preserving native Vulkan presentation (`wp_fifo_v1`, `wp_presentation`), `wp_color_management_v1` HDR passthrough, fractional-scale exact output mode sizing, and hardware decoding (`nvdec` / `vulkan` / `vaapi`).
   - Adds optional SDR gamma-2.2 tagging (keeping BT.1886 pixel values untouched), rounded-corner alpha masking in windowed mode via `libplacebo` (`pl_dispatch`), presentation cadence callbacks, and 10-bit RGB framebuffer readback for automated colour fidelity tests.

## Building

Apply the patches on top of the pinned upstream commit and build with Meson:

```sh
git clone https://github.com/mpv-player/mpv.git
git -C mpv checkout af4a2cd74959d5f734f3d772dae7362c661cf740
git -C mpv apply /path/to/patches/mpv/*.patch
meson setup build mpv -Dlibmpv=true -Dvulkan=enabled -Dwayland=enabled -Dgl=disabled -Dx11=disabled
ninja -C build
```

The development container (`.devcontainer/Containerfile`), `scripts/dev.sh`, and the RPM package (`packaging/mediaplayer.spec`, which also bundles the upstream tarball and patches in its SRPM) apply these patches automatically.
