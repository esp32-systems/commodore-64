// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      c64_memory.h
//      Purpose :   The C64's memory : RAM, ROMs, the 6510's port, and the 6510 in it.
//      Date :      29th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************

#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "cpu6502.h"

typedef struct {
    uint8_t *ram;                                                                   // 64K
    uint8_t *basic,*kernal;                                                         // 8K each. This kernal is only for instructions :
    uint8_t *kernalData;                                                            // drives and tapes put $02 in it. What is read is here
    uint8_t *characters;                                                            // 4K
    uint8_t *colour;                                                                // 1K, of 4 bits
    uint8_t portOut,portData,portDirection;                                         // What was last put out, $0001, $0000
    bool button;                                                                    // One is down on the datasette
} C64MEMORY;

extern C64MEMORY c64Memory;

//
//      The cartridge, as the maps need it (c64_cartridge.c).
//
typedef struct {
    bool present;
    bool exrom,game;                                                                // Pulled low
    bool slow;                                                                      // $8000-$9FFF is by CARReadLow()
    int bank;
    const uint8_t *low,*high;                                                       // 8K each
    uint8_t *ram;                                                                   // Instead of low, and it can be written
    bool ramHigh;                                                                   // (Instead of high)
} C64CARTRIDGE;
extern C64CARTRIDGE c64Cartridge;
uint8_t CARReadLow(uint16_t a);
extern M65STATE cpu6510;

//
//      The chips, which the machine gives. left is the cycles left after this instruction (m65_execute.h).
//
typedef struct {
    uint8_t (*read)(uint16_t a,int left);
    void (*write)(uint16_t a,uint8_t d,int left);
    void (*changed)(void);                                                          // The cartridge's lines or bank
    int64_t (*now)(int left);                                                       // The time
    void (*motor)(bool on,int left);                                                // The datasette's
    void (*written)(void);                                                          // $FF00 has been, while MEMWatchFF00() is on
} C64CHIPS;

bool MEMInitialise(const C64CHIPS *chips);                                          // false if there isn't the memory
void MEMReset(void);
void MEMChanged(void);                                                              // The cartridge has : work out the maps again
void MEMWatchFF00(bool on);                                                         // For an REU
uint8_t MEMReadDMA(uint16_t a);                                                     // As the 6510 would, but for its own port
void MEMWriteDMA(uint16_t a,uint8_t d);
void MEMButton(bool on);                                                            // The datasette's PLAY
void MEMPortTime(int64_t now);                                                      // Now and then : the port's top bits fade
uint8_t MEMPort(void);                                                              // What $0001 puts out
uint8_t MEMPeek(uint16_t a);                                                        // As the 6510 sees it, but the RAM under the chips
uint8_t MEMPeekCode(uint16_t a);                                                    // As it gets an instruction there ($02 for the chips)
void MEMPoke(uint16_t a,uint8_t d);                                                 // Always the RAM
#define MEM_CHIP_CODE   (0x11)                                                      // $D000 to $D010, where the sprites are
void MEMSetChipCode(int reg,uint8_t d);                                             // One has been written
void MEMStore(uint16_t a,uint8_t d);                                                // As a 6510 instruction does

void CPUReset6510(void);
int CPUExecute6510(int cycles);
