# control.py

`source/scripts/control.py` controls the emulator from a PC, while it runs. It is the same for all of these emulators. What is only for this one is in `machine.py`, beside it.

- **The board** is controlled through its USB-C port, the one that it is programmed by. It needs pyserial (`pip install pyserial`). `--port` is for a port that isn't /dev/ttyACM0. The board's log is off while it talks.
- **The PC version** has to have been started with `-control`. Then use `-r`, or `--port tcp:localhost:<port>` for another port.

```
python3 source/scripts/control.py <command> ...         the board
python3 source/scripts/control.py -r <command> ...      the PC version
```

`-h` lists the commands. `-t <seconds>` is how long `run` waits, and `-v` shows what is sent.

Numbers are in hex (`$` or `0x` may go before them, `#` for decimal), but counts of frames and seconds are in decimal.

## Files

| Command | What it does |
| --- | --- |
| `ls [dir]` | list the storage (SD card) |
| `get <file> [local]` | copy a file from the storage |
| `put <local> ... [file\|dir/]` | copy a file to the storage, or several into a directory |
| `rm <file> ...` | delete files, or empty directories |
| `mv <old> <new>` | rename a file |
| `mkdir <dir>` | make a directory |
| `roms [local dir]` | put the ROMs in /systems/roms/commodore-64 (from build/roms/commodore-64) |

## Disks, tapes and cartridges

| Command | What it does |
| --- | --- |
| `tape [name \| -] [play \| stop \| rewind]` | what tape is in and where it is, or change it, or press a button |
| `cart [name \| -]` | what cartridge is in, or change it, and restart |
| `freeze` | press the cartridge's button, if it has one |
| `disk [drive] [name \| -]` | what is in the drives (8 9 10 11), or change it |
| `eject [drive]` | take a disk out |
| `start <file>` | start a file that is on the storage |
| `try <local>` | copy a file from the PC to the storage, and start it |

## The machine

| Command | What it does |
| --- | --- |
| `reset` | turn it off and on |
| `pause` | stop it |
| `resume` | and let it go on |
| `run <frames>` | run that many frames (in decimal), then pause |
| `status` | paused or not, and the frame count |
| `speed [n]` | show or set the speed : 1-16 times, 0 flat out |
| `bench [seconds]` | run flat out for a time (default 10) : its speed |
| `cores [seconds] [speed]` | what each core is doing (default : 10 seconds, real speed) |
| `display [seconds] [1\|3]` | how drawing keeps up with the display (default : 10 seconds), or change its frame buffers first |
| `turbo [0\|1]` | the 6510 as fast as it will go, or not |
| `sound` | what was played in the last 10ms |
| `network` | its state, and its address |
| `profile [core] [lines]` | where the board's time goes, by function or line, over 2 seconds |

## Memory and registers

| Command | What it does |
| --- | --- |
| `peek [ram] <address> [count]` | show memory, as the CPU sees it ; ram : the RAM, without the ROMs or a cartridge over it |
| `poke [ram] <address> <byte> ...` | change memory |
| `io <address> [value]` | read a chip's register, or write it |
| `regs [reg=value ...]` | show the registers, or change them (A X Y S P PC PORT) |
| `load <local> [address] [go]` | put a program from the PC in memory, and start it there |

## Keys and joysticks

| Command | What it does |
| --- | --- |
| `key <keys> ...` | press keys, one after another. Those joined with + go together (ctrl+shift+a) ; scroll is the debugger's |
| `type <text>` | type it ; \n is RETURN |
| `joy [player] <moves> ...` | move a joystick : up down left right fire, one after another. Those joined with + go together (left+fire), and left:20 holds it for 20 frames, left:0 until the next |
| `mouse <across> <down> [buttons]` | move the mouse, with buttons down (1 left, 2 right, 4 middle) |
| `nmi` | send the CPU a non maskable interrupt |

## The picture

| Command | What it does |
| --- | --- |
| `shot [local]` | save the display, as a PNG file (default shot.png), or a .ppm |
| `screen` | the text on the screen |

Old words that still work : `cartridge` (cart), `play` (try), `program` (start), `text` (screen).

A script can use it too : `import control`, `link = control.Link("tcp:localhost:6565")`, then `control.Run(link,[ "type","hello\n" ])`.
