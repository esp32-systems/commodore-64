// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      c64_video.c
//      Purpose :   Showing the VIC's picture, on core 1.
//      Date :      24th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      Core 0 queues a copy of each line's VICLINE as it ends, and core 1 draws it. The PC draws it at once.
//      A line the same as what is in the frame buffer already isn't drawn. (There are three, used in turn.)
//
//      Its 384 x 240 is shown 3 x 3, so 1152 x 720 in the middle of 1280 x 720.
//

#include <string.h>
#include <stdlib.h>
#include <stddef.h>
#include "common_module.h"
#include "display_module.h"
#include "c64_machine.h"
#include "vic_module.h"
#ifndef RUNTIME
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_heap_caps.h"
#endif

#define LEFT            ((DSP_WIDTH - VIC_WIDTH * 3) / 2 * DSP_BYTES_PER_PIXEL)

static bool drawing = false;
#define ALL             ((1 << DSP_BUFFERS) - 1)
static int redraw = ALL;                                                            // A bit for each frame buffer to be drawn all again
static VICLINE *lines;                                                              // What is in each frame buffer
static bool *wasOpen;                                                               // The side border is off after a line

static void *_Allocate(int size,bool internal) {
    #ifdef RUNTIME
    return calloc(1,size);
    #else
    return heap_caps_calloc(1,size,MALLOC_CAP_8BIT | (internal ? MALLOC_CAP_INTERNAL : MALLOC_CAP_SPIRAM));
    #endif
}

static inline int _Size(const VICLINE *l) { return offsetof(VICLINE,change) + l->changes * sizeof(l->change[0]); }

/**
 * @brief      Draw a line, if it isn't what is there already.
 */
static void KEEPINRAM(_Draw)(const VICLINE *l,int y) {
    static bool all = false,sideChanged = false;
    static VICLINE *seen;                                                           // This frame buffer's
    static bool *sideOpen;
    if (y == 0) {
        const int n = DSPStartFrame();
        seen = lines + n * VIC_HEIGHT;sideOpen = wasOpen + n * VIC_HEIGHT;
        all = (__atomic_fetch_and(&redraw,~(1 << n),__ATOMIC_SEQ_CST) >> n) & 1;
        sideChanged = false;
    }
    if (seen == NULL) return;                                                       // (Not from the top)
    const int size = _Size(l);
    if (!all && !sideChanged && memcmp(&seen[y],l,size) == 0) return;
    memcpy(&seen[y],l,size);
    bool open = (y > 0) ? sideOpen[y - 1] : false;
    uint8_t *buffer = DSPRowBuffer();
    VICDraw(l,(uint32_t *)(buffer + LEFT),&open);
    sideChanged = open != sideOpen[y];sideOpen[y] = open;
    DSPRowOutput(buffer,LEFT,VIC_WIDTH * 3 * DSP_BYTES_PER_PIXEL,y * 3,3);
}

static void KEEPINRAM(_Do)(const VICLINE *l) {
    const int y = l->line - VIC_TOP;
    _Draw(l,y);
    if (y == VIC_HEIGHT - 1) DSPShowFrame();
}

// *******************************************************************************************
//
//                                          The queue
//
// *******************************************************************************************

#ifdef RUNTIME

static bool _QueueInitialise(void) { return true; }
static void _Queue(const VICLINE *l) { _Do(l); }
bool VIDReady(void) { return true; }
void VIDFlush(void) { }

#else

#define JOBS_MOST       (128)                                                       // Powers of 2
#define JOBS_LEAST      (32)
#define LEAVE_FREE      (24 * 1024)                                                 // Of what DMA can use, for the SD card, the 1541 and so on
#define WAKE_AT         (8)                                                         // Waking the task costs more than queueing.
#define VIDEO_CORE      (1)
#define VIDEO_PRIORITY  (3)                                                         // Below the sound's and USB's

static VICLINE *jobs;
static int jobCount = JOBS_MOST;
static uint32_t added = 0,taken = 0;                                                // Ever
static bool sleeping = false;
static TaskHandle_t task = NULL;

#define GET(v)      __atomic_load_n(&(v),__ATOMIC_SEQ_CST)
#define SET(v,n)    __atomic_store_n(&(v),n,__ATOMIC_SEQ_CST)

static void KEEPINRAM(_Task)(void *arg) {
    while (true) {
        while (taken != GET(added)) { _Do(&jobs[taken % jobCount]);SET(taken,taken + 1); }
        SET(sleeping,true);                                                         // None : sleep, unless one came just now
        if (taken == GET(added)) ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
        SET(sleeping,false);
    }
}

static void KEEPINRAM(_Wake)(void) { if (GET(sleeping)) xTaskNotifyGive(task); }

static void KEEPINRAM(_Queue)(const VICLINE *l) {
    if (added - GET(taken) >= jobCount) { _Wake();while (added - GET(taken) >= jobCount) { } }
    memcpy(&jobs[added % jobCount],l,_Size(l));
    SET(added,added + 1);
    if (l->line == VIC_TOP + VIC_HEIGHT - 1 || l->line == C64_LINES - 1 || added - GET(taken) >= WAKE_AT) _Wake();
}

static bool KEEPINRAM(_IsEmpty)(void) { return GET(taken) == GET(added); }

/**
 * @brief      A frame can be begun. With three buffers the end of the one before can still be waiting to be drawn, so one
 *             that takes too long doesn't cost another.
 */
bool KEEPINRAM(VIDReady)(void) {
    if (DSPGetBuffers() == 1) return _IsEmpty();
    return (int)(GET(added) - GET(taken)) < jobCount && !DSPIsWaiting();
}

/**
 * @brief      Wait until everything queued is drawn, as the frame buffer is wanted.
 */
void VIDFlush(void) {
    if (xTaskGetCurrentTaskHandle() == task) return;                                // (It is the drawing that wants it.)
    _Wake();
    while (!_IsEmpty()) vTaskDelay(1);
}

static bool _QueueInitialise(void) {
    const int together = heap_caps_get_largest_free_block(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    const int spare = heap_caps_get_free_size(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL) - LEAVE_FREE;
    const int space = (together < spare) ? together : spare;
    while (jobCount > JOBS_LEAST && jobCount * (int)sizeof(VICLINE) > space) jobCount /= 2;
    jobs = _Allocate(jobCount * sizeof(VICLINE),true);
    const bool internal = jobs != NULL;
    if (!internal) { jobCount = JOBS_MOST;jobs = _Allocate(jobCount * sizeof(VICLINE),false); }
    LOG("The video queue is %d lines of %d bytes, in %s memory. %d is free for DMA",jobCount,(int)sizeof(VICLINE),internal ? "internal" : "external",
        (int)heap_caps_get_free_size(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL));
    if (jobs == NULL) return false;
    xTaskCreatePinnedToCore(_Task,"video",4096,NULL,VIDEO_PRIORITY,&task,VIDEO_CORE);
    DSPSetWait(VIDFlush);
    return true;
}

#endif

// *******************************************************************************************
//
//                                      What the machine calls
//
// *******************************************************************************************

bool VIDInitialise(void) {
    lines = _Allocate(DSP_BUFFERS * VIC_HEIGHT * sizeof(VICLINE),false);wasOpen = _Allocate(DSP_BUFFERS * VIC_HEIGHT * sizeof(bool),true);
    return lines != NULL && wasOpen != NULL && _QueueInitialise();
}

void VIDRedraw(void) { __atomic_store_n(&redraw,ALL,__ATOMIC_SEQ_CST); }

void VIDStartFrame(bool draw) { drawing = draw; }

void KEEPINRAM(VIDEndLine)(int line) {
    if (!drawing) return;
    if (line + C64_LINES < VIC_TOP + VIC_HEIGHT) { line += C64_LINES;vic.now->line = line; } // At 60Hz, the bottom's last lines
    if (line >= VIC_TOP && line < VIC_TOP + VIC_HEIGHT) _Queue(vic.now);            // are numbered from 0.
}

void VIDEndFrame(void) { drawing = false; }
