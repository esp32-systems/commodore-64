# components/drives and drive1541 : the disks

`drives` catches the KERNAL's eight serial routines. Each begins with an instruction that stops the CPU, and `DRVTrap` does its work. Units 8 to 11 can be a D64, D71, D81 or a directory. `DRVPatch` puts the routines back while there is a real 1541.

`drive1541` is a whole 1541 : 6502, two 6522s, 2K, its ROM, and a disk of real GCR. It is there while drive 8 has a D64 or G64, unless the menu says "Fast, not a 1541".

It usually runs on core 1, 64 cycles at a time, and never goes past the C64's time. When the C64's program reads the serial bus, core 0 doesn't wait for core 1 : it runs the 1541 itself up to that moment, under a lock. What each side puts on the bus goes across with its time. So they see each other to the cycle. It sleeps when nothing has used it for 2 seconds.

`disk1541.c` changes a D64 to GCR and back. Where each byte and sync comes is found once a track. A written disk is saved a second later.

**Quick LOAD** : the 1541 opens the file, then the KERNAL's loop that gets the bytes is caught, and the rest is copied from the D64. A G64 has no such short cut.
