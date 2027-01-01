# Where it has got to

For whoever picks this up, a person or an AI. Read it first, then `plans.md`, which says what is done and what isn't, and `../todo.md` for what is left.

**It works on the PC and on the board** (29th December 2026). `../validation.md` says which games have been played, on each. It is on GitHub, and public (`github.md`).

## What it is

A Commodore 64 : a 6510, 64K, a VIC-II, two CIAs, a SID, a 1541 and a datasette. The same C code runs on the Olimex ESP32-P4-PC and, with SDL3, on a PC. It was made from `/aux/systems/commodore-128`, so that project's documents explain much of it too. `/aux/systems/common/reference.md` is how everything is done here.

## Where things are

| | |
| --- | --- |
| `source/c64` | The application : options, special keys, menu, settings |
| `source/components/c64` | The machine. `c64_machine.c` is the one to read first |
| `source/components/vic2` `cia` `sid` `cpu6502` `via` | The chips |
| `source/shared/parts/drive1541` | The real 1541, for drive 8 |
| `source/components/drives` | The other drives, by catching the KERNAL |
| `source/components/tape` | The datasette |
| `source/tests` | The tests. `tests.md` says what each is, and how to run it |
| `disks` | Things to try. Git ignores it |

## What is easily broken

- **The KERNAL is changed in memory.** `_Catch()` in `c64_machine.c`, and `DRVPatch()`, put a `$02` where LOAD and the drives' routines are caught. Each is only there while it is needed, as some programs add up the ROM.
- **Loading a tape quickly has its own time.** `ahead` is how far the tape and CIAs are ahead of the rest. Anything that gives a CIA a time must add it. A loop is only passed over if it is about to see nothing new.
- **After a quick block from tape the ROM finishes the job**, in the interrupt that would have read the last byte. Cyberload counts on how long that takes.
- **The 1541 is on core 1 on the board, but core 0 runs it too**, when a program looks at the serial bus. `_Take()` and `_Leave()` in `drive1541.c` say whose turn it is. It never goes past the C64's own time.
- **The three frame buffers aren't lined up alike in memory**, so each has its own `phases[]` in `display.c`, and its rows are built for it.
- **What is in RAM at the start matters.** `_FillRAM()` in `c64_machine.c`. Denniffia and Up'n Down's cartridge each need a 0 in one place.
- **A line has to be fetched before it ends.** `VICEndLine()` and `VICWrite()` see to it. Without that Turrican 2 jumps by 8 lines.

## Traps

- **`control.py` without `-r` or `--port` is the board.** On the PC, use `--port tcp:localhost:<port>`, with the port given to `-control`.
- Two emulators with the same `-control` port : the script talks to the first.
- VICE is built, at `/aux/builds/svn-mirror/vice/src/x64sc`. It needs `-console` when there is no display.
- `common/build/tmp/c64cmp` has pictures of the same disks in the C128's C64 mode and x64sc, from before this was begun.

## The rules

- **The board is shared.** The owner has to say that it can be used, each time, and `/aux/systems/board.md` says who has it.
- **No ROMs, and no games, in the repository.** `../roms.md`.
- Other emulators are read for facts, and run to compare with. None of their code is copied.
