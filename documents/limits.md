# Limits

What it doesn't do, and what differs from a real one. As of 29th December 2026.

## What isn't there

- Saving to tape. SAVE to a disk works.
- A 1571 or 1581 with its own CPU. A D71 or D81 works by the KERNAL's routines only, so a game with its own loader has to be on a D64 or G64.
- A 1541 as drive 9, 10 or 11. While drive 8 is one, those aren't there.
- The user port, printers, light pens, paddles, and a second SID.
- An REU's memory can't be loaded from a file, or saved to one. It is empty after a restart. A cartridge that uses `$DF00` itself hides an REU's registers, as most freezers do.
- Cartridges : an EasyFlash can be read but not written, and the Expert isn't done. The kinds that are done are in `c64_cartridge.c`.

## Where it differs

- **The CPU runs a whole instruction at a time.** Each access is given its own cycle, so nearly nothing can tell.
- **The VIC is drawn a line at a time**, with what changed in that line. `source/tests/timing` compares it with VICE's x64sc : all 63 tests of what is read, and all 32 pictures, are the same, at 50Hz and 60Hz.
- **Turbo** isn't cycle exact at all, and the VIC doesn't stop the CPU in it.
- **The SID's mixed waveforms** are worked out, not measured from a chip. The filter is a usual 6581's, and they were all different. Voice 3, read by a program, doesn't have sync or ring modulation from voice 2. Sound is about 36ms behind the picture.
- **Drives that aren't a real 1541 are used by catching the KERNAL's routines.** A program that copies the KERNAL to the RAM and runs it there can only use a D64 or G64 in drive 8.

## Tapes

- Dragon's Kingdom loads with "Fast", but not "As a real one". x64sc stops at the same loader. Crystals of Carus, and Mad Doctor, don't load to the end here or in x64sc, so their files may be bad.
- A `.t64` has only the files, so it is always quick, and a game that loads more parts with its own loader can't find them.

## The display

- A 50Hz C64 on a 60Hz display has one frame in five shown twice, so scrolling isn't smooth. "Display" in the menu makes it 50Hz, if the monitor can.
- What is pressed is seen up to 10ms later than it could be, as a frame is given that long to be drawn. That is what keeps the picture steady.
- On the board, a few frames are shown twice in some games : 4 in 1000 in Robocop 2 and Gryzor.
- While a game loads with its own loader and has something moving, some frames aren't drawn on the board : in Turrican 2's, 33 of 50. The 1541 and the C64 are both being run then.
