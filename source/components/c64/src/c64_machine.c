// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      c64_machine.c
//      Purpose :   The C64's chips, and a frame of it.
//      Date :      29th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      From the Commodore 128 emulator's c128_machine.c, without its Z80, 8568, MMU and 2MHz.
//
//      clock is in cycles of the 1MHz clock. The CPU does rate cycles in each of those : 1, or more in turbo. It runs up to the next time something else could happen, and a chip it then uses is told
//      the time to the cycle.
//

#include <string.h>
#include "common_module.h"
#include "c64_machine.h"
#include "cia_module.h"
#include "vic_module.h"
#include "drives_module.h"
#include "drive1541_module.h"
#include "sid_module.h"
#include "sound_module.h"
#ifdef CPU_DEBUGGER
#include "cpu_debugger.h"
#endif

#define FETCH_AT        (17)                                                        // Cycles in a line
#define FETCHED_AT      (57)
#define BAD_AT          (14)                                                        // A bad line stops the CPU
#define SPRITE_FOR      (5)
#define SPRITE_AT(s)    (57 + c64Timing.sprites + (s) * 2)                         // Each sprite does, for 5 cycles
#define LOOK_AT         (49)                                                        // More than an instruction before that
#define INSTRUCTION     (8)                                                         // The most cycles in one
#define SPRITES_AT      (58)

#define TURBO_LEAST     (4)                                                         // CPU cycles in each of the 1MHz clock
#define TURBO_MOST      (64)

static int64_t clock = 0,lineStart = 0;
static int rate = 1,over = 0;                                                       // over : CPU cycles done past clock
static int turboRate = TURBO_LEAST;                                                 // What there is time for
static bool turbo = false;
static int budget = 0;                                                              // Of this run of the 6510
static bool running = false;
static int irqs = 0;

#define IRQ_VIC         (1)
#define IRQ_CIA         (2)

//
//      The VIC stops the CPU, for a bad line or sprites, at the first cycle that reads, but it can go on
//      writing. So one instruction at a time is run near a stop, and when each of its cycles is is worked out.
//
typedef struct { int64_t from,to; } STOP;
#define STOPS           (12)
static STOP stops[STOPS];
static int stopCount = 0;
static bool stepping = false;
static int64_t cycleAt[16];                                                         // This instruction's cycles

int64_t C64Clock(void) { return clock; }

/**
 * @return     The cycles the CPU does, in each of the 1MHz clock.
 */
static inline __attribute__((always_inline)) int _Rate(void) { return (turbo && !D41IsBusy()) ? turboRate : 1; }

/**
 * @brief      Turbo : only the CPU is faster, and it has all the time there is. Everything else is as it was.
 */
void C64SetTurbo(bool on) { turbo = on; }
bool C64GetTurbo(void) { return turbo; }
bool KEEPINRAM(C64IsTurbo)(void) { return turbo && !D41IsBusy(); }

/**
 * @brief      After a frame : change turbo's speed for what is left of the time.
 *
 * @param[in]  taken  Microseconds the frame took, and
 * @param[in]  most   what it can take
 */
void C64AdjustTurbo(int taken,int most) {
    if (!C64IsTurbo() || taken <= 0) return;
    int better = turboRate * most / taken;
    if (better > turboRate + 1) better = turboRate + 1;                             // Slowly up, but straight down.
    turboRate = (better < TURBO_LEAST) ? TURBO_LEAST : (better > TURBO_MOST) ? TURBO_MOST : better;
}

/**
 * @brief      Have the CPU stop after this instruction, as what it was going to run up to has changed.
 */
static void KEEPINRAM(_Stop)(void) {
    if (!running) return;
    M65Stop(&cpu6510);
}

/**
 * @return     The time, when an instruction uses a chip.
 */
static inline __attribute__((always_inline)) int64_t _Now(int left) {
    if (!running) return clock;
    if (stepping) return cycleAt[(budget - left - 1) & 15];
    const int done = over + budget - left - 1;
    return clock + ((rate == 1) ? done : done / rate);
}

// *******************************************************************************************
//
//                                  What the chips are joined to
//
// *******************************************************************************************

static void KEEPINRAM(_IRQ)(int which,bool on) {
    irqs = on ? irqs | which : irqs & ~which;
    M65SetIRQ(&cpu6510,irqs != 0);
    if (!running) cpu6510.lines &= ~M65_LINE_NEW;                                   // (It has been long enough already.)
}
static bool lineStarting = false;
void KEEPINRAM(VICSetInterrupt)(bool on) { if (!(on && lineStarting)) _IRQ(IRQ_VIC,on); }
static bool between = false;                                                        // Instructions : cpu6510.last can be used

static void KEEPINRAM(_Interrupt1)(bool on,bool early) {
    if (on && between && cpu6510.last == M65_LAST_CLI) early = false;
    const bool was = (cpu6510.lines & M65_LINE_IRQ) != 0;
    _IRQ(IRQ_CIA,on);
    if (on && !was) { if (early) cpu6510.lines &= ~M65_LINE_NEW; else cpu6510.lines |= M65_LINE_NEW; }
    if (!on && early && was && running) cpu6510.lines |= M65_LINE_LATE;
}
static void _Interrupt2(bool on,bool early) {
    if (!on) return;
    const uint8_t lines = cpu6510.lines;
    M65NMI(&cpu6510);
    const int last = between ? cpu6510.last : 0;
    if ((lines & (M65_LINE_IRQ|M65_LINE_NEW)) == M65_LINE_IRQ && (!(cpu6510.p & M65_P_I) || (lines & M65_LINE_SEI))) {
        cpu6510.lines &= ~M65_LINE_NEW;return;                                      // An IRQ is about to begin : it takes that over.
    }
    if (!early || last == M65_LAST_NMI) return;
    cpu6510.lines &= ~M65_LINE_NEW;
    if (last == M65_LAST_VECTOR) {                                                  // It takes over what an IRQ or BRK began.
        cpu6510.lines &= ~M65_LINE_NMI;
        cpu6510.pc = MEMPeek(0xFFFA) | (MEMPeek(0xFFFB) << 8);
    }
}
void C64PressNMI(void) { M65NMI(&cpu6510); }

/**
 * @brief      What the VIC sees, after CIA 2's port or the cartridge has changed. It sees the characters at $1000 in
 *             banks 0 and 2, whatever the 6510's port has.
 */
static void _Changed(void) {
    const int bank = ~CIAOutA(&cia2) & 3;
    const bool ultimax = c64Cartridge.game && !c64Cartridge.exrom;
    vic.memory = c64Memory.ram + bank * 0x4000;
    vic.characters = ((bank & 1) || ultimax) ? NULL : c64Memory.characters;
    vic.cartridge = ultimax ? c64Cartridge.high + 0x1000 : NULL;
    vic.colour = c64Memory.colour;
    _Stop();
}

static uint8_t _KeysA(void) { return KEYReadA(CIAOutA(&cia1),CIAOutB(&cia1)); }
static uint8_t _KeysB(void) { return KEYReadB(CIAOutA(&cia1),CIAOutB(&cia1)); }

static int64_t keysTime = 0;                                                        // When CIA 1 is being used
static void _KeysChanged(void) { VICLightPen(!(_KeysB() & 0x10),(int)(keysTime - lineStart)); } // (The two are joined.)

/**
 * @brief      The serial bus : bits 6 and 7 are the clock and data lines, which bits 4 and 5 pull low.
 */
static int64_t accessTime = 0;                                                      // When the 6510 is using it

static uint8_t KEEPINRAM(_SerialA)(void) {
    const uint8_t out = CIAOutA(&cia2);
    if (D41Exists()) {
        const uint8_t low = D41GetBus(accessTime);
        return (out & 0x3F) | ((low & D41_CLOCK) ? 0 : 0x40) | ((low & D41_DATA) ? 0 : 0x80);
    }
    return (out & 0x3F) | ((out & 0x10) ? 0 : 0x40) | ((out & 0x20) ? 0 : 0x80);
}
static uint8_t _UserB(void) { return CIAOutB(&cia2); }

static void KEEPINRAM(_PortChanged)(void) {
    const uint8_t out = CIAOutA(&cia2);                                             // (An input floats high, which pulls its line low :
                                                                                    // some loaders use only $DD02.)
    D41SetBus(((out & 8) ? D41_ATN : 0) | ((out & 0x10) ? D41_CLOCK : 0) | ((out & 0x20) ? D41_DATA : 0),accessTime);
    _Changed();
}

/**
 * @brief      The KERNAL's serial routines, caught : they leave the lines let go.
 */
static bool _Trapped(void) {
    if (!DRVTrap()) return false;
    cia2.portA &= ~0x38;
    return true;
}

// *******************************************************************************************
//
//                                          The 1541
//
// *******************************************************************************************

static const uint8_t *rom1541;
static bool real1541 = true;

//
//      LOAD from the 1541. The drive has found the file and opened it, and sent its address, all as a real one does.
//      Then the rest is copied from the image, and the KERNAL closes the file. So the drive is left as it would be, for a
//      loader that comes next. It isn't for a directory, VERIFY, or a G64.
//
#define MOST_SECTORS    (802)
#define C64_K_LOAD_LOOP   (0xF4F3)                                                    // In the KERNAL : LOAD's, once it has the address,
#define C64_K_LOAD_DONE   (C64_K_LOAD_LOOP + 0x35)                                      // and after it
#define C64_K_JAM         (0x02)

static int loading1541 = C64_LOAD_QUICK;
void C64Set1541Loading(int how) { loading1541 = how; }
int C64Get1541Loading(void) { return loading1541; }

static bool _QuickLoad(void) {
    uint8_t data[256];
    int track,sector;
    if (MEMPeek(0x93) != 0 || (MEMPeek(0xBA) & 0x1F) != 8 || MEMPeek(MEMPeek(0xBB) | (MEMPeek(0xBC) << 8)) == '$') return false;
    if (!D41FileStart(&track,&sector) || !D41ReadSector(track,sector,data)) return false;
    const bool own = MEMPeek(0xAE) == data[2] && MEMPeek(0xAF) == data[3];                // Its own address, or the one asked for
    if (!own && (MEMPeek(0xAE) != MEMPeek(0xC3) || MEMPeek(0xAF) != MEMPeek(0xC4))) return false;
    if (data[0] == 0 && data[1] < 4) return false;
    uint8_t next[256];                                                              // Is all of it there ? Nothing is changed if not
    int t = data[0],s = data[1],count = 1;
    while (t != 0) {
        if (++count > MOST_SECTORS || !D41ReadSector(t,s,next)) return false;
        t = next[0];s = next[1];
    }
    for (int from = 4;;from = 2) {
        const int last = (data[0] == 0) ? data[1] : 255;
        for (int i = from;i <= last;i++) {
            MEMStore(MEMPeek(0xAE) | (MEMPeek(0xAF) << 8),data[i]);                       // (As the KERNAL does : it can load over these)
            const uint8_t low = MEMPeek(0xAE) + 1;
            MEMPoke(0xAE,low);
            if (low == 0) MEMPoke(0xAF,MEMPeek(0xAF) + 1);
        }
        if (data[0] == 0) break;
        D41ReadSector(data[0],data[1],data);
    }
    MEMPoke(0x90,MEMPeek(0x90) | 0x40);                                                        // The end of the file
    return true;
}

/**
 * @brief      The CPU has jammed at LOAD's loop.
 */
static bool _LoadTrapped(void) {
    if (cpu6510.pc != C64_K_LOAD_LOOP || MEMPeek(cpu6510.pc) != C64_K_JAM) return false;
    cpu6510.jammed = false;
    if (loading1541 != C64_LOAD_REAL && _QuickLoad()) { cpu6510.pc = C64_K_LOAD_DONE;return true; }
    cpu6510.a = 0xFD;cpu6510.pc += 2;                                                   // LDA #$FD, which was there
    cpu6510.p = (cpu6510.p & ~M65_P_Z) | M65_P_N;
    return true;
}

/**
 * @brief      Have it jam there, if there is a 1541, and it is the KERNAL that this knows.
 */
static void _CatchLoad(bool on) {
    uint8_t *const p = &c64Memory.kernal[C64_K_LOAD_LOOP - 0xE000];
    if (p[1] == 0xFD && p[2] == 0x25 && p[3] == 0x90) p[0] = on ? C64_K_JAM : 0xA9;
}

/**
 * @brief      There is a 1541 if there is a disk image for one in drive 8. If not, the KERNAL's routines are caught, and
 *             drives 8 to 11 are DRVTrap()'s.
 */
static void _Look1541(void) {
    const char *disk = DRVWhere(0);
    const bool wanted = real1541 && disk[0] != '\0' && disk[strlen(disk) - 1] != '/' && DRVIs1541Disk(0);
    if (wanted && !D41Exists()) { if (D41Insert(disk) && !D41Create(rom1541,clock)) LOG("There is no memory for a 1541"); }
    if (!wanted) D41Destroy();
    DRVPatch(!D41Exists());
    _CatchLoad(D41Exists());
}

void C64DiskChanged(void) {
    if (D41Exists() && DRVIs1541Disk(0)) { D41Insert(DRVWhere(0));return; }
    _Look1541();
}

void C64SetReal1541(bool on) { real1541 = on;_Look1541(); }
bool C64GetReal1541(void) { return real1541; }

// *******************************************************************************************
//
//                                      $D000 to $DFFF
//
// *******************************************************************************************

#define RASTER_AT       (3)                                                         // When in a line, as it is counted here, the VIC's
                                                                                    // line number changes, and its interrupt comes

/**
 * @brief      Read the VIC. An instruction can go past the end of a line before the next is started, and what it reads
 *             there is the next line's number : Mayhem in Monsterland times its scrolling by that.
 */
static uint8_t KEEPINRAM(_ReadVIC)(uint16_t a,int left) {
    const int reg = a & 0x3F;
    if (reg != 0x11 && reg != 0x12) return VICRead(a);
    const int at = (int)(_Now(left) - lineStart) - RASTER_AT,line = vic.raster,last = c64Timing.lines - 1;
    if (at >= C64_LINE + (line == last)) vic.raster = (line == last) ? 0 : line + 1; // (Line 0's number is a cycle late.)
    else if (at == 0 && line == 0) vic.raster = last;
    const uint8_t d = VICRead(a);
    vic.raster = line;
    return d;
}

static uint8_t KEEPINRAM(_ReadChip)(uint16_t a,int left) {
    switch ((a >> 8) & 15) {
        case 0: case 1: case 2: case 3:
            return _ReadVIC(a,left);
        case 8: case 9: case 10: case 11:
            return c64Memory.colour[a & 0x3FF] | 0xF0;
        case 12:    return CIARead(&cia1,a,_Now(left));
        case 13:    accessTime = _Now(left);return CIARead(&cia2,a,accessTime);
        case 14: case 15:
            if (c64Cartridge.present) { const int d = CARRead(a);if (d >= 0) return d; }
            break;
        default:                                                                    // The SID is all of $D400 to $D7FF.
            if ((a & 0x1F) == 0x19 || (a & 0x1F) == 0x1A) return KEYReadPaddle((a & 0x1F) - 0x19,CIAOutA(&cia1) >> 6);
    }
    const int other = SIDReadAt(a,_Now(left));                                      // (Or another, at $DE00 or $DF00)
    return (other < 0) ? 0xFF : other;
}

static void _Scrolled(int64_t now);

static void KEEPINRAM(_WriteChip)(uint16_t a,uint8_t d,int left) {
    switch ((a >> 8) & 15) {
        case 0: case 1: case 2: case 3:
            if ((a & 0x3F) == 0x11) vic.bus = MEMPeek(cpu6510.pc);
            VICWrite(a,d,_Now(left) - lineStart);
            if ((a & 0x3F) < MEM_CHIP_CODE) MEMSetChipCode(a & 0x3F,d);
            if ((a & 0x3F) == 0x11) _Scrolled(_Now(left));
            break;
        case 14: case 15:
            if (c64Cartridge.present && CARWrite(a,d)) break;
            // Fall through
            __attribute__((fallthrough));
        case 4: case 5: case 6: case 7:
            SIDWriteAt(a,d,_Now(left));break;
        case 8: case 9: case 10: case 11:
            c64Memory.colour[a & 0x3FF] = d & 15;break;
        case 12:    keysTime = _Now(left);CIAWrite(&cia1,a,d,keysTime);_Stop();break;
        case 13:    accessTime = _Now(left);CIAWrite(&cia2,a,d,accessTime);_Stop();break;
    }
}

uint8_t C64ReadIO(uint16_t a) { return _ReadChip(a,0); }
void C64WriteIO(uint16_t a,uint8_t d) { _WriteChip(a,d,0); }

static const C64CHIPS chips = { _ReadChip,_WriteChip,_Changed,_Now };

// *******************************************************************************************
//
//                                          Running
//
// *******************************************************************************************

/**
 * @brief      Add a stop, in order. Those that touch become one.
 */
static void KEEPINRAM(_AddStop)(int64_t from,int64_t to) {
    int at = stopCount;
    while (at > 0 && stops[at - 1].from > from) at--;
    if (at > 0 && stops[at - 1].to >= from) { if (stops[at - 1].to < to) stops[at - 1].to = to; }
    else {
        if (stopCount == STOPS) return;
        memmove(stops + at + 1,stops + at,(stopCount - at) * sizeof(STOP));
        stops[at] = (STOP){ from,to };stopCount++;at++;
    }
    while (at < stopCount && stops[at].from <= stops[at - 1].to) {
        if (stops[at].to > stops[at - 1].to) stops[at - 1].to = stops[at].to;
        stopCount--;memmove(stops + at,stops + at + 1,(stopCount - at) * sizeof(STOP));
    }
}

/**
 * @return     A bit for each cycle in which an instruction writes. 7 cycles for an interrupt.
 */
static uint32_t _Writing(uint8_t op) {
    const int last = m65Cycles[op] - 1,row = op >> 5,column = op & 0x1F;
    if (op == 0x20) return 0x18;                                                    // JSR
    if (op == 0x00) return 0x1C;                                                    // BRK
    if (op == 0x08 || op == 0x48) return 4;                                         // PHP, PHA
    if (row == 4) {                                                                 // STA and so on
        const int c = op & 15;
        return (c == 1 || c == 3 || (c >= 4 && c <= 7) || c >= 12 || op == 0x99 || op == 0x9B) ? 1 << last : 0;
    }
    if (row == 5) return 0;
    if ((column & 7) == 6 || (column & 7) == 7 || column == 3 || column == 0x13 || column == 0x1B) return 3 << (last - 1);
    return 0;                                                                       // (INC and so on write twice.)
}

/**
 * @brief      Work out when each cycle of the next instruction is.
 */
#define VECTOR_SOONER   (2)                                                         // An IRQ's vector is chosen this much sooner

static void _Cycles(void) {
    const bool interrupt = (cpu6510.lines & M65_LINE_NMI) || ((cpu6510.lines & M65_LINE_IRQ) && !(cpu6510.p & M65_P_I));
    uint32_t writes = (interrupt && !(cpu6510.lines & M65_LINE_NEW)) ? 0x1C : _Writing(MEMPeek(cpu6510.pc));
    int64_t t = clock;
    for (int i = 0;i < 16;i++,t++,writes >>= 1) {
        for (int s = 0;s < stopCount && !(writes & 1);s++) if (t >= stops[s].from && t < stops[s].to) t = stops[s].to;
        cycleAt[i] = t;
    }
}

/**
 * @brief      Run the CPU up to a time. It can go a few cycles past it.
 */
static void KEEPINRAM(_RunTo)(int64_t to) {
    while (clock < to) {
        while (stopCount != 0 && stops[0].to <= clock) { stopCount--;memmove(stops,stops + 1,stopCount * sizeof(STOP)); }
        int64_t next = CIANext();
        if (next <= clock) { CIARun(clock);continue; }
        if (next > to) next = to;
        if (stopCount != 0 && next > stops[0].from - INSTRUCTION) {
            if (rate != 1) {                                                        // (Not so exact, in turbo.)
                if (clock >= stops[0].from) { clock = stops[0].to;over = 0;continue; }
                if (next > stops[0].from) next = stops[0].from;
            } else if (clock <= stops[0].from - INSTRUCTION) next = stops[0].from - INSTRUCTION + 1;
            else { stepping = true;next = clock + 1;_Cycles(); }
        }
        budget = (int)(next - clock) * rate - over;
        running = true;
        #ifdef CPU_DEBUGGER
        const int used = DBGExecute(budget);
        #else
        const int used = CPUExecute6510(budget);
        #endif
        running = false;
        if (__builtin_expect(cpu6510.jammed,0) && !_LoadTrapped()) _Trapped();                         // (The KERNAL wants a drive.)
        C64GetStatistics()->cycles += used;
        const int total = over + used;
        if (stepping) { stepping = false;if (used > 0) clock = cycleAt[(used - 1) & 15] + 1; }
        else if (rate == 1) { clock += total; } else { clock += total / rate;over = total % rate; }
        const int now = _Rate();
        if (now != rate) { rate = now;over = 0; }
        static const uint8_t sooner[8] = { 0,1,VECTOR_SOONER,0,0 };                 // (By M65_LAST_xx)
        between = used > 0;
        CIARunAfter(clock,between ? sooner[cpu6510.last & 7] : 0);
        between = false;
    }
}

/**
 * @brief      The stops in a line, once they are known. An instruction can go on from one line to the next, so if
 *             the last sprites are just before a bad line, that and the next sprites are added too.
 */
static bool badAdded[2],spritesAdded[2];                                            // This line's, and the next's

static void KEEPINRAM(_AddBad)(int next,int64_t from) {
    const int64_t start = lineStart + next * C64_LINE;
    if (!badAdded[next]) _AddStop((from > start + BAD_AT) ? from : start + BAD_AT,start + FETCHED_AT);
    badAdded[next] = true;
}

static void KEEPINRAM(_AddSprites)(int line) {
    if (spritesAdded[0]) return;
    spritesAdded[0] = true;
    const uint8_t on = VICSpritesNext();
    if (on == 0) return;
    const bool goesOn = (on & 0xE0) && VICIsBad(line + 1);
    for (int next = 0;next <= (goesOn ? 1 : 0);next++) {
        for (int s = 0;s < 8;s++) {
            const int64_t at = lineStart + next * C64_LINE + SPRITE_AT(s);
            if (on & (1 << s)) _AddStop(at,at + SPRITE_FOR);
        }
        if (goesOn && next == 0) _AddBad(1,0);
    }
    spritesAdded[1] = goesOn;
}

/**
 * @brief      This line (0) or the next (1) isn't a bad one now. Its stop may have been joined to those of the sprites
 *             before and after it, so only its own cycles are taken out.
 */
static void _NotBad(int next) {
    const int64_t from = lineStart + next * C64_LINE + BAD_AT,to = lineStart + next * C64_LINE + FETCHED_AT;
    STOP left[STOPS * 2];
    int n = 0;
    for (int i = 0;i < stopCount;i++) {
        const STOP p = stops[i];
        if (p.to <= from || p.from >= to) { left[n++] = p;continue; }
        if (p.from < from) left[n++] = (STOP){ p.from,from };
        if (p.to > to) left[n++] = (STOP){ to,p.to };
    }
    if (n > STOPS) n = STOPS;
    memcpy(stops,left,n * sizeof(STOP));
    stopCount = n;badAdded[next] = false;
}

/**
 * @brief      $D011 has been written : this may be a bad line after all, from now, or not be one.
 */
static void _Scrolled(int64_t now) {
    if (!running) return;
    if (VICIsBad(vic.raster) && now < lineStart + FETCHED_AT - 1) {
        if (!badAdded[0]) { _AddBad(0,now + 1);_AddSprites(vic.raster); }
    } else if (badAdded[0] && now < lineStart + BAD_AT) _NotBad(0);
    if (badAdded[1] && !VICIsBad(vic.raster + 1)) _NotBad(1);                       // (Added early, because of sprites.)
    _Stop();
}

/**
 * @return     Cycles since this frame began, for the debugger.
 */
static int64_t frameStart = 0;
int C64FrameCycle(void) { return (int)(clock - frameStart); }

//
//      A PAL machine's 6569 and an NTSC one's 6567R8. What the program does at the start tells it which it is in, so
//      changing it waits for a reset.
//
static const C64TIMING timings[2] = { { 985248,63,312,0 },{ 1022727,65,263,1 } };
C64TIMING c64Timing = { 985248,63,312,0 };
static int hertz = 50;

void C64SetHertz(int n) { hertz = (n == 60) ? 60 : 50; }
int C64GetHertz(void) { return hertz; }

/**
 * @brief      Run a frame.
 *
 * @param[in]  draw  Show it
 */
void KEEPINRAM(C64RunFrame)(bool draw) {
    static bool wasRestore = false;
    KEYUpdate();
    keysTime = clock;_KeysChanged();
    if (KEYRestore() && !wasRestore) C64PressNMI();
    wasRestore = KEYRestore();
    VIDStartFrame(draw);
    frameStart = lineStart;
    for (int line = 0;line < C64_LINES;line++) {
        lineStarting = true;VICStartLine(line);lineStarting = false;
        if (vic.interrupt && !(irqs & IRQ_VIC)) {                                   // An instruction that ends sooner than 2 cycles
            _RunTo(lineStart + RASTER_AT + 2);                                      // from then doesn't see it.
            if (vic.interrupt) {
                _IRQ(IRQ_VIC,true);
                const bool branch = cpu6510.last == M65_LAST_BRANCH && clock == lineStart + RASTER_AT + 2;
                if (cpu6510.last == M65_LAST_CLI || branch) cpu6510.lines |= M65_LINE_NEW;
            }
        }
        badAdded[0] = badAdded[1];spritesAdded[0] = spritesAdded[1];
        badAdded[1] = spritesAdded[1] = false;
        if (C64IsTurbo()) { stopCount = 0;badAdded[0] = spritesAdded[0] = true; }  // Then nothing is stolen.
        if (VICIsBad(line)) { _AddBad(0,0);_AddSprites(line); }
        _RunTo(lineStart + FETCH_AT);
        VICFetch();
        _RunTo(lineStart + LOOK_AT);
        _AddSprites(line);
        _RunTo(lineStart + SPRITES_AT + c64Timing.sprites);
        VICEndLine();
        _RunTo(lineStart + C64_LINE);
        VIDEndLine(line);
        D41Advance(clock);MEMPortTime(clock);
        lineStart += C64_LINE;
    }
    CIAFrame(&cia1);CIAFrame(&cia2);
    D41Update();
    SIDAdvance(clock);
    VIDEndFrame();
}

void C64Reset(void) {
    irqs = 0;over = 0;
    D41Destroy();                                                                   // (Before the clock it follows changes)
    if (C64_LINES != timings[hertz == 60].lines) { c64Timing = timings[hertz == 60];VIDRedraw(); }
    D41SetClock(C64_CLOCK);SIDSetClock(C64_CLOCK);
    SIDReset(clock);
    CIAReset(&cia1);CIAReset(&cia2);
    vic.cycles = C64_LINE;vic.lines = C64_LINES;vic.ends = SPRITES_AT + c64Timing.sprites;
    VICReset();
    CARReset();MEMReset();
    for (int i = 0;i < MEM_CHIP_CODE;i++) MEMSetChipCode(i,0);
    DRVReset();accessTime = clock;_Look1541();
    CPUReset6510();
    #ifdef CPU_DEBUGGER
    DBGAfterReset();
    #endif
}

/**
 * @brief      Make the machine. Its RAM has to be 64K of internal memory in one piece, so this is done before the network
 *             and USB have had time to break that up.
 */
bool C64Initialise(void) {
    cia1.inA = _KeysA;cia1.inB = _KeysB;cia1.changed = _KeysChanged;cia1.setInterrupt = _Interrupt1;
    cia2.inA = _SerialA;cia2.inB = _UserB;cia2.changed = _PortChanged;cia2.setInterrupt = _Interrupt2;
    if (!MEMInitialise(&chips) || !VIDInitialise()) return false;
    for (int a = 0;a < 0x10000;a++) c64Memory.ram[a] = (a & 64) ? 0xFF : 0;         // As it is when it is turned on
    return true;
}

/**
 * @brief      Give it its ROMs.
 *
 * @param[in]  roms  They are in C64ROM's order. All are copied but the 1541's, which has to stay
 */
void C64SetROMs(const ROMFILE *roms) {
    memcpy(c64Memory.basic,roms[ROM_BASIC].data,0x2000);memcpy(c64Memory.kernal,roms[ROM_KERNAL].data,0x2000);
    memcpy(c64Memory.characters,roms[ROM_CHARACTERS].data,0x1000);
    rom1541 = roms[ROM_1541].data;
}
