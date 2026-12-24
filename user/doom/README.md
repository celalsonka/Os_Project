# DOOM on our OS

The files in this folder, except `port/` and this README, are **not ours**: they are DOOM as
released by id Software (GPL, see `LICENSE`), in the portable "doomgeneric" version
(https://github.com/ozkl/doomgeneric, commit `e257a09`, 2026-10-11). Only the game itself was
copied; the files for other systems (X11, SDL, Windows, sound) were left out.

`port/` is ours: what DOOM needs from an operating system.

| File | Purpose |
|---|---|
| `port/doomgeneric_os.c` | The six functions doomgeneric asks of a platform: a frame (`draw`), sleep, the time (`uptime`), keys (`key_event`); `main` |
| `port/libc.c` | A small C library with only the functions DOOM calls: `malloc`, `printf`, `fopen`/`fread`/`fseek`, strings |
| `port/include/` | The C library headers (`stdio.h`, `stdlib.h`, ...) |

Changes to DOOM's own files are marked `OS port:`. Our programs use no floating point (the
kernel does not save the FPU registers on a task switch); four files were changed:
`g_game.c` (the `-timedemo` result in tenths), `m_config.c` (float settings, the config
directory: the file system has only a root directory), `m_config.h`, `v_video.c` (the mouse
speed box; there is no mouse).

`doom1.wad` is the game data of the shareware DOOM 1.9 (free to share unchanged). It is not in
git: `make` downloads it once and checks its MD5 checksum.

Run: `doom` on the command line. Arrows move, Ctrl fires, Space opens doors, Alt strafes,
Shift runs, Esc opens the menu. Options are passed on: `doom -warp 1 2` (episode 1, map 2),
`doom -timedemo demo1` (measures the frame rate).
