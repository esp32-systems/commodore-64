# components/vic2 : the VIC-II

- `vic.c` has the registers, and works on core 0. When a line has been fetched it gets what the line shows, and at the end its sprites. That goes in a `VICLINE`, with registers changed in the line, each with where.
- `vic_draw.c` turns a `VICLINE` into the display's own bytes, three across for each pixel, on core 1. Characters are written a word at a time, and a sprite only touches where it is. It is the most used code on core 1, so any change to it is timed, and compared with what it drew before.

Collisions need the line drawn, so are only looked for in the frames after a program reads `$D01E` or `$D01F`, and on core 0.

A bad line can begin late, when `$D011` is written in the middle of one. That is what FLI and VSP use.
