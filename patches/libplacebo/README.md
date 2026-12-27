# Patched libplacebo for Merlon Media Player

The complete set of changes to upstream libplacebo, under its own licence, **LGPL-2.1-or-later**. They are small, do not
depend on the player and could go upstream.

- Repository: `https://code.videolan.org/videolan/libplacebo`
- Commit: `aaafef9d3f42daadb89511a04a83f6355443abae`

1. [`0001-create-only-the-queues-that-are-used.patch`](0001-create-only-the-queues-that-are-used.patch): libplacebo
   creates every queue of every family that it uses. An NVIDIA card has 27, and creating them takes more than half a
   second and tens of MiB. With this, only as many as `queue_count` says, except in the families of `extra_queues`,
   that are for others. mpv tells FFmpeg the ones there are.
2. [`0002-ten-bits-when-asked-for.patch`](0002-ten-bits-when-asked-for.patch): on a surface whose colour is not managed
   by Vulkan (`VK_COLOR_SPACE_PASS_THROUGH_EXT`, as mpv does on Wayland), it always chose 16-bit floats, even if the
   program asked for 10 bits. These take half the memory and, unlike half floats, are dithered to: the values that
   get to the screen are nearer to those of the film.
3. [`0003-ask-again-if-there-are-more-formats.patch`](0003-ask-again-if-there-are-more-formats.patch): libplacebo asks
   how many formats the surface takes and then for the list. If the compositor tells of more in between, the driver
   answers `VK_INCOMPLETE` and libplacebo gave up: the film was heard, but not seen. Now it asks again, as Vulkan says.

`scripts/dev.sh`, and the RPM package, apply them. How to keep up with upstream is in
[`patches/mpv/README.md`](../mpv/README.md).
