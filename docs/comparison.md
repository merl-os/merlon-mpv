# Merlon Media Player and others

From launching the program until the film moves, and the memory it takes while playing. Measured on 25 December 2026.

**4K HDR film** (HEVC, 10 bits, 23.976 fps)

| Player | Until it moves | Memory | Processor, of one core |
| --- | --- | --- | --- |
| VLC 3.0.24 | **0.65 s** | 1189 MiB | 77 % |
| **Merlon 0.1.0** | 1.05 s | **326 MiB** | 5.5 % |
| Dragon 26.12.0 | 1.32 s | 690 MiB | 14.5 % |
| Haruna 1.9.0 ¹ | 1.58 s | 562 MiB | 5 % |
| mpv 0.41.0, `--hwdec=auto` ² | 1.61 s | 337 MiB | **3 %** |
| Showtime 50.1.1 ³ | 1.85 s | 657 MiB | 84 % |
| mpv 0.41.0 | 1.94 s | 1198 MiB | 59 % |
| Celluloid 0.30 | 2.05 s | 1596 MiB | 100 % |

**1080p film** (H.264, 8 bits, 23.976 fps)

| Player | Until it moves | Memory | Processor, of one core |
| --- | --- | --- | --- |
| VLC 3.0.24 | **0.99 s** | 389 MiB | 31 % |
| **Merlon 0.1.0** | 1.02 s | 285 MiB | 4 % |
| Dragon 26.12.0 | 1.29 s | 471 MiB | 4 % |
| Haruna 1.9.0 ¹ | 1.53 s | 463 MiB | 4 % |
| mpv 0.41.0, `--hwdec=auto` ² | 1.53 s | **277 MiB** | **2 %** |
| mpv 0.41.0 | 1.61 s | 405 MiB | 10 % |
| Celluloid 0.30 | 1.64 s | 611 MiB | 27 % |
| Showtime 50.1.1 | 1.72 s | 423 MiB | 29 % |

1. The package of Fedora always loads the FFmpeg without H.264 or HEVC, and does not open these films. It was measured
   with the complete one (`LD_LIBRARY_PATH=/usr/lib64/ffmpeg`).
2. mpv decodes with the processor unless it is told otherwise.
3. In 4K it showed about 16 of the 24 frames of each second.

## How

- Medians of five rounds, all the players by turns, after another that does not count. Only while the rest of the
  computer was calm; what got disturbed was repeated. All the figures: [comparison.txt](comparison.txt).
- The packages of Fedora 45, with `libavcodec-freeworld` of RPM Fusion, and the RPM of Merlon that is published. Each as
  it comes, in the window that it opens by itself, whose size is not the same in all.
- The time is taken from outside: the centre of the film changes colour in every frame, and a program looks at the
  screen every few milliseconds until it sees both colours.
- The memory is the resident one (`Rss`), five seconds later. It counts whole the libraries shared with other programs.
- In an isolated session of KWin 6.8.4, 3840 × 2160 at 170 %, without HDR, on a Ryzen 9 5900X and an RTX 2080 Ti
  (driver 620.85.02). The films have no sound and were already in memory, as were the programs.

It is one computer. With a card of AMD or Intel the order may be another: part of what Merlon gains over mpv is what the
driver of NVIDIA takes to prepare Vulkan.
