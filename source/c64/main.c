// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      main.c
//      Purpose :   The Commodore 64.
//      Date :      24th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      In the runtime, these options can be given (help.txt has them too) :
//
//          -pal -ntsc          50Hz, or 60Hz
//          -start <file>       A program, tape, disk or cartridge, on the storage : started
//          -tape <file>        A tape (.tap, .t64 or .prg), on the storage. LOAD presses PLAY
//          -slowtape           Tapes load as slowly as real ones
//          -cart <path>        A cartridge
//          -reu <K>            A RAM Expansion Unit : 128, 256, 512, and so on to 16384
//          -turbo              The 6510 as fast as it will go
//          -slowdrive          The 1541 loads as slowly as a real one, LOAD too
//          -fastdrive          Drive 8 isn't a 1541, so is faster
//          -8580               The newer SID
//          -8521               The newer CIAs
//          -8 -9 -10 -11 <what>  What is in that drive : a D64, D71 or D81, or a directory, on the storage
//          -speed <n>          Run at n times the speed, 1-16 ; 0 is flat out
//          -frames <n>         Run for n frames, then close
//          -screenshot <file>  Save the display (a PPM file on the PC) when it closes
//          -dump <file>        Save the RAM, all 64K, when it closes
//          -debug              Start stopped, in the debugger (Scroll Lock)
//          -load <file>        A program (from the PC, not the storage) : loaded and run
//          -type <text>        Type this once BASIC is ready. \n is RETURN
//

#include "c64.h"
#include "c64_machine.h"
#include "vic_module.h"
#include "cia_module.h"
#include "control_module.h"
#include "drives_module.h"
#include "input.h"
#include "sid_module.h"
#include "tape_module.h"
#include "menu.h"
#include <string.h>
#include <stdlib.h>
#ifdef CPU_DEBUGGER
#include "cpu_debugger.h"
#endif
#ifndef RUNTIME
#include "esp_heap_caps.h"
#endif

#define FLAT_OUT_US     (14000)
#define READY_FRAMES    (180)                                                       // BASIC is, by then

static ROMFILE roms[C64_ROMS + 1] = {                                              // In C64ROM's order
    { "basic-901226-01.bin",0x2000 },{ "kernal-901227-03.bin",0x2000 },{ "chargen-901225-01.bin",0x1000 },
    { "dos1541-325302-01+901229-05.bin",0x4000 },{ NULL }
};

static int speed = -1;
static const char *disks[DRV_UNITS];
static uint32_t framesWanted = 0;
static const char *pictureFile = NULL,*dumpFile = NULL,*typeText = NULL,*loadFile = NULL;
static const char *cartridge = NULL,*tape = NULL,*startFile = NULL;

static void _Options(void) {
    for (int i = 0;i < COMArgumentCount();i++) {
        const char *option = COMArgument(i),*value = COMArgument(i + 1);
        if (strcmp(option,"-pal") == 0) C64SetHertz(50);
        if (strcmp(option,"-ntsc") == 0) C64SetHertz(60);
        #ifdef CPU_DEBUGGER
        if (strcmp(option,"-debug") == 0) DBGStartStopped();
        #endif
        if (strcmp(option,"-slowdrive") == 0) C64Set1541Loading(C64_LOAD_REAL);
        if (strcmp(option,"-fastdrive") == 0) C64SetReal1541(false);
        if (strcmp(option,"-slowtape") == 0) TAPSetQuick(false);
        if (strcmp(option,"-8580") == 0) SETSet8580(1);
        if (strcmp(option,"-8521") == 0) CIASet8521(true);
        if (strcmp(option,"-turbo") == 0) C64SetTurbo(true);
        if (value == NULL) continue;
        if (option[0] == '-' && atoi(option + 1) >= 8 && atoi(option + 1) < 8 + DRV_UNITS) disks[atoi(option + 1) - 8] = value;
        if (strcmp(option,"-cart") == 0) cartridge = value;
        if (strcmp(option,"-tape") == 0) tape = value;
        if (strcmp(option,"-reu") == 0) REUSetSize(atoi(value));
        if (strcmp(option,"-start") == 0) startFile = value;
        if (strcmp(option,"-speed") == 0) speed = atoi(value);
        if (strcmp(option,"-frames") == 0) framesWanted = atoi(value);
        if (strcmp(option,"-screenshot") == 0) pictureFile = value;
        if (strcmp(option,"-dump") == 0) dumpFile = value;
        if (strcmp(option,"-type") == 0) typeText = value;
        if (strcmp(option,"-load") == 0) loadFile = value;
    }
}

static bool _SavePicture(void) {
    FILE *f = fopen(pictureFile,"wb");
    if (f == NULL) { LOG("Can't write %s",pictureFile);return false; }
    VIDRedraw();C64RunFrame(true);
    fprintf(f,"P6\n%d %d\n255\n",DSP_WIDTH,DSP_HEIGHT);
    const uint8_t *p = DSPGetFrameBuffer();
    for (int i = 0;i < DSP_WIDTH * DSP_HEIGHT;i++,p += 3) { fputc(p[2],f);fputc(p[1],f);fputc(p[0],f); }
    return fclose(f) == 0;
}

static bool _SaveMemory(void) {
    FILE *f = fopen(dumpFile,"wb");
    if (f == NULL) { LOG("Can't write %s",dumpFile);return false; }
    fwrite(c64Memory.ram,1,0x10000,f);
    return fclose(f) == 0;
}

#ifdef CPU_DEBUGGER
static uint8_t _ReadPage(int page,uint16_t a) { return c64Memory.ram[a]; }        // (The RAM, under the ROMs)

/**
 * @brief      The machine's own part of the debugger's screen. Cycles are 1MHz ones, since the frame began.
 */
static void _Information(int item,const char **name,char *value) {
    static const char *names[] = { "LIN","CYC","D11","D16","D18","PRT","DD0","EXR","GAM" };
    *name = names[item];
    switch (item) {
        case 0:     sprintf(value,"%d",vic.raster);break;
        case 1:     sprintf(value,"%d",C64FrameCycle());break;
        case 2:     sprintf(value,"%02X",vic.reg[0x11]);break;
        case 3:     sprintf(value,"%02X",vic.reg[0x16]);break;
        case 4:     sprintf(value,"%02X",vic.reg[0x18]);break;
        case 5:     sprintf(value,"%02X",MEMPort());break;
        case 6:     sprintf(value,"%02X",CIAOutA(&cia2));break;
        case 7:     sprintf(value,"%d",!c64Cartridge.exrom);break;
        case 8:     sprintf(value,"%d",!c64Cartridge.game);break;
    }
}
#endif

static void _Type(void) {
    char *text = strdup(typeText),*to = text;
    for (const char *p = typeText;*p != '\0';p++) if (p[0] == '\\' && p[1] == 'n') { *to++ = '\n';p++; } else *to++ = *p;
    *to = '\0';
    KEYType(text);
    free(text);typeText = NULL;
}

/**
 * @brief      Load a program that is on the PC, and run it.
 */
static void _Load(void) {
    FILE *f = fopen(loadFile,"rb");
    static uint8_t data[0x10040];
    const int size = (f == NULL) ? 0 : (int)fread(data,1,sizeof(data),f);
    if (f != NULL) fclose(f);
    if (!PRGRun(data,size)) LOG("%s can't be loaded",loadFile);
}

int MAINPROGRAM(void) {
    STGInitialise();SETReadDisplay();                                               // (It says what the display is.)
    DSPInitialise();
    HIDInitialise();
    SNDInitialise();
    NETInitialise();
    if (!C64Initialise()) { LOG("Not enough memory");return 1; }
    CTLSetWaiting(true);
    if (!ROMLoad("commodore-64",roms,CTLUpdate)) return 1;
    C64SetROMs(roms);
    for (int i = 0;i < C64_ROMS;i++) if (i != ROM_1541) ROMFree(&roms[i]);
    CTLSetWaiting(false);
    if (SIDInitialise(SNDGetSampleFrequency())) SNDSetSource(SIDFill);
    INPInitialise();
    DRVReset();
    SETSetVolume(SETGetVolume());
    SETLoad();
    #ifdef CPU_DEBUGGER
    DBGSetMachine(MEMPeek,_Information,C64Reset);
    DBGSetPages(_ReadPage,1,0);
    DBGSetIdle(CTLUpdate);                                                          // Commands work in it too.
    #endif
    _Options();
    if (cartridge != NULL && !CARInsert(cartridge)) LOG("%s can't be used as a cartridge",cartridge);
    for (int i = 0;i < DRV_UNITS;i++) if (disks[i] != NULL) DRVInsert(i,disks[i]);
    if (tape != NULL) TAPInsert(tape);
    C64Reset();
    if (startFile != NULL && !PRGRunFile(startFile)) LOG("%s can't be started",startFile);
    if (loadFile != NULL) _Load();
    if (speed >= 0) C64SetSpeed(speed);
    #ifndef RUNTIME
    LOG("Internal memory : %d free, %d of it for DMA",(int)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
        (int)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA));
    #endif
    LOG("Commodore 64 started");
    C64STATISTICS *s = C64GetStatistics(),last = *s;
    while (COMAppRunning()) {
        const uint64_t from = COMClockMicroseconds();
        bool enough = false;
        CTLUpdate();
        if (MENUpdate()) { COMUpdate();continue; }
        INPUpdate();
        while (C64Update()) {
            enough = framesWanted != 0 && s->frames >= framesWanted;
            if (typeText != NULL && s->frames >= READY_FRAMES) _Type();
            if (s->frames % 500 == 0 && framesWanted == 0) {
                LOG("%d%% busy, %d of 500 drawn, %dus out of step",(int)((s->busy - last.busy) / (500 * 200)),(int)(s->drawn - last.drawn),s->outOfStep);
                last = *s;
            }
            if (enough || (C64GetSpeed() != 0 && !C64IsLoading()) || COMClockMicroseconds() - from >= FLAT_OUT_US) break;
        }
        if (enough) break;
        COMUpdate();
    }
    if (pictureFile != NULL && !_SavePicture()) return 1;
    if (dumpFile != NULL && !_SaveMemory()) return 1;
    return 0;
}
