// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      tape.c
//      Purpose :   The datasette (a 1530), with .tap, .t64 and .prg files as its tapes.
//      Date :      29th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      A .tap has a 20 byte header ("C64-TAPE-RAW" ; the version at 12, the machine at 13 and PAL or NTSC at 14),
//      then a byte for each wave : its length in eights of the machine's clock. A 0 is a long one : in version 0
//      its length isn't given, after that it is in the next three bytes, low first. In version 2 a byte is half a
//      wave. The C64 only knows when the line falls, which is once a wave.
//
//      A .t64 has files, not waves, and a .prg is one file. They are given to the KERNAL as the blocks it would have
//      read from a tape with those files on it, so they can only be read at once.
//
//      The whole file is kept in memory. It is the board's external memory.
//

#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "storage_module.h"
#include "tape_module.h"
#include "cbmtape.h"
#ifndef RUNTIME
#include "esp_heap_caps.h"
#endif

#define HEADER          (20)                                                        // A .tap's
#define PART_UNIT       (2)                                                         // A byte counts whole units of 8 cycles : what it leaves out, about
#define ZERO_GAP        (20000)                                                     // Version 0's zero, in cycles
#define MOST_TAPE       (8 * 1024 * 1024)
#define T64_HEADER      (64)
#define T64_ENTRY       (32)
#define BLOCK_HEADER    (192)                                                       // The KERNAL's

typedef enum { NONE,WAVES,ARCHIVE,PROGRAM } KIND;

static KIND kind = NONE;
static char where[FS_MAXFILENAMESIZE+1] = "";
static uint8_t *tape = NULL;
static int size = 0;                                                                // Of the file
static int position = 0;                                                            // In it : the next wave, or which block is next
static int version;
static int tapeClock = 985248,machineClock = 985248;                                // Cycles a second, of what it was made on, and this
static bool playing = false,motor = false,quick = true;
static int64_t fallsAt = TAP_NEVER;                                                 // When it next does, if it is turning
static int64_t left = 0;                                                            // How long that was to be, when it stopped
static int shortWave = 0;

#define MOTOR_START     (machineClock / 30)                                         // Getting up to speed

/**
 * @brief      The next length in the .tap, in this machine's cycles.
 *
 * @return     It, or 0 at the end
 */
static int32_t _NextLength(void) {
    if (position >= size) return 0;
    int64_t n = tape[position++] * 8;
    if (n != 0) n += PART_UNIT; else {
        n = ZERO_GAP;
        if (version > 0) {
            if (position + 3 > size) return 0;
            n = tape[position] | (tape[position + 1] << 8) | (tape[position + 2] << 16);position += 3;
        }
    }
    if (tapeClock != machineClock) n = n * machineClock / tapeClock;
    return (n < 16) ? 16 : (int32_t)n;                                              // (A wave of nothing would never end.)
}
static int32_t _NextWave(void) {
    const int32_t a = _NextLength();
    if (version != 2 || a == 0) return a;
    const int32_t b = _NextLength();
    return (b == 0) ? 0 : a + b;
}

// *******************************************************************************************
//
//                                      The motor and buttons
//
// *******************************************************************************************

bool KEEPINRAM(TAPTurning)(void) { return playing && motor && kind == WAVES; }
int64_t KEEPINRAM(TAPNext)(void) { return fallsAt; }

static void _Ended(void) {
    LOG("The tape has ended");
    playing = false;fallsAt = TAP_NEVER;left = 0;TAPButtonChanged();
}

void KEEPINRAM(TAPStep)(void) {
    const int32_t n = _NextWave();
    if (n == 0) _Ended(); else fallsAt += n;
}

/**
 * @brief      It has started or stopped, perhaps. It keeps its place in the wave.
 */
static void _Moved(bool was) {
    const bool now = TAPTurning();
    if (was == now) return;
    if (!now) { left = (fallsAt == TAP_NEVER) ? 0 : fallsAt - TAPTime();if (left < 0) left = 0;fallsAt = TAP_NEVER;return; }
    if (left == 0) { left = _NextWave();if (left == 0) { _Ended();return; } }
    fallsAt = TAPTime() + MOTOR_START + left;left = 0;
}

void TAPMotor(bool on) {
    const bool was = TAPTurning();
    motor = on;_Moved(was);
}

void TAPPlay(bool pressed) {
    const bool was = TAPTurning();
    playing = pressed && kind != NONE;
    _Moved(was);TAPButtonChanged();
}
bool TAPPlayPressed(void) { return playing; }

void TAPRewind(void) {
    TAPPlay(false);
    position = (kind == WAVES) ? HEADER : 0;left = 0;
}

void TAPReset(int clock) {
    TAPPlay(false);
    motor = false;machineClock = clock;
}

void TAPSetQuick(bool on) { quick = on; }
bool KEEPINRAM(TAPGetQuick)(void) { return quick; }
const char *TAPWhere(void) { return where; }
bool TAPHasWaves(void) { return kind == WAVES; }

// *******************************************************************************************
//
//                                  The files in a .t64 or .prg
//
// *******************************************************************************************

#define WORD(p)         ((p)[0] | ((p)[1] << 8))

/**
 * @brief      Find a file.
 *
 * @param[in]  n      Which, from 0
 * @param[out] start  Where it loads
 * @param[out] name   16 characters
 * @param[out] bytes  How many
 *
 * @return     Its data, or NULL if there isn't one
 */
static const uint8_t *_File(int n,int *start,uint8_t *name,int *bytes) {
    memset(name,' ',16);
    if (kind == PROGRAM) {
        if (n != 0) return NULL;
        const char *from = strrchr(where,'/');
        from = (from == NULL) ? where : from + 1;
        for (int i = 0;i < 16 && from[i] != '\0' && from + i < strrchr(where,'.');i++) {
            const char c = from[i];
            name[i] = (c >= 'a' && c <= 'z') ? c - 32 : (c >= 'A' && c <= 'Z') ? c : (c < ' ' || c > ']') ? '-' : c;
        }
        *start = WORD(tape);*bytes = size - 2;
        return tape + 2;
    }
    const int entries = WORD(tape + 34);                                            // How many there is room for
    for (int i = 0;(i < entries || i == 0) && T64_HEADER + (i + 1) * T64_ENTRY <= size;i++) {
        const uint8_t *e = tape + T64_HEADER + i * T64_ENTRY;
        if (e[0] == 0 || n-- != 0) continue;
        const uint32_t at = WORD(e + 8) | ((uint32_t)WORD(e + 10) << 16);
        if (at >= (uint32_t)size) return NULL;
        memcpy(name,e + 16,16);*start = WORD(e + 2);
        int next = size;                                                            // The end address is often wrong ($C3C6), so it is
        for (int j = 0;j < entries && T64_HEADER + (j + 1) * T64_ENTRY <= size;j++) { // no longer than up to the next file.
            const uint8_t *other = tape + T64_HEADER + j * T64_ENTRY;
            const uint32_t start2 = WORD(other + 8) | ((uint32_t)WORD(other + 10) << 16);
            if (other[0] != 0 && start2 > at && start2 < (uint32_t)next) next = start2;
        }
        *bytes = WORD(e + 4) - *start;
        if (WORD(e + 4) == 0) *bytes += 0x10000;
        if (*bytes <= 0 || *bytes > next - (int)at || WORD(e + 4) == 0xC3C6) *bytes = next - (int)at;
        return tape + at;
    }
    return NULL;
}

/**
 * @brief      The next block : a header, or its file.
 */
static int _FileBlock(uint8_t *to,int most) {
    int start,bytes;
    uint8_t name[16];
    const uint8_t *data = _File(position / 2,&start,name,&bytes);
    if (data == NULL) return 0;
    if (position++ & 1) { if (bytes > most) return -1; memcpy(to,data,bytes);return bytes; }
    memset(to,' ',BLOCK_HEADER);
    to[0] = (start == 0x0801) ? 1 : 3;                                              // One that BASIC can move, or that stays where it was
    to[1] = start;to[2] = start >> 8;to[3] = start + bytes;to[4] = (start + bytes) >> 8;
    memcpy(to + 5,name,16);
    return BLOCK_HEADER;
}

// *******************************************************************************************
//
//                                      The KERNAL's blocks
//
// *******************************************************************************************

static long _Tell(void) { return position; }
static void _Seek(long at) { position = at; }

int TAPShortWave(void) { return shortWave; }

/**
 * @brief      Read the KERNAL's next block of this size at once, passing over any others.
 *
 * @param[out] to      Where to
 * @param[in]  most    How much room there is
 * @param[in]  wanted  How many bytes it has
 *
 * @return     How many bytes, or 0 if there isn't one, and the tape is where it was
 */
int TAPReadBlock(uint8_t *to,int most,int wanted) {
    static const CBMTAPE waves = { _NextWave,_Tell,_Seek,118,160,260 };             // About 1 : 1.4 : 1.8
    if (kind == NONE || !playing) return 0;
    STGLoading();
    const int was = position;
    int count;
    do count = (kind == WAVES) ? CBTReadBlock(&waves,to,most) : _FileBlock(to,most); while (count != 0 && count != wanted);
    if (count == 0) { position = was;return 0; }
    shortWave = (kind == WAVES) ? CBTShortWave() : 384;
    left = 0;                                                                       // It starts again at the start of a wave.
    if (TAPTurning()) { left = _NextWave();fallsAt = (left == 0) ? TAP_NEVER : TAPTime() + MOTOR_START + left;left = 0; }
    return count;
}

/**
 * @brief      How far through the tape it is.
 */
int TAPPosition(void) {
    if (kind == WAVES) return (size <= HEADER) ? 0 : (int)((int64_t)(position - HEADER) * 100 / (size - HEADER));
    if (kind == NONE) return 0;
    int files = 0,start,bytes;
    uint8_t name[16];
    while (_File(files,&start,name,&bytes) != NULL) files++;
    return (files == 0) ? 0 : position * 50 / files;
}

/**
 * @brief      Put a tape in, or take it out.
 *
 * @return     false if it can't be used. Then there is none.
 */
bool TAPInsert(const char *path) {
    static const int clocks[4] = { 985248,1022727,1022727,1023440 };                // PAL, NTSC, the old NTSC, and PAL-N
    TAPPlay(false);
    if (tape != NULL) free(tape);
    tape = NULL;kind = NONE;size = position = 0;where[0] = '\0';left = 0;
    if (path == NULL || path[0] == '\0') return true;
    char name[FS_MAXFILENAMESIZE+1];
    snprintf(name,sizeof(name),"%s",path);
    const int32_t h = FSOpenMode(name,FSMODE_READ);
    if (h < 0) { LOG("Can't read %s",name);return false; }
    size = FSSize(h);
    #ifdef RUNTIME
    tape = (size > 2 && size <= MOST_TAPE) ? malloc(size) : NULL;
    #else
    tape = (size > 2 && size <= MOST_TAPE) ? heap_caps_malloc(size,MALLOC_CAP_SPIRAM) : NULL;
    #endif
    const bool ok = tape != NULL && FSRead(h,tape,size) == size;
    FSClose(h);
    const char *type = strrchr(name,'.');
    if (ok && size > HEADER && tape[12] <= 2 && (memcmp(tape,"C64-TAPE-RAW",12) == 0 || memcmp(tape,"C16-TAPE-RAW",12) == 0)) {
        kind = WAVES;version = tape[12];tapeClock = clocks[tape[14] & 3];
        if (tape[13] != 0) LOG("%s is for another computer",name);
    } else if (ok && size >= T64_HEADER + T64_ENTRY && memcmp(tape,"C64",3) == 0) kind = ARCHIVE;
    else if (ok && type != NULL && strcasecmp(type,".prg") == 0 && size <= 0x10002) kind = PROGRAM;
    if (kind == NONE) {
        LOG("%s isn't a tape",name);
        free(tape);tape = NULL;size = 0;
        return false;
    }
    strcpy(where,name);TAPRewind();
    LOG("Tape %s : %d bytes",name,size);
    return true;
}
