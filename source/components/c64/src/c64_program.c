// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      c64_program.c
//      Purpose :   Starting whatever a file has : a program, tape, disk or cartridge.
//      Date :      29th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      The C64 is restarted, and once BASIC is waiting for a key, what a user would type is typed. A disk goes in
//      drive 8, and a tape in the datasette. A program by itself (.prg or .p00) is put in memory where it says, and
//      RUN typed, or SYS if it isn't at BASIC's address.
//
//      Any cartridge is taken out first, unless that is what is being started. So is a tape, when it is a disk.
//

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "common_module.h"
#include "storage_module.h"
#include "drives_module.h"
#include "tape_module.h"
#include "c64_machine.h"
#ifndef RUNTIME
#include "esp_heap_caps.h"
#endif

#define MOST_SIZE       (0x10002)
#define READY_FRAMES    (5)                                                         // That BASIC has wanted a key for
#define BASIC_START     (0x0801)
#define P00_HEADER      (26)

static uint8_t *program = NULL;                                                     // Waiting for BASIC
static int programSize = 0;
static char typing[40] = "";                                                        // What to type then
static int readyFrames = 0;

static uint8_t *_Allocate(int size) {
    #ifdef RUNTIME
    return malloc(size);
    #else
    return heap_caps_malloc(size,MALLOC_CAP_SPIRAM);
    #endif
}

void PRGCancel(void) { free(program);program = NULL;typing[0] = '\0';readyFrames = 0; }
bool PRGIsStarting(void) { return typing[0] != '\0'; }

static void _TakeOut(bool tape) {
    CARInsert("");
    if (tape && TAPWhere()[0] != '\0') TAPInsert("");
}

/**
 * @brief      Restart the C64, then load a program as if from a disk, and run it.
 *
 * @param[in]  data  A .prg : where it goes, low byte first, and then it. Or a .p00, which has a heading before that
 *
 * @return     false if it can't be one
 */
bool PRGRun(const uint8_t *data,int size) {
    if (size > P00_HEADER && memcmp(data,"C64File",8) == 0) { data += P00_HEADER;size -= P00_HEADER; }
    if (size < 3 || size > MOST_SIZE) return false;
    uint8_t *copy = _Allocate(size);
    if (copy == NULL) return false;
    memcpy(copy,data,size);
    _TakeOut(false);C64Reset();                                                     // (That cancels any before it.)
    program = copy;programSize = size;
    const int address = data[0] | (data[1] << 8);
    if (address == BASIC_START) strcpy(typing,"run\n"); else snprintf(typing,sizeof(typing),"sys%d\n",address);
    return true;
}

static bool _RunProgramFile(const char *path) {
    const int32_t h = STGIsAvailable() ? FSOpenMode((char *)path,FSMODE_READ) : -1;
    if (h < 0) return false;
    const int size = FSSize(h);
    uint8_t *data = (size > 2 && size <= MOST_SIZE + P00_HEADER) ? _Allocate(size) : NULL;
    const bool ok = data != NULL && FSRead(h,data,size) == size;
    FSClose(h);
    const bool runs = ok && PRGRun(data,size);
    free(data);
    return runs;
}

static bool _IsType(const char *name,const char *types) {
    const char *type = strrchr(name,'.');
    char lower[8];
    if (type == NULL || strlen(type) > 5) return false;
    snprintf(lower,sizeof(lower),"%s ",type);
    for (char *p = lower;*p != '\0';p++) if (*p >= 'A' && *p <= 'Z') *p += 32;
    return strstr(types,lower) != NULL;
}

bool PRGCanRun(const char *name) { return _IsType(name,".prg .p00 .t64 .tap .d64 .g64 .d71 .d81 .crt .bin .rom "); }

/**
 * @brief      Start any file that is on the storage, whatever is in it.
 *
 * @return     false if it can't be used. If so, what was running may still be.
 */
bool PRGRunFile(const char *path) {
    if (_IsType(path,".crt .bin .rom ")) {
        if (!CARInsert(path)) return false;
        C64Reset();
        return true;
    }
    if (_IsType(path,".prg .p00 ")) return _RunProgramFile(path);
    const bool isTape = _IsType(path,".tap .t64 ");
    if (!isTape && !_IsType(path,".d64 .g64 .d71 .d81 ")) return false;
    if (isTape ? !TAPInsert(path) : !DRVInsert(0,path)) return false;
    _TakeOut(!isTape);
    if (!isTape) C64DiskChanged();
    C64Reset();
    strcpy(typing,isTape ? "load\nrun\n" : "load\"*\",8,1\nrun\n");
    return true;
}

/**
 * @brief      Once a frame : is BASIC waiting for what is to be typed ?
 */
void PRGUpdate(void) {
    if (typing[0] == '\0' || !KEYIsWaiting()) return;
    if (++readyFrames < READY_FRAMES) return;
    if (program != NULL) {
        const int address = program[0] | (program[1] << 8),end = address + programSize - 2;
        for (int i = 0;i < programSize - 2;i++) if (((address + i) & 0xFFFF) > 1) c64Memory.ram[(address + i) & 0xFFFF] = program[i + 2];
        for (int p = 0x2D;p < 0x33;p += 2) { c64Memory.ram[p] = end;c64Memory.ram[p + 1] = end >> 8; } // Where it ends : its variables start,
        c64Memory.ram[0xAE] = end;c64Memory.ram[0xAF] = end >> 8;                   // and where LOAD got to
    }
    KEYType(typing);
    PRGCancel();
}
