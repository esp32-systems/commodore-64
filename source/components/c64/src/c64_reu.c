// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      c64_reu.c
//      Purpose :   The RAM Expansion Unit : a 1700, 1764 or 1750, or a bigger one.
//      Date :      31st December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      Its registers are at $DF00, again every 32 bytes. It copies between its memory and the C64's, a byte in each
//      cycle, with the 6510 stopped. c64_machine.c has the clock, and calls REUCycle() for each cycle that it gets.
//
//      Its chip counts 19 bits of its address, so it goes round in 512K. Those with more than that have the bank's other
//      bits kept outside it, which never count.
//
//      What it does is as VICE says that real ones do : the registers that load each other, and how a comparison ends.
//

#include <stdlib.h>
#include <string.h>
#include "common_module.h"
#include "c64_machine.h"
#ifndef RUNTIME
#include "esp_heap_caps.h"
#endif

#define STATUS_INTERRUPT    (0x80)
#define STATUS_ENDED        (0x40)
#define STATUS_DIFFERENT    (0x20)
#define STATUS_BIG_CHIPS    (0x10)                                                  // All but a 1700

#define COMMAND_EXECUTE     (0x80)
#define COMMAND_LOAD        (0x20)                                                  // The registers go back to what they were
#define COMMAND_NOW         (0x10)                                                  // Not when $FF00 is written

#define FIXED_C64           (0x80)
#define FIXED_REU           (0x40)

#define ROUND               (0x80000)                                               // Its chip's address
#define SMALLEST            (128)                                                   // K
#define BIGGEST             (16384)

enum { TO_REU,FROM_REU,SWAP,COMPARE };

typedef struct {
    uint16_t c64,reu,length;
    uint8_t bank;
} ADDRESSES;

bool reuPresent = false,reuActive = false;

static int wanted = 0,size = 0;                                                     // K : from the next reset, and now
static uint8_t *memory = NULL;
static uint32_t bytes,mask,round_;                                                  // Its size, what its address goes round in, and its chip's

static uint8_t status,command,interrupts,control;
static ADDRESSES now,last;                                                          // The registers, and what was last written to them

static uint16_t c64;                                                                // While it is copying
static uint32_t reu;
static int left;
static bool second;                                                                 // Of a swap's two cycles
static bool differed;                                                               // This is the cycle after a comparison failed
static uint8_t done,held,latch;                                                     // The status to be, a swap's byte, what was last on its bus

/**
 * @return     true if there can be one of this many K
 */
static bool _IsSize(int k) { return k == 0 || (k >= SMALLEST && k <= BIGGEST && (k & (k - 1)) == 0); }

void REUSetSize(int k) { if (_IsSize(k)) wanted = k; }
int REUGetSize(void) { return wanted; }

/**
 * @brief      The C64 is turned on. Its memory is given back if there isn't to be one.
 */
void REUReset(void) {
    if (size != wanted) {
        free(memory);memory = NULL;size = wanted;
        if (size != 0) {
            #ifdef RUNTIME
            memory = malloc(size * 1024);
            #else
            memory = heap_caps_malloc(size * 1024,MALLOC_CAP_SPIRAM);
            #endif
            if (memory == NULL) { LOG("There isn't the memory for a %dK REU",size);size = wanted = 0; }
        }
    }
    reuPresent = size != 0;reuActive = false;
    MEMWatchFF00(false);
    if (!reuPresent) return;
    bytes = size * 1024;
    memset(memory,0,bytes);
    round_ = (size == SMALLEST) ? bytes : ROUND;                                    // (A 1700 goes round in its own 128K.)
    mask = ((bytes > round_) ? bytes : round_) - 1;                                 // (What it goes round in, for the memory itself)
    status = (size == SMALLEST) ? 0 : STATUS_BIG_CHIPS;
    command = COMMAND_NOW;interrupts = 0x1F;control = 0x3F;latch = 0xFF;
    memset(&now,0,sizeof(now));now.length = 0xFFFF;last = now;
}

// *******************************************************************************************
//
//                                      The registers
//
// *******************************************************************************************

/**
 * @brief      It makes an interrupt, if what has happened is one of those that are to.
 */
static void _Interrupt(void) {
    if (!(interrupts & 0x80) || !(interrupts & status & (STATUS_ENDED | STATUS_DIFFERENT))) return;
    status |= STATUS_INTERRUPT;REUInterrupt(true);
}

uint8_t KEEPINRAM(REURead)(uint16_t a) {
    if (reuActive) return 0;                                                        // (It can't see itself.)
    switch (a & 0x1F) {
        case 0: { const uint8_t d = status;status &= STATUS_BIG_CHIPS;REUInterrupt(false);return d; }
        case 1:     return command;
        case 2:     return now.c64 & 0xFF;
        case 3:     return now.c64 >> 8;
        case 4:     return now.reu & 0xFF;
        case 5:     return now.reu >> 8;
        case 6:     return now.bank | 0xF8;                                         // (Whatever its size)
        case 7:     return now.length & 0xFF;
        case 8:     return now.length >> 8;
        case 9:     return interrupts;
        case 10:    return control;
    }
    return 0xFF;
}

static void _Start(void) {
    c64 = now.c64;reu = now.reu | (now.bank << 16);left = (now.length == 0) ? 0x10000 : now.length;
    second = differed = false;done = 0;
    MEMWatchFF00(false);
    reuActive = true;
    REUStarted();
}

/**
 * @brief      Half of a 16 bit register is written. The other half goes back to what was last written to it.
 */
static void KEEPINRAM(_SetHalf)(uint16_t *n,uint16_t *was,bool high,uint8_t d) {
    *n = *was = high ? (*was & 0x00FF) | (d << 8) : (*was & 0xFF00) | d;
}

void KEEPINRAM(REUWrite)(uint16_t a,uint8_t d) {
    if (reuActive) return;
    switch (a & 0x1F) {
        case 1:
            command = d;
            if ((d & COMMAND_EXECUTE) && (d & COMMAND_NOW)) _Start();
            else if (d & COMMAND_EXECUTE) MEMWatchFF00(true);                       // (It stays so, if this is written again.)
            break;
        case 2: case 3:     _SetHalf(&now.c64,&last.c64,a & 1,d);break;
        case 4: case 5:     _SetHalf(&now.reu,&last.reu,a & 1,d);break;
        case 6:             now.bank = last.bank = (bytes > ROUND) ? d : d & 7;break;
        case 7: case 8:     _SetHalf(&now.length,&last.length,!(a & 1),d);break;
        case 9:             interrupts = d | 0x1F;_Interrupt();break;
        case 10:            control = d | 0x3F;break;
    }
}

/**
 * @brief      $FF00 has been written, and it was waiting for that.
 */
void REUWritten(void) { if (reuPresent && !reuActive) _Start(); }

// *******************************************************************************************
//
//                                          Copying
//
// *******************************************************************************************

static inline uint8_t _Get(void) {
    const uint32_t a = reu & mask;
    if (a < bytes) latch = memory[a];                                               // (A 1764 has nothing in its top half.)
    return latch;
}
static inline void _Put(uint8_t d) {
    const uint32_t a = reu & mask;
    latch = d;
    if (a < bytes) memory[a] = d;
}

static inline void _Next(void) {
    if (!(control & FIXED_C64)) c64++;
    if (!(control & FIXED_REU)) {
        const uint32_t next = (reu & (ROUND - 1)) + 1;
        reu = (reu & ~(ROUND - 1)) | ((next == round_ || next == ROUND) ? 0 : next);
    }
    if (--left == 0) done |= STATUS_ENDED;
}

/**
 * @brief      Do a cycle. If it is the last, REUFinish() has to be called once its time has gone.
 *
 * @param[out] wrote  It wrote to the C64's memory, which can be done as the VIC takes the bus
 *
 * @return     false if that was the last
 */
bool KEEPINRAM(REUCycle)(bool *wrote) {
    *wrote = false;
    switch (command & 3) {
        case TO_REU:
            _Put(MEMReadDMA(c64));_Next();
            break;
        case FROM_REU:
            *wrote = true;MEMWriteDMA(c64,_Get());_Next();
            break;
        case SWAP:
            if (!second) { held = MEMReadDMA(c64);second = true;break; }
            *wrote = true;second = false;
            MEMWriteDMA(c64,_Get());_Put(held);_Next();
            break;
        case COMPARE:
            if (differed) {                                                         // It takes another cycle to stop, unless that was
                if (left == 1 && MEMReadDMA(c64) == _Get()) done |= STATUS_ENDED;   // the end. It has looked at the next byte by then.
                return false;
            }
            {
                const bool same = MEMReadDMA(c64) == _Get();
                _Next();
                if (same) break;
                done |= STATUS_DIFFERENT;differed = true;
            }
            break;
    }
    return left != 0;
}

void REUFinish(void) {
    if ((command & 3) == FROM_REU) _Get();                                          // It has fetched the next one too.
    reuActive = false;
    command = (command & ~COMMAND_EXECUTE) | COMMAND_NOW;
    if (command & COMMAND_LOAD) now = last;
    else {
        now.c64 = c64;now.reu = reu;now.bank = (reu >> 16) & ((bytes > ROUND) ? mask >> 16 : 7);
        now.length = (left == 0) ? 1 : left;
    }
    status |= done;_Interrupt();
}
