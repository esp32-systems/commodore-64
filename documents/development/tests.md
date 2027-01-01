# The tests

All need the PC version built first (`make emulator` in `source/c64`), and run on the PC. None needs the board.

| | Against | How long | |
| --- | --- | --- | --- |
| `make -C source/components/c64/test test` | The PLA's published table | Seconds | The memory map in each of its 32 modes, the port, and the KERNAL where it is caught |
| `make -C source/shared/parts/6502/test test` | Published tests for each opcode, which it downloads the first time | Seconds | The 6502 |
| `make -C source/shared/parts/sid/test test` | Worked out | Seconds | Frequencies, envelopes, the ADSR bug |
| `source/tests/timing/timing.py` | VICE's `x64sc` | 5 seconds | Chips and the REU, read at every cycle after something starts. `REU` alone runs those. `-ntsc`, and `-8521` for the newer CIAs |
| `source/tests/timing/pictures.py` | VICE's `x64sc` | 6 seconds | The VIC's picture, each pixel. `-ntsc`. `-k <directory>` keeps what it drew |
| `source/tests/cartridges/cartridges.py` | VICE's `x64sc` | 15 seconds | Each type of banked cartridge, made by it |
| `source/tests/cartridges/freeze.py` | What the cartridge does | Some seconds | The button of each type of cartridge that has one, with cartridges made by it |
| `source/tests/tapes/tapes.py` | What was put on the tape | Some seconds | Tapes that it makes, with each kind of loader, quickly and as slowly as a real one |
| `source/tests/keys.py` | What the keys do | 15 seconds | Keys that are let go at once are still seen by the debugger, the menu and RESTORE |
| `source/tests/restart.py` | What is on after it | Some seconds | Reset, or starting a file, leaves nothing of the last game in RAM |
| `source/tests/relative.py` | The disks' formats | Some seconds | Relative files in directories and each kind of image |

The scripts take part of a test's name, to run only those. `timing`, `pictures` and `cartridges` need VICE, at `/aux/builds/svn-mirror/vice`.

`source/tests/sanity` measures the CPU alone, on the board. `source/tests/testdisplay` shows a picture to set the display up by.

## When they were last run : 29th December 2026

| | |
| --- | --- |
| Memory | 33,928 tests, 0 wrong |
| 6502 | 186,544 tests, 0 wrong |
| SID | 0 wrong |
| `timing.py` | 142 of 142 the same as VICE, on 31st December 2026 : PAL, NTSC and 8521. 79 of them are the REU |
| `pictures.py` | 32 of 32 the same, PAL and NTSC |
| `cartridges.py` | 16 the same. 5 differ, only in what was in RAM before it was written, or where there is nothing : Final Cartridge 3, Action Replay, KCS, Atomic Power and EasyFlash |
| `freeze.py` | 5 of 5 : Action Replay, KCS, Final Cartridge 3 and Atomic Power have a button, and Ocean's has none |
| `tapes.py` | 28 of 28 |
| `relative.py` | 12 of 12 |
| `keys.py` | 12 of 12 |
| `restart.py` | 2 of 2 |
| Windows, under Wine | BASIC, and `PRINT 6*7` |

Games are in `../validation.md`.
