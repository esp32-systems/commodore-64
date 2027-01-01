# The rest

- What all the emulators share (the display, USB, storage, network and so on) is a submodule, `source/shared`, from https://github.com/esp32-systems/components. Clone with `--recurse-submodules`, or the build fetches it. A part in `source/components` is used before one that is there.
- `cia` is the 6526, or 8521, two in the computer. `via` is the 6522, two in the 1541. Timers aren't counted : they have the time they next go past 0.
- `cpu6502` is included by whoever wants a CPU, after macros that say how to read, write and get code. So `c64_memory.c` makes the 6510, and `drive1541.c` the 1541's, each with its own memory built in. It has the undocumented instructions, and can say which cycle each access was in.
- `sid` : writes are put in a queue with their times, on core 0. The sound task on core 1 plays them about 36ms later. Voice 3 is also kept on core 0, so a program that reads it gets the answer at once.
- `display`, `keyboard`, `hid`, `usb`, `storage`, `sound`, `network`, `common` and `control` are shared by all of these emulators, with small changes. `source/runtime` is what stands in for the board on the PC, with SDL3.
- `source/c64/main.c` has the options and the main loop, `input.c` the special keys, joysticks and mouse, `menu.c` the menu, and `settings.c` what is kept.
- `control` answers `scripts/control.py`, by USB or by TCP.
- A new library file goes in both `source/components/CMakeLists.txt` and `source/runtime/CMakeLists.txt`.
