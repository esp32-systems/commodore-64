// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      main.c
//      Purpose :   The sanity check : how fast are the 6510 in the C64's memory ?
//      Date :      24th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************

#include <string.h>
#include "c64.h"
#include "c64_memory.h"

extern const uint8_t loops[],dormann[];
extern const uint32_t loops_size,dormann_size;

static uint8_t _ReadChip(uint16_t a,int left) { return 0xFF; }
static void _WriteChip(uint16_t a,uint8_t d,int left) { }
static int64_t _Now(int left) { return 0; }
static void _Motor(bool on,int left) { }
static const C64CHIPS chips = { _ReadChip,_WriteChip,NULL,_Now,_Motor };

static const struct { const char *name;uint16_t start; } programs[] = {
    { "ordinary",0x2000 },{ "changing banks",0x2400 },{ "8K of ROM",0x2800 } };

/**
 * @brief      Everything as it was, for the next program.
 */
static void _Start(void) {
    MEMReset();
    for (int i = 2;i < 0x10000;i++) c64Memory.ram[i] = (i * 7 + (i >> 8)) & 0x7F;
    memcpy(c64Memory.ram + 0x2000,loops,loops_size);
    static const uint8_t block[] = { 0xA5,0x30,0x65,0x31,0x85,0x32,0xBD,0x00,0x60,0xE8,0x9D,0x00,0x61,0xD0,0x00,0x4A }; // (BNE to the next)
    for (int i = 0;i < 0x2000;i += 16) memcpy(c64Memory.basic + i,block,16);
    memcpy(c64Memory.basic + 0x1FF0,"\x4C\x00\xA0",3);
    MEMPoke(0,7);MEMPoke(1,4);                                                      // All RAM
    memset(&cpu6510,0,sizeof(cpu6510));cpu6510.s = 0xFF;cpu6510.p = M65_P_I;
}

static uint32_t _Sum(void) {
    uint32_t sum = 0;
    for (int i = 2;i < 0x10000;i++) sum = sum * 31 + c64Memory.ram[i];
    return sum;
}

/**
 * @brief      Dormann's test : it stays at $3469 if everything passed.
 */
static void _Dormann(void) {
    _Start();
    memcpy(c64Memory.ram,dormann,0xFF00);memcpy(c64Memory.ram + 0xFF05,dormann + 0xFF05,0xFB);
    cpu6510.pc = 0x400;
    uint64_t start = COMClockMicroseconds();
    int last = -1;
    while (last != cpu6510.pc) { last = cpu6510.pc;CPUExecute6510(1000000);if (cpu6510.pc == last) break; }
    const uint32_t us = COMClockMicroseconds() - start;
    LOG("SANITY Dormann : %s at $%04X, %u.%uMHz",cpu6510.pc == 0x3469 ? "passed" : "FAILED",cpu6510.pc,
                (unsigned)(cpu6510.totalCycles / us),(unsigned)(cpu6510.totalCycles * 10 / us % 10));
}

/**
 * @brief      Run a program for some millions of cycles, stopped every so many.
 */
static void _Time(int n,int stop) {
    const int total = 12 * 1000 * 1000;
    _Start();
    cpu6510.pc = programs[n].start;
    uint64_t start = COMClockMicroseconds();
    int left = total;
    while (left > 0) left -= CPUExecute6510(stop + ((left < 0) ? left : 0));
    const uint32_t us = COMClockMicroseconds() - start;
    LOG("SANITY 6510 %-16s stopped each %5d : %3u.%uMHz, 1MHz is %2u%% of core 0  (%08X)",programs[n].name,stop,
                (unsigned)((uint64_t)total / us),(unsigned)((uint64_t)total * 10 / us % 10),(unsigned)((uint64_t)us * 100 / total),
                (unsigned)(stop > 1000 ? 0 : _Sum()));
}

int MAINPROGRAM(void) {
    DSPInitialise();
    if (!MEMInitialise(&chips)) { LOG("SANITY not enough memory");return 1; }
    while (COMAppRunning()) {
        _Dormann();
        for (int n = 0;n < 3;n++) { _Time(n,100000);_Time(n,126); }
        LOG("SANITY end");
        for (int i = 0;i < 100 && COMAppRunning();i++) COMUpdate();
        #ifdef RUNTIME
        return 0;
        #endif
    }
    return 0;
}
