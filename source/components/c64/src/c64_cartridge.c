// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      c64_cartridge.c
//      Purpose :   Cartridges : .crt files, or 8K and 16K of ROM.
//      Date :      24th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      A cartridge pulls EXROM and GAME low : EXROM alone is 8K at $8000, both are 16K at $8000 and $A000, and
//      GAME alone is an Ultimax's, whose ROMs are at $8000 and $E000, with most RAM gone.
//
//      The file is kept in memory, and banks are pointers into it. c64_memory.c makes its maps from
//      c64Cartridge, so changing bank is changing that, and MEMChanged().
//
//      Not here : writing to an EasyFlash's flash, and the Expert, whose program is in its RAM.
//

#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "common_module.h"
#include "storage_module.h"
#include "c64_machine.h"
#ifndef RUNTIME
#include "esp_heap_caps.h"
#endif

enum { CRT_NORMAL = 0,CRT_ACTION_REPLAY = 1,CRT_KCS = 2,CRT_FINAL_3 = 3,CRT_SIMONS = 4,CRT_OCEAN = 5,CRT_FUN_PLAY = 7,CRT_SUPER_GAMES = 8,
       CRT_ATOMIC = 9,CRT_EPYX = 10,CRT_WESTERMANN = 11,CRT_REX = 12,CRT_FINAL_1 = 13,CRT_SYSTEM_3 = 15,CRT_DINAMIC = 17,CRT_ZAXXON = 18,CRT_MAGIC_DESK = 19,
       CRT_COMAL = 21,CRT_EASY_FLASH = 32 };

#define BANKS       (128)
#define SIZE_8K     (0x2000)
#define EPYX_LINES  (8)                                                             // It lets go after 512 cycles
#define MAX_SIZE    (0x110000)                                                      // An EasyFlash's, and more

C64CARTRIDGE c64Cartridge;

static const uint8_t *lows[BANKS],*highs[BANKS];                                    // Each bank's 8Ks, or NULL
static uint8_t *copies[4];                                                          // Of those smaller than 8K
static int copyCount,bankCount;
static uint8_t *file,*blank,*ram;
static int type;
static bool startExrom,startGame;                                                   // Low
static bool locked;
static int idle;                                                                    // Lines since an Epyx was used
static char where[FS_MAXFILENAMESIZE + 1];

static uint8_t *_Allocate(int size) {
    #ifdef RUNTIME
    return malloc(size);
    #else
    return heap_caps_malloc(size,MALLOC_CAP_SPIRAM);
    #endif
}

const char *CARWhere(void) { return where; }

void CARRemove(void) {
    for (int i = 0;i < copyCount;i++) free(copies[i]);
    free(file);file = NULL;
    copyCount = bankCount = 0;where[0] = '\0';
    memset(lows,0,sizeof(lows));memset(highs,0,sizeof(highs));
    memset(&c64Cartridge,0,sizeof(c64Cartridge));
}

// *******************************************************************************************
//
//                                      Reading a file
//
// *******************************************************************************************

/**
 * @brief      An 8K, which may have less in it : then it is there more than once.
 */
static const uint8_t *_Get8K(const uint8_t *data,int size) {
    if (size >= SIZE_8K) return data;
    if (size <= 0 || copyCount == (int)(sizeof(copies) / sizeof(copies[0]))) return NULL;
    uint8_t *p = _Allocate(SIZE_8K);
    if (p == NULL) return NULL;
    for (int i = 0;i < SIZE_8K;i++) p[i] = data[i % size];
    copies[copyCount++] = p;
    return p;
}

static uint32_t _Big(const uint8_t *p,int bytes) { uint32_t n = 0;while (bytes-- > 0) n = n << 8 | *p++;return n; }

static int _FunPlayBank(int d) { return ((d >> 3) & 7) | ((d & 1) << 3); }

static bool _ReadCRT(int size) {
    if (memcmp(file,"C64 CARTRIDGE",13) != 0) return false;                         // (It is for another computer.)
    type = _Big(file + 0x16,2);
    startExrom = file[0x18] == 0;startGame = file[0x19] == 0;
    int at = _Big(file + 0x10,4);
    if (at < 0x40) at = 0x40;
    while (at + 16 <= size && memcmp(file + at,"CHIP",4) == 0) {
        const uint8_t *p = file + at;
        const int packet = _Big(p + 4,4),load = _Big(p + 12,2);
        int bank = _Big(p + 10,2);
        if (type == CRT_FUN_PLAY) bank = _FunPlayBank(bank);                        // (Its file has what is written for each.)
        int length = _Big(p + 14,2);
        if (at + 16 + length > size) length = size - at - 16;
        if (bank < BANKS) {
            if (bank >= bankCount) bankCount = bank + 1;
            if (load < 0xA000) lows[bank] = _Get8K(p + 16,length); else highs[bank] = _Get8K(p + 16,length);
            if (load < 0xA000 && length > SIZE_8K) highs[bank] = _Get8K(p + 16 + SIZE_8K,length - SIZE_8K);
        }
        if (packet < 16) break;
        at += packet;
    }
    switch (type) {
        case CRT_NORMAL: case CRT_ZAXXON: case CRT_DINAMIC: case CRT_SYSTEM_3: case CRT_MAGIC_DESK: case CRT_FUN_PLAY:
            break;
        case CRT_OCEAN:                                                             // (Some files say they are 8K.)
            startExrom = true;startGame = bankCount <= 32;break;
        case CRT_ACTION_REPLAY: case CRT_REX: case CRT_ATOMIC: case CRT_EPYX: // How they start, whatever the file has
            startExrom = true;startGame = false;break;
        case CRT_FINAL_1: case CRT_FINAL_3: case CRT_WESTERMANN: case CRT_COMAL: case CRT_SUPER_GAMES: case CRT_SIMONS:
        case CRT_KCS:
            startExrom = startGame = true;break;
        case CRT_EASY_FLASH:
            startExrom = false;startGame = true;break;
        default:
            LOG("Cartridges of type %d aren't here",type);
            return false;
    }
    if (type == CRT_FUN_PLAY || type == CRT_SYSTEM_3 || type == CRT_DINAMIC || type == CRT_MAGIC_DESK) { startExrom = true;startGame = false; }
    return bankCount != 0;
}

/**
 * @brief      ROM and nothing else : an ordinary one if it has the mark that the KERNAL looks for, or an Ultimax's if it
 *             ends in the 6510's vectors.
 */
static bool _ReadROM(int size) {
    static const uint8_t mark[5] = { 0xC3,0xC2,0xCD,0x38,0x30 };                  // CBM80
    if (size == 0x4000 + 2 || size == SIZE_8K + 2) { memmove(file,file + 2,size - 2);size -= 2; } // (It says where it goes.)
    if (size < 0x1000 || size > 0x4000 || (size & 0xFFF) != 0) return false;
    type = CRT_NORMAL;startExrom = startGame = false;
    if (memcmp(file + 4,mark,5) == 0) {
        startExrom = true;startGame = size > SIZE_8K;bankCount = 1;
        lows[0] = _Get8K(file,size);
        if (size > SIZE_8K) highs[0] = _Get8K(file + SIZE_8K,size - SIZE_8K);
        return true;
    }
    if (file[size - 3] >= 0xE0)                                                    { // It has the 6510's reset vector : an Ultimax's
        startGame = true;bankCount = 1;
        highs[0] = _Get8K(file + ((size > SIZE_8K) ? SIZE_8K : 0),(size > SIZE_8K) ? size - SIZE_8K : size);
        if (size > SIZE_8K) lows[0] = file;
        return true;
    }
    return false;
}

/**
 * @brief      Put a cartridge in, instead of any there. The machine has to be restarted after it.
 *
 * @return     false if it can't be used : then there is none.
 */
bool CARInsert(const char *path) {
    CARRemove();
    if (path == NULL || path[0] == '\0') return true;
    if (blank == NULL && (blank = _Allocate(0x4000)) != NULL) memset(blank,0xFF,0x4000);
    if (ram == NULL) ram = _Allocate(SIZE_8K);
    if (blank == NULL || ram == NULL || strlen(path) > FS_MAXFILENAMESIZE) return false;
    int32_t h = FSOpenMode((char *)path,FSMODE_READ);
    if (h < 0) return false;
    int size = 0,room = 0;
    int32_t got = 1;
    while (got > 0 && size < MAX_SIZE) {
        if (room - size < 0x8000) {                                                 // (There is no way to ask its size.)
            room += (room == 0) ? 0x10000 : room;
            uint8_t *bigger = _Allocate(room);
            if (bigger != NULL && file != NULL) memcpy(bigger,file,size);
            free(file);file = bigger;
            if (file == NULL) break;
        }
        got = FSRead(h,file + size,0x4000);
        if (got > 0) size += got;
    }
    FSClose(h);
    if (file == NULL || size < 0x1000 || !(memcmp(file + 4,"CARTRIDGE",9) == 0 || memcmp(file + 5,"CARTRIDGE",9) == 0 ? _ReadCRT(size) : _ReadROM(size))) {
        CARRemove();
        return false;
    }
    strcpy(where,path);
    CARReset();
    return true;
}

// *******************************************************************************************
//
//                                      While it runs
//
// *******************************************************************************************

static void KEEPINRAM(_Set)(int bank,bool exrom,bool game) {
    C64CARTRIDGE *c = &c64Cartridge;
    if (bankCount != 0) bank %= bankCount;
    const uint8_t *low = lows[bank],*high = highs[bank];
    if (type == CRT_OCEAN || type == CRT_ACTION_REPLAY || type == CRT_ATOMIC) { if (low == NULL) low = high;if (high == NULL) high = low; }
    c->bank = bank;
    c->low = (low != NULL) ? low : blank;c->high = (high != NULL) ? high : blank;
    c->exrom = exrom;c->game = game;
    c->ram = NULL;c->ramHigh = false;
}

/**
 * @brief      As it is when the machine is turned on. c64_memory.c makes its maps after this.
 */
void CARReset(void) {
    c64Cartridge.present = where[0] != '\0';
    if (!c64Cartridge.present) return;
    locked = false;idle = 0;
    _Set(0,startExrom,startGame);
    c64Cartridge.slow = type == CRT_ZAXXON || type == CRT_EPYX;
}

static void KEEPINRAM(_Change)(int bank,bool exrom,bool game) {
    if (locked) exrom = game = false;
    _Set(bank,exrom,game);
    MEMChanged();
}

/**
 * @brief      Read $DE00 to $DFFF.
 *
 * @return     -1 if it has nothing there.
 */
int KEEPINRAM(CARRead)(uint16_t a) {
    C64CARTRIDGE *c = &c64Cartridge;
    const bool io2 = a >= 0xDF00;
    if (!c->present || bankCount == 0) return -1;
    switch (type) {
        case CRT_KCS:
            if (!io2) { const int d = c->low[0x1E00 + (a & 0xFF)];_Change(0,!(a & 2),false);return d; }
            return (a & 0x80) ? ((c->exrom ? 0 : 0x80) | (c->game ? 0 : 0x40)) : ram[a & 0x7F];
        case CRT_EPYX:
            if (io2) return c->low[a & 0x1FFF];
            idle = 0;if (!c->exrom) _Change(0,true,false);
            break;
        case CRT_ACTION_REPLAY: case CRT_ATOMIC:
            if (io2 && !locked) return ((c->ram != NULL) ? c->ram : c->low)[a & 0x1FFF];
            break;
        case CRT_FINAL_3:
            return c->low[a & 0x1FFF];
        case CRT_FINAL_1: {
            const int d = c->low[a & 0x1FFF];
            if (c->exrom != io2) _Change(0,io2,io2);
            return d;
        }
        case CRT_SIMONS:
            if (!io2) _Change(0,true,false);
            break;
        case CRT_WESTERMANN:
            if (io2) _Change(0,true,false);
            break;
        case CRT_REX:
            if (io2) _Change(0,a >= 0xDFC0,false);
            break;
        case CRT_SYSTEM_3: case CRT_DINAMIC:
            if (!io2) _Change(a & 0x3F,true,false);
            break;
        case CRT_EASY_FLASH:
            if (io2) return ram[a & 0xFF];
            break;
    }
    return -1;
}

/**
 * @brief      Write there.
 *
 * @return     true if it was for the cartridge.
 */
bool KEEPINRAM(CARWrite)(uint16_t a,uint8_t d) {
    C64CARTRIDGE *c = &c64Cartridge;
    const bool io2 = a >= 0xDF00;
    if (!c->present || bankCount == 0) return false;
    switch (type) {
        case CRT_OCEAN:
            if (!io2) _Change(d & 0x3F,startExrom,startGame);
            return !io2;
        case CRT_MAGIC_DESK:
            if (!io2) _Change(d & 0x7F,!(d & 0x80),false);
            return !io2;
        case CRT_SYSTEM_3:
            if (!io2) _Change(a & 0x3F,true,false);
            return !io2;
        case CRT_FUN_PLAY:
            if (!io2) _Change(_FunPlayBank(d),(d & 0xC6) != 0x86,false);
            return !io2;
        case CRT_SUPER_GAMES:
            if (!io2 || locked) return false;
            _Change(d & 3,!(d & 4),!(d & 4));
            if (d & 8) locked = true;                                               // Until a reset, on or off
            return true;
        case CRT_COMAL:
            if (!io2) _Change(d & 3,!(d & 0x40),!(d & 0x40));
            return !io2;
        case CRT_SIMONS:
            if (!io2) _Change(0,true,true);
            return !io2;
        case CRT_FINAL_1:
            _Change(0,io2,io2);
            return true;
        case CRT_FINAL_3:
            if (a != 0xDFFF || locked) return true;
            _Change(d & 3,!(d & 0x10),!(d & 0x20));
            if (!(d & 0x40)) C64PressNMI();
            if (d & 0x80) locked = true;                                            // (It only hides the register.)
            return true;
        case CRT_KCS:
            if (!io2) _Change(0,!(a & 2),true); else if (!(a & 0x80)) ram[a & 0x7F] = d;
            return true;
        case CRT_ACTION_REPLAY: case CRT_ATOMIC:
            if (io2) { if (c->ram != NULL) c->ram[a & 0x1FFF] = d;return true; }
            if (locked) return true;
            if (type == CRT_ATOMIC && (d & 0xE7) == 0x22) {                         // This is its own : its RAM is at $A000.
                _Set((d >> 3) & 3,true,true);c->high = c->ram = ram;c->ramHigh = true;MEMChanged();
                return true;
            }
            _Change((d >> 3) & 3,!(d & 2),(d & 1) != 0);
            if (d & 0x20) { c->ram = ram;c->low = ram;MEMChanged(); }
            if (d & 4) locked = true;                                               // It stays as this left it.
            return true;
        case CRT_EASY_FLASH:
            if (io2) { ram[a & 0xFF] = d;return true; }
            if ((a & 2) == 0) _Change(d & 0x3F,c->exrom,c->game);
            else _Change(c->bank,(d & 2) != 0,(d & 4) ? (d & 1) != 0 : true);
            return true;
    }
    return false;
}

/**
 * @brief      The button of one that stops a program : it becomes an Ultimax's, so that the NMI is its own.
 *
 * @return     false if this one hasn't one.
 */
bool CARFreeze(void) {
    C64CARTRIDGE *c = &c64Cartridge;
    if (!c->present) return false;
    if (type != CRT_ACTION_REPLAY && type != CRT_ATOMIC && type != CRT_FINAL_3 && type != CRT_KCS) return false;
    locked = false;
    _Set(type == CRT_KCS ? 0 : c->bank,false,true);
    if (type == CRT_ACTION_REPLAY || type == CRT_ATOMIC) c->ram = ram,c->low = ram;
    MEMChanged();C64PressNMI();
    return true;
}

/**
 * @brief      A line has gone. An Epyx's ROM goes when nothing has read it for a time.
 */
void KEEPINRAM(CARLine)(void) {
    if (type == CRT_EPYX && c64Cartridge.exrom && ++idle > EPYX_LINES) _Change(0,false,false);
}

/**
 * @brief      Read $8000 to $9FFF, for those whose bank depends on it (slow is set).
 */
uint8_t CARReadLow(uint16_t a) {
    if (type == CRT_EPYX) { idle = 0;return c64Cartridge.low[a & 0x1FFF]; }
    const int bank = (a >> 12) & 1;                                                 // Zaxxon's
    if (bank != c64Cartridge.bank && highs[bank] != NULL) { c64Cartridge.bank = bank;c64Cartridge.high = highs[bank];MEMChanged(); }
    return (lows[0] != NULL) ? lows[0][a & 0x1FFF] : 0xFF;
}
