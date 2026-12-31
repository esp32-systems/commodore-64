# What it has that a stock C64 doesn't

Compared with a C64 as it was sold, with a 1541 and a datasette. What it lacks, or does differently without meaning to, is in `limits.md`. How to use these is in `usage.md`.

| | Stock | Here |
| --- | --- | --- |
| Which C64 | Made as PAL or NTSC, with one kind of SID and CIA | **All of those are chosen in the menu** |
| Starting a game | Typed, and different for each kind | **One item in the menu starts any file** |
| The 6510 | 1MHz | **Turbo** too, for BASIC and slow games. Only the CPU is faster |
| Everything | As it is | Several times the speed, or flat out |
| Disks | One 1541, and more were bought | **Four drives**, 8 to 11, always there. A disk is a file on the SD card, or a directory |
| LOAD from a disk | About 400 bytes a second | **At once**, from a D64, with the 1541 still a real one for games' own loaders |
| Tapes | Minutes | **A tape's waiting is taken out**, whatever its loader. What is on the screen while it loads is still seen |
| Cartridges | Pushed in with the power off | A file, from the menu |
| More memory | An REU, bought separately, up to 512K | **An REU of up to 16MB**, from the menu |
| The display | A television | HDMI, 50Hz or 60Hz |
| Joysticks | Two ports, and moving the plug | **USB gamepads**, with the port chosen in the menu, or both ports from one. The PC keyboard's keypad is a joystick |
| The mouse | A 1351 | Any USB mouse is one |
| For writing programs | | **A debugger**, and `control.py`, which works it from a PC |

None of it is noticed by a program unless it is used, but for two things. **LOAD is quick** : a program that times it, or looks for its fault, may see that the KERNAL differs where it is caught. Choose "As a real one" for tapes or the 1541. **Turbo** upsets a program that times itself by counting instructions.
