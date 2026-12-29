# The plan

The Commodore 64, for the Olimex ESP32-P4-PC, Linux and Windows, from `commodore-128`, by `/aux/systems/common/reference.md`.

**Started on 29th December 2026.** A box is ticked the moment that part is done.

## Decisions

| | |
| --- | --- |
| The model | A C64 with a 6569 (PAL, 50Hz), or a 6567R8 (NTSC, 60Hz), 6526 CIAs and a 6581. The menu changes the CIAs to 8521s and the SID to an 8580. PAL is usual |
| Accuracy | As the C128's : the CPU a whole instruction at a time, with each access's cycle known, and the VIC a line at a time with what changed in it |
| Drive 8 | A real 1541 with its own CPU, on core 1, when a D64 or G64 is in it. Other drives, and other kinds of disk, are done by catching the KERNAL's serial routines |
| Tapes | `.tap`, wave by wave. The KERNAL's own blocks are copied in no time, and a program's own loader has the time that it spends waiting taken out. "As a real one" does neither |
| Starting a file | One item in the menu starts anything : a program, disk, tape or cartridge. `PRGRunFile()` |
| The licence | GPL version 3, as the C128's is, as there is code from xemu in it |

## The parts

- [x] The framework and the machine, from the C128, without its MMU, Z80, VDC and C128 mode. **Done when** BASIC runs, at 50Hz and 60Hz.
- [x] The VIC-II is a 6569 or 6567R8. **Done when** `timing.py` and `pictures.py` agree with x64sc.
- [x] The CIAs are 6526s or 8521s.
- [x] Tapes. **Done when** the KERNAL's loader, and each common kind of turbo loader, load as they do at a real one's speed. Of 44 real tapes, only Dragon's Kingdom doesn't load as a real one (it does quickly). Crystals of Carus and Mad Doctor don't load to the end here or in x64sc.
- [x] Starting any file, from the menu, `-start` and `control.py`.
- [ ] Disks, compared with x64sc over a varied sample.
- [x] Cartridges : each kind that the games have.
- [ ] The SID, joysticks and mouse, checked in programs.
- [x] The menu, settings, debugger and `control.py`, all tried.
- [x] The games that are on the card already (Mayhem in Monsterland and the others), in play, against x64sc.
- [x] About 2000 different games on the PC, the ones known to be hard first, with a runner that can be stopped and carried on. Every picture looked at. Counts, names and failures in `validation.md`.
- [x] The hardest on the board, and their speed : 15 games, not the 50 first meant. The rest are in `../todo.md`.
- [x] Windows.
- [x] It compiles for the board.
- [x] The documents.
- [x] On the board, at full speed.
- [ ] GitHub. It is there and public, at https://github.com/esp32-systems/commodore-64 (29th December 2026). Version 1.0 isn't released yet.

## What is reused

All from `commodore-128`, at `eadcfd1` with what was not committed there on 29th December 2026 (the ROMs in `/systems/roms`). Its own `plans.md` and `sources.md` say where it had each part from. `components/tape/src/cbmtape.c` is from `commodore-plus4`, with the C64's lengths of wave. `c64_program.c` is after the VIC-20's.

## Put off till later

| | |
| --- | --- |
| Saving to tape | Not done. SAVE to a disk works. Nothing here needs it yet |
