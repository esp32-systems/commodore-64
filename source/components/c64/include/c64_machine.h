// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      c64_machine.h
//      Purpose :   The C64 : its chips, its clock, and running it.
//      Date :      29th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************

#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "c64_memory.h"
#include "roms_module.h"

typedef struct {
    int clock,line,lines;                                                           // Cycles a second, and in a line. Lines
    int sprites;                                                                    // How much later sprites are fetched
} C64TIMING;
extern C64TIMING c64Timing;                                                       // PAL's (50Hz), or NTSC's (60Hz)

#define C64_CLOCK      (c64Timing.clock)
#define C64_LINE       (c64Timing.line)
#define C64_LINES      (c64Timing.lines)
#define C64_FRAME      (C64_LINE * C64_LINES)

#define C64_MAX_SPEED  (16)
//      The ROMs, in the order that C64SetROMs() has them
typedef enum { ROM_BASIC,ROM_KERNAL,ROM_CHARACTERS,ROM_1541,C64_ROMS } C64ROM;

typedef struct {
    uint64_t cycles,busy;                                                           // CPU cycles, and microseconds
    uint32_t frames,drawn;
    int longest;                                                                    // Of the frames : microseconds
    int late,notReady;                                                              // Frames not drawn as it was late, or as the last was still being drawn
    int outOfStep;                                                                  // With the display, microseconds. -1 : not kept
} C64STATISTICS;

//      c64_machine.c
void C64SetReal1541(bool on);                                                       // Have one, for a disk image in drive 8
bool C64GetReal1541(void);
enum { C64_LOAD_REAL,C64_LOAD_QUICK,C64_LOAD_FLAT_OUT };                            // Its speed : a real one's, or LOAD is quick, or
void C64Set1541Loading(int how);                                                    // also everything is flat out while it is used
int C64Get1541Loading(void);
bool C64IsLoading(void);                                                            // It is to be flat out, for a disk or tape
void C64TapeChanged(void);                                                          // It is in, or out, or loads in another way
void C64DiskChanged(void);                                                         // What is in drive 8 is something else
bool C64Initialise(void);                                                          // Early, for its memory. false if there isn't enough
void C64SetROMs(const ROMFILE *roms);                                              // Then these, in C64ROM's order, before C64Reset()
void C64Reset(void);
void C64SetHertz(int hertz);                                                       // 50 or 60, from the next reset
int C64GetHertz(void);
void C64RunFrame(bool draw);
int64_t C64Clock(void);                                                            // Cycles of the 1MHz clock, since the start
void C64PressNMI(void);
void C64SetTurbo(bool on);
bool C64GetTurbo(void);
bool C64IsTurbo(void);                                                              // It is in turbo now
void C64AdjustTurbo(int taken,int most);
uint8_t C64ReadIO(uint16_t a);                                                     // For the debugger and control.py
void C64WriteIO(uint16_t a,uint8_t d);

//      c64_run.c
bool C64Update(void);                                                              // Run a frame, if it is time. true if it did
void C64SetSpeed(int times);                                                       // Times real speed, 0 for flat out
int C64GetSpeed(void);
void C64Pause(bool on);
bool C64IsPaused(void);
void C64RunFrames(uint32_t frames);                                                // Run some, then pause
uint32_t C64FramesLeft(void);
void C64DrawNextFrame(void);
C64STATISTICS *C64GetStatistics(void);
int C64FrameCycle(void);                                                           // Cycles since the frame began

//      c64_cartridge.c
bool CARInsert(const char *path);                                                   // "" for none. Then restart the machine
void CARRemove(void);
const char *CARWhere(void);                                                         // "" if there is none
void CARReset(void);
int CARRead(uint16_t a);                                                            // $DE00-$DFFF, -1 for nothing
bool CARWrite(uint16_t a,uint8_t d);
bool CARFreeze(void);                                                               // Its button, if it has one
void CARLine(void);

//      c64_reu.c
extern bool reuPresent,reuActive;                                                   // There is one, and it is copying
void REUSetSize(int k);                                                             // 0 for none, or 128 to 16384, from the next reset
int REUGetSize(void);
void REUReset(void);
uint8_t REURead(uint16_t a);                                                        // $DF00-$DFFF
void REUWrite(uint16_t a,uint8_t d);
void REUWritten(void);                                                              // $FF00 has been
bool REUCycle(bool *wrote);
void REUFinish(void);
void REUStarted(void);                                                              // These two are c64_machine.c's.
void REUInterrupt(bool on);

//      c64_program.c
bool PRGRunFile(const char *path);                                                  // Restart, and start whatever it has. On the storage
bool PRGRun(const uint8_t *data,int size);                                          // The same for a program : a .prg or .p00
bool PRGCanRun(const char *name);                                                   // Its name's end is one that PRGRunFile() knows
bool PRGIsStarting(void);                                                           // It is still waiting for BASIC.
void PRGCancel(void);                                                               // (C64Reset() does.)
void PRGUpdate(void);                                                               // Once a frame

//      c64_keyboard.c
void KEYUpdate(void);                                                               // Once a frame
void KEYWaitForRelease(void);                                                       // Not the keys that are down now
uint8_t KEYReadA(uint8_t a,uint8_t b);                                              // CIA 1's ports, from what they put out
uint8_t KEYReadB(uint8_t a,uint8_t b);
bool KEYRestore(void);
void KEYTapRestore(void);
void KEYType(const char *text);
bool KEYIsTyping(void);
bool KEYIsWaiting(void);                                                            // BASIC, or INPUT, wants a key.
void KEYSetJoystick(int port,uint8_t bits);                                         // 0 port 1, 1 port 2. Clear is pressed
void KEYHoldJoystick(int port,uint8_t bits);                                        // As well as those. Set is pressed
void KEYSetMouse(int port,int x,int y,bool left,bool right);                        // After those. -1 for none
uint8_t KEYReadPaddle(int axis,int select);

//      c64_video.c
bool VIDInitialise(void);
bool VIDReady(void);                                                                // There is room for another frame
void VIDFlush(void);                                                                // Wait until all that was queued is drawn
void VIDRedraw(void);                                                               // Draw lines that haven't changed too
void VIDStartFrame(bool draw);
void VIDEndLine(int line);
void VIDEndFrame(void);
