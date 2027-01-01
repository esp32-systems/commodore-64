# Changes

What has changed, newest first.

## 1st January 2027 : version 1.2

- **Ctrl-F11 opens the menu**, and closes it. It was Print Screen, which Windows and Linux use for a picture of the screen. Print Screen is now an ordinary key.
- **The Windows and Linux downloads have `control.py`**, which works the emulator from a script or the command line. It needs Python 3. `control.md` has its commands.
- `install.md` explains the launcher, which keeps several emulators on the board.

## 1st January 2027 : version 1.1

- **On the SD card, everything but the ROMs is in `/software/commodore-64`**, which was `/commodore-64`. Move yours, or it won't find them. That is the games, the disks, and the settings. The ROMs stay in `/systems/roms/commodore-64`.
- **An REU**, of 128K to 16MB : "RAM expansion" in the menu, or `-reu`. It is the same as VICE's to the cycle, in 79 tests. Sonic the Hedgehog, which needs one, plays on the board with 512K, and on the PC with 256K too.
- **Loud sounds no longer distort.** Three loud voices on a SID were more than 16 bits, so their tops were cut off. Everything is half as loud, so turn the volume up. Found in the Commodore 65 emulator, by comparing with MAME's SID and VICE's reSID.
- **On the PC, a file is started by its name by itself**, as the last thing on the line. `-start` is for one on the storage. `usage.md` has them.
- The parts that the emulators have in common are in one place, https://github.com/esp32-systems/components, as `source/shared`. Nothing is different to use. A `git clone` needs `--recurse-submodules`, or the first `make` fetches it.

## 29th December 2026 : version 1.0

The first version. It was made from the Commodore 128 emulator on 29th December 2026. What it has that the C128's C64 mode hadn't then :

- A wave from the tape is seen to the cycle, as x64sc sees it. Before, an interrupt could be an instruction late, so the KERNAL now and then lost its place in a tape that runs a little fast : Cosmic Pirate, Everyone's a Wally and Mercenary.
- RAM starts with a pattern like a real C64's, 4 bytes of `$FF` and 4 of 0 in turn, as some programs use what was there : Denniffia's unpacker went back to BASIC without it, and Up'n Down's cartridge needs a 0 at `$0314`.
- Starting a file, or Reset, is turning the C64 off and on, so nothing of the last game is left in RAM. Before, one that had put its own start at `$8000` was started again instead of what was asked for.
- **Tapes** : `.tap` files, wave by wave, and `.t64`. The waiting is taken out of any loader, or they load as a real one does.
- **One item in the menu starts any file.**
- **PAL and NTSC C64s with their own VIC (6569 or 6567) and 6526 CIAs**, or 8521s.
- **More cartridges** : KCS Power, Atomic Power, Epyx FastLoad, and a freeze button for those that have one.
- **The picture is drawn in three buffers in turn**, so one that is late is never seen half drawn, and in about half the time.
- The CIAs' serial register, the scroll register in the middle of a line, late bad lines, the raster's number at the ends of lines, and sprites just before a bad line are as x64sc has them. Creatures showed the last.
- An Action Replay that is told to let go stays as that left it.
- Quick LOAD leaves a file that is loaded over the STOP vector to the KERNAL. F-14 Tomcat's start is one.
- What is read where there is nothing (`$DE00`, or colour RAM's top half) is what the VIC has just fetched, as on a real one. Rock'n Wrestle needs it.
- The three buffers are really used on the board. Before, the driver never lined them up as was asked, so there was only one.
- A frame has up to 10ms to be drawn before it is shown, and one that is late doesn't cost the next.
- The key that chooses something in the menu isn't seen by the C64 when the menu closes. An Action Replay started that way showed its freezer.
- The 1541 no longer holds up the C64 on the board : core 0 runs it for itself when a program looks at the bus.
- A line is fetched before it ends, even if a bad line holds up an instruction until then. Turrican 2's title and status area jumped by 8 lines without it.
- A quick tap of Scroll Lock, the debugger's other keys or Page Down (RESTORE) isn't missed. They were only looked at now and then.
- `control.py display` says how long core 0's longest frame was, and why frames weren't drawn.
- A program that reads the KERNAL finds what is really there, and not the marks that drives and tapes are caught by. Space Gun's cartridge was black without it.
- A `.t64`'s file can go under all of the ROMs and the chips, up to `$FFFD`. Thruster Ball, Ocean Conqueror and Twin Kingdom Valley need it.
- STA with an index reads the address before it writes, as a 6510 does, so it clears a CIA's flags. Pool Billard needs it.
- Tapes load quickly when their first file has the tape's own interrupt vector in it, and when a title page shows as the end is waited for. Hawkeye needs both.
