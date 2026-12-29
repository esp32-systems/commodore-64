// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      tape_module.h
//      Purpose :   The datasette (a 1530), with .tap, .t64 and .prg files as its tapes.
//      Date :      29th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************

#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "common_module.h"

#define TAP_NEVER       (INT64_MAX)

//      The tape, and the buttons
bool TAPInsert(const char *path);                                                   // Stopped, at its start. NULL or "" : take it out
const char *TAPWhere(void);                                                         // "" if there is none
void TAPPlay(bool pressed);                                                         // PLAY, or STOP
bool TAPPlayPressed(void);
void TAPRewind(void);
int TAPPosition(void);                                                              // Percent
bool TAPHasWaves(void);                                                             // It is a .tap. The others are only files.
void TAPSetQuick(bool on);                                                          // As quick as it can be (the usual), or as a real one
bool TAPGetQuick(void);

//      The machine's. Times are cycles, and the machine says when it is by TAPTime().
void TAPReset(int clock);                                                           // It has been turned on. Its cycles a second
void TAPMotor(bool on);
bool TAPTurning(void);                                                              // PLAY is pressed, and the motor is on.
int64_t TAPNext(void);                                                              // When the FLAG line next falls
void TAPStep(void);                                                                 // It has : on to the next wave
int TAPReadBlock(uint8_t *to,int most,int wanted);                                  // The KERNAL's next block of this size, at once. 0 if there isn't one
int TAPShortWave(void);                                                             // How long its short waves were, in cycles

int64_t TAPTime(void);
void TAPButtonChanged(void);                                                        // (From the machine : PLAY has gone down, or up.)
