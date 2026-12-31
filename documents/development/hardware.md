# The hardware

What the Commodore 64 has, as this emulator needs it. Bits are written 7 to 0. **Checked** means that `source/tests` compares it with VICE's x64sc.

## Timing

| | PAL (6569) | NTSC (6567R8) |
| --- | --- | --- |
| The 6510's clock | 985,248Hz | 1,022,727Hz |
| Cycles in a line (checked) | 63 | 65 |
| Lines in a frame (checked) | 312 | 263 |
| Frames a second | 50.12 | 59.83 |
| CIA time of day | 50Hz | 60Hz |

The 1541 has its own clock, of 1,000,000Hz. Its disk turns 300 times a minute, so 200,000 cycles a turn.

## Memory

64K of RAM, with ROMs and chips over parts of it. The 6510's port at `$0000` and `$0001`, and the cartridge's EXROM and GAME lines, choose which. `source/components/c64/test/memorytest.c` has the whole table (checked).

| `$0001` | |
| --- | --- |
| 0 | LORAM : BASIC at `$A000` |
| 1 | HIRAM : the KERNAL at `$E000` |
| 2 | CHAREN : 1 the chips at `$D000`, 0 the characters |
| 3 | The datasette's data out |
| 4 | 0 when one of the datasette's buttons is down |
| 5 | 0 turns its motor on |
| 6-7 | Nothing. As inputs, they keep what was last put out for part of a second |

| Address | |
| --- | --- |
| `$D000` | VIC-II, 47 registers, seen again every 64 bytes |
| `$D400` | SID, again every 32 bytes to `$D7FF` |
| `$D800` | Colour RAM, 1K of 4 bits. The top 4 read as what the VIC has just fetched (checked) |
| `$DC00`, `$DD00` | CIA 1 (keyboard, joysticks, IRQ) and 2 (serial bus, the VIC's bank, NMI) |
| `$DE00`, `$DF00` | The cartridge's. With none, what the VIC has just fetched (checked) |

## The REU

At `$DF00`, again every 32 bytes. It copies to, from, or swaps with the C64's memory, or compares, with the 6510 stopped.

- A byte takes a cycle, and 2 for a swap. A comparison that fails takes another, unless it was at the last byte.
- It sees what the 6510 would, chips and ROMs too, but finds RAM at `$0000` and `$0001`.
- The VIC has the bus first. A write can be done in the first cycle that the VIC wants it, but not a read (checked).
- Its chip counts 19 bits, so one of more than 512K goes round in each 512K. The rest of the bank stays as it was written.
- Writing half of a 16 bit register puts the other half back to what was last written there.
- An interrupt that comes as it copies is taken after one more instruction (checked).

"Checked" is against VICE's x64sc, not a real one.

## The VIC-II

- A bad line is one from `$30` to `$F7` whose low three bits are YSCROLL, with the display on. The VIC takes the CPU's bus from cycle 12, for 40 fetches. The CPU can still write for 3 cycles.
- Each sprite on a line takes 2 cycles, and 3 before the first. Those that follow one another share it. Sprites that end just before a bad line join on to it (checked : Creatures counts it).
- An interrupt of the raster comes in the first cycle of its line, but line 0's a cycle late (checked).
- A bad line begun late (`$D011` written in the line) moves the picture across, as Mayhem in Monsterland scrolls by, and its first characters are rubbish (checked).
- The VIC sees 16K, chosen by CIA 2. In banks 0 and 2 the character ROM is at `$1000`.

## The CIAs

- A timer's interrupt comes a cycle earlier from an 8521 than a 6526 (checked). So does the serial register's.
- Reading `$DC0D` clears it. On a 6526, reading it in the cycle that timer B's flag comes loses that flag.

## The datasette

It reads waves, and each falling edge sets CIA 1's FLAG. A `.tap` file has each wave's length, as a byte of 8 cycles, or 0 then three bytes of cycles (version 1). The KERNAL's own waves are about 384, 528 and 688 cycles.

## The 1541

| | |
| --- | --- |
| `$0000`-`$07FF` | RAM |
| `$1800` | 6522, the serial bus. Port B : 7 ATN in, 6-5 the unit, 4 ATN acknowledge, 3 CLOCK out, 2 CLOCK in, 1 DATA out, 0 DATA in. CA1 is ATN |
| `$1C00` | 6522, the disk. Port B : 7 sync (0 is yes), 6-5 speed, 4 not write protected, 3 the light, 2 the motor, 1-0 the head's stepper. Port A : the byte. CA1 a byte is ready, which also sets the CPU's V flag |
| `$C000`-`$FFFF` | ROM |

| Tracks | Sectors | Cycles a byte |
| --- | --- | --- |
| 1-17 | 21 | 26 |
| 18-24 | 19 | 28 |
| 25-30 | 18 | 30 |
| 31-35 | 17 | 32 |

## The board

Olimex ESP32-P4-PC : two RISC-V cores at 360MHz, 768K of internal RAM, 32MB of slower PSRAM. The CPU, VIC and CIAs are core 0's, and drawing, the 1541 and sound are core 1's.

- What runs often is in internal RAM (`KEEPINRAM`). The instruction cache is small, so smaller code has been faster.
- The picture is 384 x 240, scaled by 3 to 1152 x 720. At 60Hz the display is 1280 x 720. At 50Hz it is 2112 x 756 with its borders, at 80MHz, which is 19,958us a frame.
