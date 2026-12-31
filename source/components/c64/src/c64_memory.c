// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      c64_memory.c
//      Purpose :   The C64's memory : RAM, ROMs, the 6510's port, and the 6510 in it.
//      Date :      29th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      From the Commodore 128 emulator's c128_memory.c, without the MMU.
//
//      What is where depends on three bits of the port and two lines of the cartridge, by the PLA. A map has a
//      pointer for each 1K, for reading, writing and code, each to where address 0 would be, so the whole
//      address is added to it. 0 is what has to be looked at closely. There is a map for each of the port's 8
//      values, made when it is first wanted : so a program that changes $0001 all the time only changes a
//      pointer. When the cartridge's lines or bank change, they are all made again.
//
//      Code is always through a pointer, never looked at closely. In the chips' registers it is _FetchChip()'s.
//
//      $0000 and $0001 are the 6510's port. What they read is kept in the RAM there, so reading isn't special.
//      (A real one has RAM there too, that only the VIC sees.)
//

#include <stdlib.h>
#include <string.h>
#include "common_module.h"
#include "c64_memory.h"
#ifndef RUNTIME
#include "esp_heap_caps.h"
#endif

typedef struct {
    bool made;
    uintptr_t read[64],write[64],code[64];
    uintptr_t top;                                                                  // write[63], which is 0 if $FF00 is being watched
} MAP;

#define MAPS            (8)                                                         // LORAM, HIRAM and CHAREN

C64MEMORY c64Memory;
//
//      Instructions in the chips' registers, as Impossible Mission has, or in a cartridge that must know of each
//      read. This is 8K, all $02 (JAM). When the 6510 gets one from here, _FetchChip reads what is there instead.
//
static uint8_t *chipCode;
#define CHIPCODE(a)             ((uintptr_t)chipCode + ((a) & 0x1FFF) - (a))
M65STATE cpu6510;

static MAP *maps,*map;                                                              // map is the one in use
static const C64CHIPS *chips;
static uint8_t *nowhere;                                                            // 1K, for what is written there
static uint8_t *unmapped;                                                           // Where there is nothing
static bool watching = false;                                                       // $FF00
static uint8_t under[2];                                                            // The RAM under the 6510's port

static void *_Allocate(size_t size,bool internal) {
    #ifdef RUNTIME
    void *p = malloc(size);
    #else
    void *p = heap_caps_malloc(size,MALLOC_CAP_8BIT | (internal ? MALLOC_CAP_INTERNAL : MALLOC_CAP_SPIRAM));
    #endif
    #ifndef RUNTIME
    if (p == NULL) LOG("There isn't %d of %s memory : %d is free, %d together",(int)size,internal ? "internal" : "external",
                       (int)heap_caps_get_free_size(MALLOC_CAP_8BIT | (internal ? MALLOC_CAP_INTERNAL : MALLOC_CAP_SPIRAM)),
                       (int)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT | (internal ? MALLOC_CAP_INTERNAL : MALLOC_CAP_SPIRAM)));
    #endif
    if (p != NULL) memset(p,0,size);
    return p;
}

bool MEMInitialise(const C64CHIPS *c) {
    C64MEMORY *m = &c64Memory;
    chips = c;
    bool ok = (maps = _Allocate(sizeof(MAP) * MAPS,true)) != NULL;
    ok &= (m->ram = _Allocate(0x10000,true)) != NULL;
    ok &= (m->basic = _Allocate(0x2000,true)) != NULL;
    ok &= (m->kernal = _Allocate(0x2000,true)) != NULL;
    ok &= (m->kernalData = _Allocate(0x2000,false)) != NULL;
    ok &= (m->characters = _Allocate(0x1000,true)) != NULL;
    ok &= (m->colour = _Allocate(0x400,true)) != NULL;
    ok &= (unmapped = _Allocate(0x6400,false)) != NULL;
    if (!ok) return false;
    memset(unmapped,0xFF,0x4000);
    nowhere = unmapped + 0x4000;chipCode = unmapped + 0x4400;memset(chipCode,0x02,0x2000);
    MEMReset();
    return true;
}

// *******************************************************************************************
//
//                                      The port
//
// *******************************************************************************************
//
//      The 6510 has 6 of its 8 lines. The other two, bits 6 and 7, are only in the chip : as inputs, they
//      read what was last put out for a while, as a charge that leaks away. The program that looks sees 1 become 0
//      after something like 350ms (it depends on the chip, and how warm it is).
//
#define PORT_UP         (0x17)                                                      // Pulled up : the PLA's three, and no cassette button
#define PORT_MOTOR      (0x20)                                                      // This one is pulled down.
#define PORT_BUTTON     (0x10)                                                      // Low if PLAY is down
#define PORT_FADES      (0xC0)
#define FADE_TIME       (350000)                                                    // Cycles

static int64_t fadesAt = INT64_MAX;                                                 // When those that are inputs become 0

uint8_t MEMPort(void) { return c64Memory.portData | ~c64Memory.portDirection; }

/**
 * @brief      Put what $0000 and $0001 read in the RAM there.
 */
static void _ShowPort(void) {
    const uint8_t d = c64Memory.portDirection;
    uint8_t in = c64Memory.portOut | PORT_UP;                                       // (Bit 3 keeps what was put out.)
    if (!(d & PORT_MOTOR)) in &= ~PORT_MOTOR;
    if (c64Memory.button) in &= ~PORT_BUTTON;
    c64Memory.ram[0] = d;c64Memory.ram[1] = (c64Memory.portData & d) | (in & ~d);
}

static void _Select(void);

static void KEEPINRAM(_WritePort)(uint16_t a,uint8_t d,int left) {
    const uint8_t was = MEMPort(),inputs = ~c64Memory.portDirection;
    if (a == 0) c64Memory.portDirection = d; else c64Memory.portData = d;
    c64Memory.portOut = (c64Memory.portOut & ~c64Memory.portDirection) | (c64Memory.portData & c64Memory.portDirection);
    if (~c64Memory.portDirection & ~inputs & c64Memory.portOut & PORT_FADES) fadesAt = chips->now(left) + FADE_TIME; // It is let go.
    _ShowPort();
    if ((MEMPort() ^ was) & 7) _Select();
    if ((MEMPort() ^ was) & PORT_MOTOR) chips->motor(!(MEMPort() & PORT_MOTOR),left);
}

void MEMButton(bool on) { c64Memory.button = on;_ShowPort(); }

void KEEPINRAM(MEMPortTime)(int64_t now) {
    if (now < fadesAt) return;
    fadesAt = INT64_MAX;
    c64Memory.portOut &= ~PORT_FADES | c64Memory.portDirection;_ShowPort();
}

// *******************************************************************************************
//
//                                      Making a map
//
// *******************************************************************************************

/**
 * @brief      What the PLA does. A cartridge that pulls EXROM low has 8K at $8000, with GAME too it has 16K, and with
 *             GAME alone (an Ultimax's) most of the RAM isn't there, whatever the port has.
 */
static void _Make(MAP *m,int port) {
    const uintptr_t ram = (uintptr_t)c64Memory.ram;
    const C64CARTRIDGE *c = &c64Cartridge;
    const bool ultimax = c->game && !c->exrom,is16K = c->game && c->exrom;
    for (int n = 0;n < 64;n++) {
        const uint16_t a = n << 10;
        uintptr_t read = ram,write = ram;
        if (a >= 0xA000 && a < 0xC000 && (port & 3) == 3) read = (uintptr_t)c64Memory.basic - 0xA000;
        if (a >= 0xE000 && (port & 2)) read = (uintptr_t)c64Memory.kernalData - 0xE000;
        if (ultimax) {                                                              // Most of the RAM isn't there.
            if (a >= 0x1000) { read = (uintptr_t)unmapped - (a & 0xC000);write = (uintptr_t)nowhere - a; }
            if (a >= 0x8000 && a < 0xA000) { read = (uintptr_t)c->low - 0x8000;if (c->ram != NULL) write = read; }
            if (a >= 0xE000) read = (uintptr_t)c->high - 0xE000;
        } else if (c->exrom) {
            if (a >= 0x8000 && a < 0xA000 && (port & 3) == 3) { read = (uintptr_t)c->low - 0x8000;if (c->ram != NULL && !c->ramHigh) write = read; }
            if (a >= 0xA000 && a < 0xC000 && is16K) read = (port & 2) ? (uintptr_t)c->high - 0xA000 : ram;
            if (a >= 0xA000 && a < 0xC000 && is16K && c->ramHigh && (port & 2)) write = read;
        }
        uintptr_t code = (read == (uintptr_t)c64Memory.kernalData - 0xE000) ? (uintptr_t)c64Memory.kernal - 0xE000 : read;
        if (c->slow && a >= 0x8000 && a < 0xA000 && c->exrom && (port & 3) == 3) { read = 0;code = CHIPCODE(a); }
        if (a >= 0xD000 && a < 0xE000 && ((port & 3) || ultimax)) {
            if ((port & 4) || ultimax) { read = write = 0;code = CHIPCODE(a); }     // The chips
            else if (!(is16K && (port & 3) == 1)) read = code = (uintptr_t)c64Memory.characters - 0xD000;
        }
        m->read[n] = read;m->write[n] = write;m->code[n] = code;
    }
    m->top = m->write[63];if (watching) m->write[63] = 0;
    m->made = true;
}

/**
 * @brief      Use the map for what the port has, making it if it hasn't been.
 */
static void KEEPINRAM(_Select)(void) {
    const int port = MEMPort() & 7;
    map = &maps[port];
    if (!map->made) _Make(map,port);
}

void KEEPINRAM(MEMChanged)(void) {
    for (int i = 0;i < MAPS;i++) maps[i].made = false;
    _Select();
    if (chips->changed != NULL) chips->changed();
}

/**
 * @brief      Have writes to the last 1K looked at closely, to see one to $FF00.
 */
void KEEPINRAM(MEMWatchFF00)(bool on) {
    if (on == watching) return;
    watching = on;
    for (int i = 0;i < MAPS;i++) if (maps[i].made) maps[i].write[63] = on ? 0 : maps[i].top;
}

void MEMReset(void) {
    c64Memory.portDirection = 0;c64Memory.portData = 0;c64Memory.portOut = 0;fadesAt = INT64_MAX;
    _ShowPort();MEMChanged();
    chips->motor(false,0);
}

// *******************************************************************************************
//
//                                  What isn't through a pointer
//
// *******************************************************************************************

static __attribute__((noinline)) uint8_t KEEPINRAM(_ReadSlow)(uint16_t a,int left) {
    return (a < 0xD000) ? CARReadLow(a) : chips->read(a,left);
}

static __attribute__((noinline)) void KEEPINRAM(_WriteSlow)(uint16_t a,uint8_t d,int left) {
    if (a < 2) _WritePort(a,d,left);
    else if (a >= 0xE000) { *(uint8_t *)(map->top + a) = d;if (a == 0xFF00 && chips->written != NULL) chips->written(); }
    else if (a >= 0xD000) chips->write(a,d,left);
    else c64Memory.ram[a] = d;
}

uint8_t MEMPeek(uint16_t a) {
    const uintptr_t p = map->read[a >> 10];
    return (p != 0) ? *(uint8_t *)(p + a) : c64Memory.ram[a];
}

uint8_t MEMPeekCode(uint16_t a) { return *(uint8_t *)(map->code[a >> 10] + a); }

void MEMPoke(uint16_t a,uint8_t d) { if (a > 1) c64Memory.ram[a] = d; else _WritePort(a,d,0); }

// *******************************************************************************************
//
//                                          The 6510
//
// *******************************************************************************************

#define ALWAYS static inline __attribute__((always_inline))

ALWAYS uint8_t _Read(uint16_t a,int left) {
    const uintptr_t p = map->read[a >> 10];
    return __builtin_expect(p != 0,1) ? *(uint8_t *)(p + a) : _ReadSlow(a,left);
}
ALWAYS void _Write(uint16_t a,uint8_t d,int left) {
    const uintptr_t p = map->write[a >> 10];
    if (__builtin_expect(p != 0 && a >= 2,1)) *(uint8_t *)(p + a) = d; else _WriteSlow(a,d,left);
}
//
//      INC and so on write what they read, and then the result. Only the chips can tell.
//
static __attribute__((noinline)) void KEEPINRAM(_WriteTwice)(uint16_t a,uint8_t old,uint8_t d,int left) {
    if (a >= 0xD000 && a < 0xE000) _WriteSlow(a,old,left + 1);
    _WriteSlow(a,d,left);
}
void MEMStore(uint16_t a,uint8_t d) { _Write(a,d,0); }                              // As an instruction would

//
//      Another chip has the bus : the 6510's port is only the 6510's, so it finds the RAM there.
//
uint8_t KEEPINRAM(MEMReadDMA)(uint16_t a) { return (a < 2) ? under[a] : _Read(a,0); }
void KEEPINRAM(MEMWriteDMA)(uint16_t a,uint8_t d) { if (a < 2) under[a] = d; else _Write(a,d,0); }

ALWAYS void _WriteBoth(uint16_t a,uint8_t old,uint8_t d,int left) {
    const uintptr_t p = map->write[a >> 10];
    if (__builtin_expect(p != 0 && a >= 2,1)) *(uint8_t *)(p + a) = d; else _WriteTwice(a,old,d,left);
}

//
//      STA with an index reads the address first, before any carry has gone into its top half. For the chips that is a read
//      as good as any : Pool Billard clears $DC0D's flags by it.
//
static __attribute__((noinline)) void KEEPINRAM(_WriteIndexedSlow)(uint16_t a,uint16_t from,uint8_t d,int left) {
    const uint16_t first = (from & 0xFF00) | (a & 0xFF);
    if (first >= 0xD000 && first < 0xE000 && map->read[first >> 10] == 0) chips->read(first,left + 1);
    _WriteSlow(a,d,left);
}
ALWAYS void _WriteIndexed(uint16_t a,uint16_t from,uint8_t d,int left) {
    const uintptr_t p = map->write[a >> 10];
    if (__builtin_expect(p != 0 && a >= 2,1)) *(uint8_t *)(p + a) = d; else _WriteIndexedSlow(a,from,d,left);
}

/**
 * @brief      One of the VIC's first MEM_CHIP_CODE registers has been written. An instruction at $CFFE or $CFFF ends in
 *             them, so they are kept where M65_FETCH looks : they read as they were written. (Lorenz's tests do this.)
 */
void KEEPINRAM(MEMSetChipCode)(int reg,uint8_t d) { chipCode[0x1000 + reg] = c64Cartridge.slow ? 0x02 : d; }

/**
 * @brief      Read an instruction from the chips. The rest of it is put where M65_FETCH looks, until the next.
 *
 * @return     It, or $02 if this isn't the chips.
 */
static __attribute__((noinline)) uint8_t _FetchChip(uint16_t a,int cycles) {
    static uint16_t last;
    if (map->code[a >> 10] != CHIPCODE((uintptr_t)a)) return 0x02;
    chipCode[(last + 1) & 0x1FFF] = chipCode[(last + 2) & 0x1FFF] = 0x02;last = a;
    const uint8_t op = _Read(a,cycles - 1);
    const uint8_t next = _Read(a + 1,cycles - 2);                                   // (Always read, if used or not)
    if ((op & 0x0F) != 0x08 && (op & 0x0F) != 0x0A && ((op & 0x9F) != 0 || op == 0x20)) chipCode[(a + 1) & 0x1FFF] = next;
    if (op == 0x20 || (op & 0x0C) == 0x0C || (op & 0x1D) == 0x19) chipCode[(a + 2) & 0x1FFF] = _Read(a + 2,cycles - (op == 0x20 ? 6 : 3));
    return op;
}

#define M65_FETCH_CHIP(a,cycles)    _FetchChip(a,cycles)
#define M65_CPU                     cpu6510
#define M65_NAME(n)                 CPU##n##6510
#define M65_READ(a,left)            _Read(a,left)
#define M65_WRITE(a,d,left)         { cpu6510.pc = pc;_Write(a,d,left); }          // (The VIC can fetch the next opcode)
#define M65_WRITE_RMW(a,o,d,left)   { cpu6510.pc = pc;_WriteBoth(a,o,d,left); }
#define M65_WRITE_INDEXED(a,b,d,left) { cpu6510.pc = pc;_WriteIndexed(a,b,d,left); }
#define M65_FETCH(a)                (*(uint8_t *)(map->code[(a) >> 10] + (a)))
#include "m65_execute.h"

#ifdef MEMORY_TEST
uint8_t MEMTestRead(uint16_t a) { return _Read(a,0); }
void MEMTestWrite(uint16_t a,uint8_t d) { _Write(a,d,0); }
#endif
