# ROMs

The Commodore 64 needs four. None is in the repository, or built in.

## Where they go

**`/systems/roms/commodore-64/` on the SD card**, each as a file of its own, with the name it has below.

- If any is missing, or is the wrong size, the display lists it. It starts by itself when they are all there.
- **On the PC** the "SD card" is the `-storage` directory, so it is `systems/roms/commodore-64/` in that. If they aren't there, `roms/commodore-64/`, beside the program, is looked in. In the repository that is `build/roms/commodore-64/`.

## What is needed

| File | Bytes | What it is | SHA-256 |
| --- | --- | --- | --- |
| `basic-901226-01.bin` | 8192 | BASIC V2 | `89878cea0a268734696de11c4bae593eaaa506465d2029d619c0e0cbccdfa62d` |
| `kernal-901227-03.bin` | 8192 | The KERNAL, the last version | `83c60d47047d7beab8e5b7bf6f67f80daa088b7a6a27de0d7e016f6484042721` |
| `chargen-901225-01.bin` | 4096 | Characters | `fd0d53b8480e86163ac98998976c72cc58d5dd8eb824ed7b829774e74213b420` |
| `dos1541-325302-01+901229-05.bin` | 16384 | The 1541's DOS | `d1d45afb46fd4e2b48d93ca367b889d75654a3b7acf73044e51f6d880c09369e` |

`python3 source/scripts/control.py roms` sends them from the PC to a board that is running, even one that is waiting for them.

The sums were worked out on 29th December 2026 from the files that are used here. They weren't compared with a new download. The names are VICE's. Other names have to be changed to these.

Loading quickly from disk and tape counts on this KERNAL. With another, everything loads as slowly as a real one.

## Getting them

There is no project of the C64's own that gives them away.

- **Your own C64 and 1541** : read from the chips.
- **C64 Forever**, sold by Cloanto, https://www.c64forever.com/. It hasn't been tried here : its files may have other names or be other versions, so compare the sums.
- **VICE**, https://vice-emu.sourceforge.io/, has them in its `data` directory (`C64` and `DRIVES`), which is where these came from. It is a well known emulator, not a pirate site, but nothing was found saying that Commodore's owners allow it.

To copy them from VICE's `data` directory, checking each one :

```
python3 source/scripts/getroms.py /path/to/vice/data
```

## May they be published?

No. They are Commodore's and Microsoft's.
