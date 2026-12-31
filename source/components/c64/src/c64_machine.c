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
#include <stdlib.h>
#include "common_module.h"
#include "c64_machine.h"
#include "cia_module.h"
#include "tape_module.h"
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
#define IRQ_REU         (4)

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
static inline __attribute__((always_inline)) int _Rate(void) { return (turbo && !D41IsBusy() && !TAPTurning()) ? turboRate : 1; }

/**
 * @brief      Turbo : only the CPU is faster, and it has all the time there is. Everything else is as it was.
 */
void C64SetTurbo(bool on) { turbo = on; }
bool C64GetTurbo(void) { return turbo; }
bool KEEPINRAM(C64IsTurbo)(void) { return turbo && !D41IsBusy() && !TAPTurning(); }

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
//                                  Loading, quicker than a C64 does
//
// *******************************************************************************************
//
//      A program with its own tape loader waits for each fall of the FLAG line, and has a CIA's timer say how long
//      it was. Most of its time goes on waiting. So if it is seen to be in a loop that only waits, the tape and the CIAs
//      go on without the rest of the machine : by a whole number of times round that loop, to just before the
//      next wave or timer. Then the loader sees what it always would, to the cycle, whichever loader it is.
//      ahead is how far on they are. Only they have that added to the time.
//
//      A loop only waits if it gets back to where it was with every register as it was, and all its instructions are
//      in waits[] below. It has to look at the FLAG line itself, or have it make an interrupt. If the wave has come since
//      it looked, it is about to see that, so nothing can be passed over.
//
static int64_t ahead = 0,motorTime = 0;
static int loading1541 = C64_LOAD_FLAT_OUT;

int64_t TAPTime(void) { return ((motorTime > clock) ? motorTime : clock) + ahead; } // (In an instruction, clock is where it began.)
void TAPButtonChanged(void) { MEMButton(TAPPlayPressed()); }

static int tapeReads = 0,serialReads = 0;                                           // In this frame

/**
 * @brief      The waves that have come by now.
 */
static void KEEPINRAM(_TapeTo)(int64_t now) {
    while (TAPNext() <= now + ahead) { const int64_t at = TAPNext();TAPStep();CIAPinFell(&cia1,at); }
}

#define MOST_LOOP       (10)                                                        // Instructions
#define MARGIN          (12)                                                        // Cycles left before what happens next
#define TRY_AGAIN       (20)                                                        // After something that isn't a loop

#define LONGEST_WAVE    (2000)                                                      // In a gap longer than this, the raster goes on

static struct { bool on;uint16_t pc;uint8_t a,x,y,s,p;int cycles,count;bool looks,looks2,hasTimer; } watch;
static int64_t watchFrom = 0;

/**
 * @brief      Is the next instruction one that only looks ? Those are the immediate, page 0 and absolute loads,
 *             comparisons and logic, those with only registers (but not INX and so on), branches, and JMP.
 */
static bool KEEPINRAM(_OnlyLooks)(void) {
    static const uint32_t waits[8] = {                                              // A bit for each instruction
        0x01012620,0x01013630,0x00013620,0x00010400,0x01010400,0x01017775,0x00013231,0x00011411
    };
    const uint16_t pc = cpu6510.pc;
    const uint8_t op = MEMPeek(pc);
    if (!(waits[op >> 5] & (1UL << (op & 31)))) return false;
    if ((op & 0x0F) < 0x0C || op == 0x4C) return true;
    const uint16_t a = MEMPeek(pc + 1) | (MEMPeek(pc + 2) << 8);
    if (a < 0xD000 || a >= 0xE000) return true;
    if (a == 0xDC0D) { watch.looks = true;return true; }
    if (a == 0xDD0D) { watch.looks2 = true;return true; }
    if ((a & 0xFE00) == 0xDC00 && (a & 15) >= 4 && (a & 15) < 12) return false;     // A timer, or a clock
    if (a < 0xD800) watch.hasTimer = true;                                          // The raster, or a voice : it doesn't go on.
    return true;
}

/**
 * @return     true if the next instruction is to be done by itself, to see if it is part of such a loop
 */
static bool KEEPINRAM(_Watch)(void) {
    if (!TAPGetQuick() || clock < watchFrom || rate != 1) return false;
    if (!watch.on) {
        watch.on = true;watch.pc = cpu6510.pc;watch.a = cpu6510.a;watch.x = cpu6510.x;watch.y = cpu6510.y;
        watch.s = cpu6510.s;watch.p = cpu6510.p;watch.cycles = watch.count = 0;watch.looks = watch.looks2 = watch.hasTimer = false;
    }
    const bool interrupt = (cpu6510.lines & M65_LINE_NMI) || ((cpu6510.lines & M65_LINE_IRQ) && !(cpu6510.p & M65_P_I));
    if (interrupt || cpu6510.jammed || watch.count == MOST_LOOP || !_OnlyLooks()) { watch.on = false;watchFrom = clock + TRY_AGAIN;return false; }
    return true;
}

/**
 * @brief      It has been done. If it is back where it began, go on to the next thing that happens.
 */
static void KEEPINRAM(_Watched)(int cycles) {
    watch.cycles += cycles;watch.count++;
    if (cpu6510.pc != watch.pc || cpu6510.a != watch.a || cpu6510.x != watch.x || cpu6510.y != watch.y ||
        cpu6510.s != watch.s || cpu6510.p != watch.p) return;
    watch.on = false;
    const bool interrupts = (cia1.mask & 0x10) && !(cpu6510.p & M65_P_I);
    if (!(watch.looks && !watch.hasTimer) && !interrupts) { watchFrom = clock + TRY_AGAIN;return; }
    if ((watch.looks && (cia1.flags & 0x1F)) || (watch.looks2 && (cia2.flags & 0x1F))) return; // It has yet to see what has just come.
    int64_t next = CIANextAny();
    if (TAPNext() < next) next = TAPNext();
    const int64_t left = next - ahead - clock - MARGIN;
    if (watch.hasTimer && left > LONGEST_WAVE) { watchFrom = clock + TRY_AGAIN;return; } // (Hawkeye counts what comes in a frame)
    if (left > watch.cycles) ahead += left / watch.cycles * watch.cycles; else watchFrom = clock + MARGIN;
}

//
//      What the SID has been told, to know if anything is playing. A loader that plays music is left at its own speed.
//
static uint8_t heard[32];
static int volumes = 0;                                                             // Written in this frame : samples
static int quietFor = 0,serialFor = 0,tapeFor = 0;                                  // Frames

static void _Heard(int reg,uint8_t d) { heard[reg] = d;if (reg == 0x18) volumes++; }

static bool _IsPlaying(void) {
    if (volumes > 4) return true;
    if ((heard[0x18] & 15) == 0) return false;
    for (int v = 0;v < 21;v += 7) if ((heard[v + 4] & 1) && (heard[v + 4] & 0xF0) && !(heard[v + 4] & 8) && (heard[v] | heard[v + 1])) return true;
    return false;
}

#define ENOUGH_READS    (20)                                                        // In a frame, for it to be loading
#define SOON            (15)                                                        // Frames that a pause in it can last

static void _LoadingFrame(void) {
    serialFor = (serialReads >= ENOUGH_READS) ? SOON : (serialFor > 0) ? serialFor - 1 : 0;
    tapeFor = (tapeReads >= ENOUGH_READS) ? SOON : (tapeFor > 0) ? tapeFor - 1 : 0;
    quietFor = _IsPlaying() ? 0 : quietFor + 1;
    serialReads = tapeReads = volumes = 0;
}

/**
 * @return     true if it should be flat out, as a program is waiting for a disk or a tape
 */
bool C64IsLoading(void) {
    if (TAPTurning() && TAPGetQuick() && tapeFor > 0) return true;
    return loading1541 == C64_LOAD_FLAT_OUT && D41IsBusy() && serialFor > 0 && quietFor > SOON;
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

void C64Set1541Loading(int how) { loading1541 = how; }
int C64Get1541Loading(void) { return loading1541; }

//
//      The KERNAL calls STOP for each byte. A program that starts itself by being loaded over its vector is given the rest of
//      the file that way, and can send it somewhere else : F-14 Tomcat does. That has to be the KERNAL's own loading.
//      If the vector still leads into the KERNAL, only the key has been turned off, as many do (Turrican), and it needn't be.
//
#define STOP_VECTOR     (0x328)
#define KERNAL_ROM      (0xE000)

static bool _ChangesStop(const uint8_t *data,int start) {
    uint8_t sector[256],vector[2] = { MEMPeek(STOP_VECTOR),MEMPeek(STOP_VECTOR + 1) };
    memcpy(sector,data,sizeof(sector));
    for (int from = 4;start <= STOP_VECTOR + 1;from = 2) {
        const int last = (sector[0] == 0) ? sector[1] : 255;
        for (int i = from;i <= last;i++,start++) if (start == STOP_VECTOR || start == STOP_VECTOR + 1) vector[start - STOP_VECTOR] = sector[i];
        if (sector[0] == 0) break;
        D41ReadSector(sector[0],sector[1],sector);
    }
    return (vector[0] | (vector[1] << 8)) < KERNAL_ROM;
}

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
    if (_ChangesStop(data,MEMPeek(0xAE) | (MEMPeek(0xAF) << 8))) return false;
    for (int from = 4;;from = 2) {
        const int last = (data[0] == 0) ? data[1] : 255;
        for (int i = from;i <= last;i++) {
            MEMStore(MEMPeek(0xAE) | (MEMPeek(0xAF) << 8),data[i]);                 // (As the KERNAL does : it can load over these)
            const uint8_t low = MEMPeek(0xAE) + 1;
            MEMPoke(0xAE,low);
            if (low == 0) MEMPoke(0xAF,MEMPeek(0xAF) + 1);
        }
        if (data[0] == 0) break;
        D41ReadSector(data[0],data[1],data);
    }
    MEMPoke(0x90,MEMPeek(0x90) | 0x40);                                             // The end of the file
    return true;
}

//
//      LOAD from a tape. The KERNAL gets ready to read a block, and turns the motor on. Instead of its waiting for
//      that and then for the waves, the block is copied, and the KERNAL goes on in the interrupt that would have read the
//      last one. There it adds up the block itself, which has to take as long as it does : Cyberload's block has a new
//      interrupt's address in it, and a timer runs out while it is being added up.
//
//      What the KERNAL keeps in page 0 is left as it would be, with how much longer than usual it found the waves ($B0),
//      as some loaders use that. PLAY is pressed when it looks at the button, and it doesn't stop to show what it has FOUND.
//
#define C64_K_TAPE_WAIT   (0xF8B3)                                                    // The motor is on. It waits a third of a second,
#define C64_K_TAPE_LOOP   (0xF8BE)                                                    // then waits here, and interrupts read it.
#define C64_K_TAPE_ENDED  (0xFB6B)                                                    // It has all been read : add it up, and RTI
#define C64_K_TAPE_DONE   (0xFC93)                                                    // Puts the interrupts and screen back
#define C64_K_TAPE_IRQ    (0xF92C)                                                    // The interrupt that reads (not the ones that write)
#define C64_K_BUTTON      (0xF82E)                                                    // Is PLAY pressed ?
#define C64_K_FOUND       (0xE4E0)                                                    // FOUND was shown : wait for a key, or 8 seconds
#define C64_K_RTS         (0xE4EB)
#define MOST_BLOCK        (0x10000)

static bool _QuickTape(void) {
    const uint8_t *z = c64Memory.ram;
    if ((z[0x314] | (z[0x315] << 8)) != C64_K_TAPE_IRQ) return false;
    const int start = z[0xC1] | (z[0xC2] << 8),size = (z[0xAE] | (z[0xAF] << 8)) - start;
    if (size <= 0) return false;
    if (TAPHasWaves() && start <= 0x315 && start + size > 0x314) return false;      // It has the tape's own interrupt in it : Hawkeye.
    uint8_t *data = malloc(MOST_BLOCK);                                             // (External memory, on the board)
    if (data == NULL) return false;
    const bool ok = TAPReadBlock(data,MOST_BLOCK,size) != 0;
    if (ok) {
        bool same = true;
        int check = 0;
        for (int i = 0;i < size;i++) {
            check ^= data[i];
            if (z[0x93] == 0 && !TAPHasWaves()) MEMPoke(start + i,data[i]);         // (A .t64 is copied, so chips aren't in its way.)
            else if (z[0x93] == 0) MEMStore(start + i,data[i]); else same = same && MEMPeek(start + i) == data[i];
        }
        if (!same) MEMPoke(0x90,z[0x90] | 0x10);
        if (!TAPHasWaves()) {                                                       // A .t64's can go under the BASIC ROM, and the
            check = 0;                                                              // KERNAL will add up what it sees there.
            if (start + size > 0xD000 && start + size < 0xFFFE) {                   // Not the chips, as they don't stay the same :
                MEMPoke(0xC1,0xFE);MEMPoke(0xC2,0xFF);check = MEMPeek(0xFFFE);      // it is only given the last byte but one.
            } else for (int i = 0;i < size;i++) check ^= MEMPeek(start + i);
        }
        MEMPoke(0xAC,z[0xAE]);MEMPoke(0xAD,z[0xAF]);                                // It has looked at all of it,
        MEMPoke(0xBD,check);MEMPoke(0xBF,check);                    // and the last byte was the check, which was right.
        MEMPoke(0xD7,__builtin_parity(check) ^ 1);MEMPoke(0xB4,0x81);MEMPoke(0x2A3,0x90);
        MEMPoke(0xBE,0);MEMPoke(0xA7,0);MEMPoke(0xAA,0x80);
        const int both = TAPShortWave() * 19 / 8 / 4;                               // A short wave and a medium, as it times them
        MEMPoke(0xB0,(both - 218) / 5);MEMPoke(0x92,0);
    }
    free(data);
    return ok;
}

static void _SetA(uint8_t a) {
    cpu6510.a = a;cpu6510.p = (cpu6510.p & ~(M65_P_Z | M65_P_N)) | (a & M65_P_N) | (a == 0 ? M65_P_Z : 0);
}

/**
 * @brief      The CPU has jammed where LOAD is caught.
 */
static bool _LoadTrapped(void) {
    const uint16_t pc = cpu6510.pc;
    if (pc < 0xE000 || MEMPeekCode(pc) != C64_K_JAM) return false;
    switch (pc) {
        case C64_K_LOAD_LOOP:
            if (loading1541 != C64_LOAD_REAL && _QuickLoad()) cpu6510.pc = C64_K_LOAD_DONE;
            else { _SetA(0xFD);cpu6510.pc += 2; }                                   // LDA #$FD, which was there
            break;
        case C64_K_BUTTON:                                                          // LDA #$10
            if (!TAPPlayPressed()) TAPPlay(true);
            _SetA(0x10);cpu6510.pc += 2;break;
        case C64_K_TAPE_WAIT:                                                       // LDX #$FF
            if (_QuickTape()) {
                static const uint8_t stack[] = { C64_K_TAPE_LOOP >> 8,C64_K_TAPE_LOOP & 0xFF,0x23,0xFF,0xFF,0xFF,
                                                 (C64_K_TAPE_ENDED - 1) >> 8,(C64_K_TAPE_ENDED - 1) & 0xFF };
                for (unsigned i = 0;i < sizeof(stack);i++) c64Memory.ram[0x100 + cpu6510.s--] = stack[i];
                cpu6510.p |= M65_P_I;cpu6510.pc = C64_K_TAPE_DONE;                  // As if in the last interrupt, which calls that
            } else { const uint8_t a = cpu6510.a;_SetA(0xFF);cpu6510.a = a;cpu6510.x = 0xFF;cpu6510.pc += 2; }
            break;
        case C64_K_FOUND:                                                           // ADC #$02
            cpu6510.pc = C64_K_RTS;
            break;
        default:
            return false;
    }
    cpu6510.jammed = false;
    return true;
}

/**
 * @brief      Have it jam in one place in the KERNAL, if it is the KERNAL that this knows.
 */
static void _Catch(uint16_t at,uint8_t first,uint8_t second,uint8_t third,bool on) {
    uint8_t *const p = &c64Memory.kernal[at - 0xE000];
    if (p[1] == second && p[2] == third && (p[0] == first || p[0] == C64_K_JAM)) p[0] = on ? C64_K_JAM : first;
}
static void _CatchLoad(bool on) { _Catch(C64_K_LOAD_LOOP,0xA9,0xFD,0x25,on); }

/**
 * @brief      A tape has been put in or taken out, or how they load has changed.
 */
void C64TapeChanged(void) {
    const bool present = TAPWhere()[0] != '\0',quick = present && (TAPGetQuick() || !TAPHasWaves()); // (A .t64 has no waves.)
    _Catch(C64_K_BUTTON,0xA9,0x10,0x24,present);
    _Catch(C64_K_TAPE_WAIT,0xA2,0xFF,0xA0,quick);
    _Catch(C64_K_FOUND,0x69,0x02,0xA4,quick);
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
    if (at < 0 && reuActive) vic.raster = (line == 0) ? last : line - 1;            // (The 6510 can't read it so soon.)
    else if (at >= C64_LINE + (line == last)) vic.raster = (line == last) ? 0 : line + 1; // (Line 0's number is a cycle late.)
    else if (at == 0 && line == 0) vic.raster = last;
    const uint8_t d = VICRead(a);
    vic.raster = line;
    return d;
}

static uint8_t KEEPINRAM(_Bus)(int left) { return VICBus((int)(_Now(left) - lineStart)); }

static uint8_t KEEPINRAM(_ReadChip)(uint16_t a,int left) {
    switch ((a >> 8) & 15) {
        case 0: case 1: case 2: case 3:
            return _ReadVIC(a,left);
        case 8: case 9: case 10: case 11:
            return c64Memory.colour[a & 0x3FF] | (_Bus(left) & 0xF0);
        case 12:
            if ((a & 15) == 13) { tapeReads++;_TapeTo(_Now(left)); }
            return CIARead(&cia1,a,_Now(left) + ahead);
        case 13:
            if ((a & 15) == 0) serialReads++;
            accessTime = _Now(left);return CIARead(&cia2,a,accessTime + ahead);
        case 14: case 15:
            if (c64Cartridge.present) { const int d = CARRead(a);if (d >= 0) return d; }
            if (reuPresent && a >= 0xDF00) return REURead(a);
            break;
        default:                                                                    // The SID is all of $D400 to $D7FF.
            if ((a & 0x1F) == 0x19 || (a & 0x1F) == 0x1A) return KEYReadPaddle((a & 0x1F) - 0x19,CIAOutA(&cia1) >> 6);
    }
    const int other = SIDReadAt(a,_Now(left));                                      // (Or another, at $DE00 or $DF00)
    return (other < 0) ? _Bus(left) : other;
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
            if (reuPresent && a >= 0xDF00) { REUWrite(a,d);break; }
            // Fall through
            __attribute__((fallthrough));
        case 4: case 5: case 6: case 7:
            _Heard(a & 0x1F,d);
            SIDWriteAt(a,d,_Now(left));break;
        case 8: case 9: case 10: case 11:
            c64Memory.colour[a & 0x3FF] = d & 15;break;
        case 12:    keysTime = _Now(left);CIAWrite(&cia1,a,d,keysTime + ahead);_Stop();break;
        case 13:    accessTime = _Now(left);CIAWrite(&cia2,a,d,accessTime + ahead);_Stop();break;
    }
}

uint8_t C64ReadIO(uint16_t a) { return _ReadChip(a,0); }
void C64WriteIO(uint16_t a,uint8_t d) { _WriteChip(a,d,0); }

static void _Motor(bool on,int left) { motorTime = _Now(left);TAPMotor(on);_Stop(); }

static const C64CHIPS chips = { _ReadChip,_WriteChip,_Changed,_Now,_Motor,REUWritten };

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

//
//      The REU has the bus. The 6510 is stopped as it is about to read its next instruction, so what that will be is
//      already decided : an interrupt that comes from here on is taken after it.
//
//      When the VIC wants the bus, the REU loses it at once if it is reading, and after another cycle if it is writing. If its
//      last write was then, it takes a cycle more to let go.
//
static uint8_t linesBefore;                                                         // The 6510's
static bool begun;
static int late;                                                                    // Writes since the VIC wanted it
static int64_t spriteLate = 0;                                                      // It wants it a cycle late when sprite 0 begins (a 6569)

void REUStarted(void) { begun = false;_Stop(); }
void REUInterrupt(bool on) { if (on != ((irqs & IRQ_REU) != 0)) _IRQ(IRQ_REU,on); }

static inline int64_t _Until(void) {                                                // When the VIC has done with it. 0 if it hasn't it
    for (int s = 0;s < stopCount && stops[s].from <= clock;s++) if (stops[s].to > clock) return (clock == spriteLate) ? 0 : stops[s].to;
    return 0;
}
static inline bool _Wait(void) { const int64_t to = _Until();if (to != 0) clock = to;return to != 0; }

/**
 * @brief      It has just written in the cycle before this, when the VIC wants the bus. The 6510 still gets this one.
 */
static void _LetGo(void) { for (int s = 0;s < stopCount;s++) if (stops[s].from == clock) stops[s].from++; }

static void KEEPINRAM(_Copy)(int64_t to) {
    if (!begun) {
        begun = true;late = 0;over = 0;linesBefore = cpu6510.lines;
        if (spriteLate == clock) spriteLate = 0;                                    // (It has to be copying already to use that.)
        if (_Wait()) return;
    }
    while (clock < to) {
        bool wrote,waited = false;
        const bool more = REUCycle(&wrote);
        clock++;
        if (!wrote) _Wait();
        else if (_Until() == 0) late = 0;
        else if (++late > 1) { waited = _Wait();late = 0; }
        if (more) continue;
        if (waited) { clock++;_Wait(); }
        else if (wrote && late == 1) _LetGo();
        REUFinish();
        const uint8_t came = cpu6510.lines & ~linesBefore & (M65_LINE_IRQ | M65_LINE_NMI);
        if (came || (linesBefore & M65_LINE_NEW)) cpu6510.lines |= M65_LINE_NEW;
        return;
    }
}

/**
 * @brief      Run the CPU up to a time. It can go a few cycles past it.
 */
static void KEEPINRAM(_RunTo)(int64_t to) {
    while (clock < to) {
        while (stopCount != 0 && stops[0].to <= clock) { stopCount--;memmove(stops,stops + 1,stopCount * sizeof(STOP)); }
        int64_t next = CIANext();
        if (next != CIA_NEVER) next -= ahead;
        if (next <= clock) { CIARun(clock + ahead);continue; }
        const bool turning = TAPTurning();
        if (turning) {
            const int64_t falls = TAPNext() - ahead;
            if (falls <= clock) { _TapeTo(clock);continue; }
            if (falls + CIAInterruptDelay() < next) next = falls + CIAInterruptDelay();
        }
        if (__builtin_expect(reuActive,0)) { _Copy((next < to) ? next : to);continue; }
        const bool watching = turning && _Watch();
        if (watching && next > clock + 1) next = clock + 1;                         // An instruction at a time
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
        if (watching) _Watched(used);
        C64GetStatistics()->cycles += used;
        const int total = over + used;
        if (stepping) { stepping = false;if (used > 0) clock = cycleAt[(used - 1) & 15] + 1; }
        else if (rate == 1) { clock += total; } else { clock += total / rate;over = total % rate; }
        const int now = _Rate();
        if (now != rate) { rate = now;over = 0; }
        static const uint8_t sooner[8] = { 0,1,VECTOR_SOONER,0,0 };                 // (By M65_LAST_xx)
        between = used > 0;
        if (turning) _TapeTo(clock);
        CIARunAfter(clock + ahead,between ? sooner[cpu6510.last & 7] : 0);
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
    uint8_t on = VICSpritesNext(false);
    if (on == 0) return;
    if (reuPresent && c64Timing.sprites == 0 && VICSprite0Begins()) spriteLate = lineStart + SPRITE_AT(0);
    const bool goesOn = (on & 0xE0) && VICIsBad(line + 1);
    for (int next = 0;next <= (goesOn ? 1 : 0);next++) {
        for (int s = 0;s < 8;s++) {
            const int64_t at = lineStart + next * C64_LINE + SPRITE_AT(s);
            if (on & (1 << s)) _AddStop(at,at + SPRITE_FOR);
        }
        if (goesOn && next == 0) { _AddBad(1,0);on = VICSpritesNext(true); }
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
    if (!running && !reuActive) return;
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
    PRGUpdate();KEYUpdate();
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
        if (c64Cartridge.slow) CARLine();
        lineStart += C64_LINE;
    }
    CIAFrame(&cia1);CIAFrame(&cia2);
    D41Update();_LoadingFrame();
    SIDAdvance(clock);
    VIDEndFrame();
}

/**
 * @brief      What is in RAM when a C64 is turned on : 4 bytes of $FF and 4 of 0 in turn, the other way up from $8000 to
 *             $BFFF. Real ones differ, by their RAM chips, and some programs use what is there. This is x64sc's, but for
 *             the first 16K : Denniffia's unpacker needs its 0s above $8000, and Up'n Down's cartridge has interrupts
 *             before it sets $0314, so it needs a 0 there. And the last game can't be left in it, as the KERNAL starts
 *             what is at $8000 if it has CBM80 there.
 */
static void _FillRAM(void) {
    for (int a = 0;a < 0x10000;a++) c64Memory.ram[a] = ((((a + 2) >> 2) & 1) == ((a >> 14) == 2)) ? 0xFF : 0;
}

/**
 * @brief      Turn it off and on.
 */
void C64Reset(void) {
    _FillRAM();
    irqs = 0;over = 0;
    D41Destroy();                                                                   // (Before the clock it follows changes)
    if (C64_LINES != timings[hertz == 60].lines) { c64Timing = timings[hertz == 60];VIDRedraw(); }
    D41SetClock(C64_CLOCK);SIDSetClock(C64_CLOCK);
    SIDReset(clock);
    PRGCancel();TAPReset(C64_CLOCK);motorTime = clock;
    CIAReset(&cia1);CIAReset(&cia2);
    vic.cycles = C64_LINE;vic.lines = C64_LINES;vic.ends = SPRITES_AT + c64Timing.sprites;
    VICReset();
    CARReset();REUReset();MEMReset();
    for (int i = 0;i < MEM_CHIP_CODE;i++) MEMSetChipCode(i,0);
    DRVReset();accessTime = clock;_Look1541();C64TapeChanged();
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
    return true;
}

/**
 * @brief      Give it its ROMs.
 *
 * @param[in]  roms  They are in C64ROM's order. All are copied but the 1541's, which has to stay
 */
void C64SetROMs(const ROMFILE *roms) {
    memcpy(c64Memory.basic,roms[ROM_BASIC].data,0x2000);memcpy(c64Memory.kernal,roms[ROM_KERNAL].data,0x2000);
    memcpy(c64Memory.kernalData,c64Memory.kernal,0x2000);
    memcpy(c64Memory.characters,roms[ROM_CHARACTERS].data,0x1000);
    rom1541 = roms[ROM_1541].data;
}
