# GitHub, and putting it on the board

**It isn't on GitHub.** The owner hasn't asked for that. There is no workflow yet : `commodore-128/.github/workflows/build.yml` is the one to copy, with `c128` changed to `c64`.

## Before a release

1. On the PC, look at the picture this leaves. It should say 42 :

```
build/c64 -storage disks -headless -speed 0 -frames 400 -type 'print 6*7\n' -screenshot 1.ppm
```

2. Run the tests in `tests.md`. Only what it says may differ.
3. Put it on the board, if the owner says that the board can be used. Then the same, with `control.py` : `reset`, `type`, `shot`, and `cores` for the speed, which should be 50 frames a second. Start a game.

## The board

| | |
| --- | --- |
| `make compile`, in `source/c64` | Build it. The file is `source/c64/build/board/p4/firmware.factory.bin`, for address 0 |
| `make upload` | Build it, and send it |
| `python3 source/scripts/flash.py <file>` | Send a file |

It must be under 2MB, so that the launcher's other systems aren't touched. The SD card isn't touched.

## The Windows version, here

`make windows`, in `source/c64`, makes `build/windows/c64.exe`. It needs `gcc-mingw-w64-x86-64`. Wine runs it.
