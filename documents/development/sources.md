# Sources

Where the facts in the emulator came from, and what was copied from where. **No code was copied from any source in the first table** : they were read to find out what the machine does, or run to compare with.

| Source | What was taken from it |
| --- | --- |
| VICE 3.11 (`/aux/builds/svn-mirror/vice`) | `x64sc` was run, to compare with, by `tests/timing` and `tests/cartridges`, and with games. Its source was read for facts about cartridges and chips |
| [The MOS 6567/6569 video controller](https://cebix.net/VIC-Article.txt), by Christian Bauer | How the VIC-II works, cycle by cycle |
| [The Future of VSP Scrolling on the C64](https://kodiak64.co.uk/blog/future-of-VSP-scrolling) | Which games scroll by late bad lines |
| The C64 Preservation Project : [V-MAX!](https://c64preservation.com/dp.php?pg=vmax), [RapidLok 6](https://c64preservation.com/RL6Handbook_v130/I_LIST.HTM), [RapidLok 1](https://c64preservation.com/RL1_Notes_v10/RL1_Notes.HTM) | Which protections there are, and games that had them |
| The PLA's published table of 32 modes | `memorytest.c` |

What the ROMs are, and where they are from, is in `../roms.md`. They are not free to publish, and aren't in the repository.

## Code from elsewhere

`plans.md`, "What is reused", has each part that came from another of the owner's projects. These have parts that others wrote :

| | |
| --- | --- |
| `components/c64/src/c64_keyboard.c`, `components/cpu6502` (`m65_execute.h`, `m65_state.c`) | Partly from xemu, by LGB, by way of `commodore-128` and `c65-emulator`. **GPL v2 or later**, so the whole program is GPL |
| `components/vic2` | What it does started from xemu's, the same way, but almost none of the code is left |
| `source/shared/systems/display/src/lt8912b.c`, `esp_lcd_lt8912b.h` | Espressif's HDMI bridge driver, Apache 2.0 |
| `source/shared/systems/common/src/font.c` | The debugger's and menu's font, from the Neo6502 firmware, MIT |
| `source/shared/systems/storage/src/usbkey.c` | By Veselin Sladkov and the owner. It has no licence notice |
| TinyUSB, ESP-IDF, esp_codec_dev | Downloaded when building |

**GPL version 3** (`LICENSE`), with the parts by others in `NOTICE`, as the C128's is and for the same reasons.
