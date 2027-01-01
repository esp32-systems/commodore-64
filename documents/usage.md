# Using it

A Commodore 64 on the Olimex ESP32-P4-PC board or on a PC, with a 1541 disk drive, a datasette, cartridges, joysticks and a mouse.

## Building it

In `source/c64` :

| | |
| --- | --- |
| `make emulator` | The PC version, `build/c64` |
| `make upload` | Build it for the board, and send it (about a minute) |
| `make windows` | The Windows version, on Linux, `build/windows/c64.exe` |

**It needs the C64's ROMs**, which aren't included : they go in `/systems/roms/commodore-64/` on the SD card, or `build/roms/commodore-64/` for the PC. `roms.md` says what they are, and where to get them.

## The PC version

`build/c64 -storage <directory> [options]`. The directory is its SD card : every file given to it, but `-load`'s, is inside that, and its name starts from there, as `/game.d64`.

| Option | |
| --- | --- |
| `<file>` | Start this file, from anywhere on the PC. It can be before or after the options |
| `-pal` `-ntsc` | 50Hz or 60Hz |
| `-start <file>` | Start any program, tape, disk or cartridge |
| `-tape <file>` | Put a tape in : a `.tap`, `.t64` or `.prg`. LOAD presses PLAY |
| `-slowtape` | Tapes load as slowly as real ones |
| `-cart <file>` | A cartridge : a `.crt`, `.bin` or `.rom` |
| `-reu <K>` | A RAM Expansion Unit : 128 (a 1700), 256 (a 1764), 512 (a 1750), and on, doubling, to 16384 |
| `-turbo` | The 6510 as fast as it will go |
| `-slowdrive` | The 1541 loads as slowly as a real one |
| `-fastdrive` | Drive 8 isn't a 1541, so is faster |
| `-8580` | The newer SID |
| `-8521` | The newer CIAs |
| `-8` to `-11 <what>` | What is in that drive : a D64, G64, D71 or D81, or a directory |
| `-load <file>` | A program (`.prg`) on the PC, and not in the storage : loaded and run |
| `-type <text>` | Type this once BASIC is ready. `\n` is RETURN |
| `-speed <n>` | 1 to 16 times, or 0 for flat out |
| `-frames <n>` `-screenshot <file>` `-dump <file>` | Run this many frames, then save the picture or the memory, and close |
| `-debug` | Start stopped, in the debugger |

## Starting a game

Put games on the SD card, in `/software/commodore-64`. Press Ctrl-F11 for the menu, choose "Start a file", and choose the game. It does what is needed :

| File | What happens |
| --- | --- |
| `.prg` `.p00` | Loaded and run |
| `.d64` `.g64` `.d71` `.d81` | Put in drive 8, then `LOAD"*",8,1` and `RUN` |
| `.tap` `.t64` | Put in the datasette, then LOAD and RUN |
| `.crt` `.bin` `.rom` | Put in, and the C64 restarted |

- **Most games use the joystick in port 2**, which is where the first one is. Some use port 1 : change "First joystick" in the menu, or make it both ports.
- **If a game asks for the next disk**, open the menu, choose "Drive 8" and the other disk, and close it.
- **If it asks to turn or rewind the tape**, "Tape" and "Player" in the menu do that.
- An American game may need "PAL or NTSC" changed, and "Restart".

## Keys that aren't the C64's

| | |
| --- | --- |
| Ctrl-F11 | The menu |
| Ctrl-F12 | Turbo, on or off |
| Ctrl-Escape | Restart |
| Scroll Lock | The debugger |

## The C64's keys

| PC | C64 | PC | C64 |
| --- | --- | --- | --- |
| Backspace | INST/DEL | Left Alt | Commodore |
| Home | CLR/HOME | Ctrl | CTRL |
| Insert | Pound | End, Escape | RUN/STOP |
| Delete | Up arrow | Page Down | RESTORE |
| `[` `]` | `@` `*` | Caps Lock | SHIFT LOCK, which stays down |
| `'` `=` | `:` `=` | `\` | `+` |
| `` ` `` | Left arrow | F1 to F8 | F1 to F8 |

The numeric keypad, which a C64 hasn't got, is a joystick in port 2 : 8, 2, 4 and 6 move, 7, 9, 1 and 3 go two ways at once, and 0 or 5 fires.

## The menu

Arrow keys move and change, and RETURN chooses. What it changes is kept, in `c64.cfg`, when it closes.

| | |
| --- | --- |
| Start a file | Above |
| Restart | As turning it off and on |
| PAL or NTSC | A 50Hz C64, or a 60Hz one. It is used from the next restart |
| RESTORE key | Presses it |
| Drive 8 to 11 | What is in it : an image or a directory |
| Tape | What is in the datasette |
| Player | PLAY and stop, and how far it has got. Left rewinds |
| Tapes load | "Fast" takes out the waiting. "As a real one" doesn't |
| Cartridge | Puts one in, or takes it out, and restarts |
| Cartridge's button | Presses it, if it has one, as an Action Replay does |
| RAM expansion | None, or an REU of 128K to 16MB. 512K is what most programs want. It is used from the next restart, and is empty then |
| Drive 8 is | A real 1541, or "Fast, not a 1541", which games with their own loaders don't work with |
| The 1541 loads | "Quick LOAD" : the 1541 opens the file, and the rest comes straight from the D64. Games' own loaders are as slow as they were. "Quick, flat out" runs everything as fast as it can while the drive is in use, music too. "As a real one" changes nothing |
| Display (the board) | 50Hz or 60Hz, for the monitor. RETURN twice restarts the board with the other. If it is 50Hz, press RETURN when you see it. If you don't, it goes back to 60Hz after 15 seconds |
| 6510 | 1MHz or turbo, which waits while the 1541 or the tape is used |
| Speed | Normal, several times that, or flat out |
| First joystick | Which port it is in, or both |
| Mouse (1351) | Which port it is in, or off |
| SID | 6581 or 8580 |
| CIAs | 6526 or 8521. Nearly nothing can tell |
| Volume | |

## The debugger

| | |
| --- | --- |
| Scroll Lock | Stop, and run again |
| F5, Escape | Run |
| F7, F8 | One instruction, or over a call |
| F9 | A breakpoint at the top line, or none |
| F2 | Back to where it is |
| F1 | Restart |
| F3 | The memory is the RAM alone, without the ROMs, chips or a cartridge over it |
| 0-9, A-F | The code's address. With Shift, the memory's |
| Up, Down | The memory, a screenful back or on |
| Tab, held | The picture |

## Controlling it from the PC

`source/scripts/control.py` controls the emulator from a PC while it runs : the board, over its USB-C cable, or the PC version with `--port tcp:localhost:<port>`, if that was started with `-control <port>`. In the Windows and Linux downloads it is beside the emulator, as `control.py`, and needs Python 3. It copies files, starts programs, presses keys, takes pictures, reads and changes memory, and measures the speed. [control.md](control.md) has all its commands.

## The launcher

On a board with the launcher, which keeps several systems in its flash, **Shift-Pause goes to the launcher's menu**, and so does Ctrl-Alt-AltGr with Shift. The machine is stopped at once, as when the board is reset. Without the launcher it does nothing.
