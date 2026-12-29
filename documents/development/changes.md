# Changes

What has changed, newest first.

## Not released yet

The first version. It was made from the Commodore 128 emulator on 29th December 2026. What it has that the C128's C64 mode hadn't then :

- **Tapes** : `.tap` files, wave by wave, and `.t64`. The waiting is taken out of any loader, or they load as a real one does.
- **One item in the menu starts any file.**
- **PAL and NTSC C64s with their own VIC (6569 or 6567) and 6526 CIAs**, or 8521s.
- **More cartridges** : KCS Power, Atomic Power, Epyx FastLoad, and a freeze button for those that have one.
- **The picture is drawn in three buffers in turn**, so one that is late is never seen half drawn, and in about half the time.
- The CIAs' serial register, the scroll register in the middle of a line, late bad lines, the raster's number at the ends of lines, and sprites just before a bad line are as x64sc has them. Creatures showed the last.
- An Action Replay that is told to let go stays as that left it.
- Quick LOAD leaves a file that is loaded over the STOP vector to the KERNAL. F-14 Tomcat's start is one.
- What is read where there is nothing (`$DE00`, or colour RAM's top half) is what the VIC has just fetched, as on a real one. Rock'n Wrestle needs it.
- STA with an index reads the address before it writes, as a 6510 does, so it clears a CIA's flags. Pool Billard needs it.
- Tapes load quickly when their first file has the tape's own interrupt vector in it, and when a title page shows as the end is waited for. Hawkeye needs both.
