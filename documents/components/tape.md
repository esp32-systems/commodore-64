# components/tape : the datasette

| File | |
| --- | --- |
| `tape.c` | A `.tap`, `.t64` or `.prg` as a tape : where it is, its motor and buttons, and when the next wave comes |
| `cbmtape.c` | Reads the KERNAL's own blocks from the waves. It is the Plus/4's, with the C64's lengths |

## Loading quickly

The waves are always read one by one, so every loader works. Two things take out the waiting :

- **The KERNAL's blocks are copied at once.** It is caught where it waits for them. The block is put in memory, and the KERNAL goes on from its last interrupt, so that it adds the block up itself and takes as long as it does. Cyberload counts on that.
- **A program's own loader** waits in a loop, for a timer or for the wave. If a whole turn of that loop has seen nothing new, the tape and CIAs go `ahead` to when something will change. `ahead` is how far they are in front of the rest of the machine, so whatever gives a CIA a time must add it.

"As a real one" does neither.

## A `.t64`

It has only files, with no waves, so they are always copied. Many have the wrong end address, all the same one (`$C3C6`), or one past the next file. The real size is worked out from where the next file starts. One can go under the BASIC ROM. The KERNAL then adds up what it sees there, so the check is made to suit.
