// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      control.c
//      Purpose :   Control of the C64 from the PC, over the serial link.
//      Date :      24th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      A program on the PC (source/scripts/control.py) sends commands over the serial
//      link : on the board the USB-C port the log uses, in the runtime a TCP port (-control).
//      They are done by CTLUpdate(), between the C64's frames.
//
//      A command is a line of text : a word, then its arguments, separated by spaces. Every
//      number, and every name or data, is in hex (names and data as two digits a byte), so
//      nothing needs quoting. The reply is a line : "OK", perhaps followed by a space and
//      the answer, or "ERR" and a message.
//
//      HELLO                       Start : the log is turned off. OK C64CONTROL <version>
//      BYE                         End : the log is turned on again (also after 10s silence).
//      STATUS                      OK <paused> <frames left to run> <frame count>
//      DIR <dir>                   OK <entries> : each <D or F>:<size>:<name>, comma separated
//      READ <file> <offset> <n>    OK <data> : up to n bytes (n up to 4096) from offset
//      WRITE <file> <offset> <data>   Write into an existing file (extending it at its end)
//      ZERO <file> <offset> <n>    Write zeros, as WRITE
//      CREATE <file>               A new empty file (replacing any)
//      DELETE <file>               Delete a file, or an empty directory
//      RENAME <old> <new>
//      MKDIR <dir>
//      REGS                        OK then A X Y S P PC, and what $0001 puts out
//      SETREG <reg> <value>        One of those
//      PEEK <address> <n>          OK <data> : up to 4096 bytes, as the 6510 sees them now, but not the chips
//      POKE <address> <data>
//      IO <address> [<data>]       OK <data> : a chip's register, read (which can change it), or written
//      RAM <address> <n>           OK <data> : the RAM, whatever is over it
//      NMI                         Press RESTORE
//      RESET                       As if it is turned off and on
//      TURBO [<n>]                 OK <n> : 0 or 1
//      TYPE <text>                 Type it, as the C64 has its keys
//      CARTRIDGE [<name>]          OK <name> : what is in, or put one in, or - for none. Then RESET
//      DISPLAY [1|3]               How drawing has kept up since the last one (DSPTIMING, and the frames), or use so many frame buffers
//      FREEZE                      Press the cartridge's button, if it has one
//      TAPE [<name>] [0-2]         OK <percent> <1 PLAY is down, 2 turning> <name> : the tape, or put one in, or - for
//                                  none. 0 is STOP, 1 PLAY and 2 rewinds it
//      START <file>                Restart, and start whatever it has : a program, tape, disk or cartridge
//      SCREEN                      OK <data> : the screen, 1000 bytes, as the VIC sees it
//      DISK <unit> [<name>]        OK <name> : what is in a drive (8 to B) : an image, or a directory
//      1541                        OK <n> : its half track, 100 motor, 200 asleep, 400 there is one, and its PC
//      PAUSE, RESUME               Stop and start the C64
//      RUN <frames>                Run that many frames, then pause
//      SPEED [n]                   OK <n> : times real speed, 0 flat out
//      KEYS <modifiers> [codes]    Hold these USB keys (hex pairs, 6 at most), until the next KEYS
//      NETWORK [<in>]              OK <state> <address> : 0 off, 1 broken, 2 no cable, 3 no address,
//                                  4 ready. <in> 0 pretends that the cable is out, 1 in
//      REPORT <type> <id> <data>   Pretend that a USB device sent this : D (its descriptor), G
//                                  (a pad), U (unplugged) or M (mouse). id is its VID and PID
//      STATS                       OK <us> <cycles> <us busy> <frames> <drawn> <free memory>
//      PICTURE <file>              The display, a third of the size, to a .ppm on the PC (the PC only)
//      BRANCH <frames> <file> <n>  Run that many frames more than once, from here, each with another joystick held : none, then
//                                  left, right, up and down in port 2, then in port 1 : the first n of them. The last
//                                  picture of each is <file>0.ppm and so on. This one doesn't move on (not on Windows)
//      SOUND                       OK <data> : the last 10ms played, 16 bit samples, left, right
//      TASKS                       OK <name>:<core>:<us>, ... since the last TASKS (the board)
//      LINE <y>                    OK <count><colour>... : a line of the display (720), count 3
//                                  digits, colour 6 (red, green, blue) ; or = as the one above
//

#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#if defined(RUNTIME) && !defined(_WIN32)
#include <stdio.h>
#include <unistd.h>
#include <sys/wait.h>
#endif
#include "control_module.h"
#include "hid_module.h"
#include "hid_module_local.h"
#include "c64_machine.h"
#include "drives_module.h"
#include "tape_module.h"
#include "drive1541_module.h"
#include "network_module.h"
#include "keyboard_module.h"
#include "sound_module.h"
#include "storage_module.h"
#include "display_module.h"
#include "cia_module.h"
#include "vic_module.h"

#define VERSION         (1)
#define MAX_REPORT      (512)                                                       // and a USB report
#define MAX_DATA        (4096)                                                      // Bytes a command or reply carries
#define LINE_SIZE       (DSP_WIDTH * 9 + 64)                                        // (A LINE, with every pixel different)
#define TIMEOUT_MS      (10000)                                                     // Silence : the log comes back.
#define TIME_SLICE_MS   (20)                                                        // Longest CTLUpdate() runs for

static char *command = NULL;                                                        // The line coming in
static int commandLength = 0;
static char *reply;                                                                 // The line going out
static uint8_t *data;                                                               // (These are malloced : in PSRAM on the board.)
static bool connected = false;
static uint32_t lastCommand;

// *******************************************************************************************
//
//                                      Arguments
//
// *******************************************************************************************

static char *arguments[4];
static int argumentCount;

static bool waiting = false;                                                        // For the ROMs : there is no machine
#include "control_shared.h"

// *******************************************************************************************
//
//                                      C64 commands
//
// *******************************************************************************************

static void _Registers(void) {
    const uint8_t values[] = { cpu6510.a,cpu6510.x,cpu6510.y,cpu6510.s,cpu6510.p };
    _Reply("OK");
    for (int i = 0;i < 5;i++) _AddText(" %02X",values[i]);
    _AddText(" %04X",cpu6510.pc);
    _AddText(" %02X",MEMPort());
}

static void _SetRegister(void) {
    static const struct { const char *name;uint8_t *value; } bytes[] = {
        { "A",&cpu6510.a },{ "X",&cpu6510.x },{ "Y",&cpu6510.y },{ "S",&cpu6510.s },{ "P",&cpu6510.p }
    };
    uint32_t value;
    if (argumentCount < 3 || !_Number(2,&value)) { _Error("arguments",0);return; }
    char *r = arguments[1];
    for (char *p = r;*p != '\0';p++) *p = toupper(*p);
    bool found = false;
    for (int i = 0;i < 5;i++) if (strcmp(r,bytes[i].name) == 0) { *bytes[i].value = value;found = true; }
    if (strcmp(r,"PC") == 0) { cpu6510.pc = value;cpu6510.jammed = false;found = true; }
    if (found) _Reply("OK"); else _Error("register",0);
}

static void _Peek(void) {
    uint32_t address,count;
    if (!_Number(1,&address) || !_Number(2,&count) || count > MAX_DATA) { _Error("arguments",0);return; }
    for (uint32_t i = 0;i < count;i++) data[i] = MEMPeek(address + i);
    _Reply("OK ");
    _AddHex(data,count);
}

static void _Poke(void) {
    uint32_t address;
    int count = _Bytes(2,data,MAX_DATA);
    if (!_Number(1,&address) || count < 0) { _Error("arguments",0);return; }
    for (int i = 0;i < count;i++) MEMPoke(address + i,data[i]);
    _Reply("OK");
}

static void _IO(void) {
    uint32_t address,value;
    if (!_Number(1,&address)) { _Error("arguments",0);return; }
    if (argumentCount > 2) {
        if (!_Number(2,&value)) { _Error("arguments",0);return; }
        C64WriteIO(address,value);_Reply("OK");
    } else { _Reply("OK");_AddText(" %02X",C64ReadIO(address)); }
}

static void _RAM(void) {
    uint32_t offset,count;
    if (!_Number(1,&offset) || !_Number(2,&count) || count > MAX_DATA) { _Error("arguments",0);return; }
    for (uint32_t i = 0;i < count;i++) data[i] = c64Memory.ram[(offset + i) & 0xFFFF];
    _Reply("OK ");
    _AddHex(data,count);
}

static void _Turbo(void) {
    uint32_t n;
    if (_Number(1,&n)) C64SetTurbo(n != 0);
    _Reply("OK");_AddText(" %X",C64GetTurbo());
}

/**
 * @brief      MOUSE dx dy buttons : as if it had moved. dx and dy are 16 bits, signed.
 */
static void _Mouse(void) {
    uint32_t x = 0,y = 0,b = 0;
    if (!_Number(1,&x) || !_Number(2,&y)) { _Error("arguments",0);return; }
    _Number(3,&b);
    uint8_t report[9] = { x,x >> 8,y,y >> 8,0,0,b & 1,(b >> 1) & 1,(b >> 2) & 1 };
    USBREPORT r = { .type = 'M',.data = report,.length = sizeof(report) };
    HIDProcessMouseReport(&r);
    _Reply("OK");
}

/**
 * @brief      JOYSTICK port bits : hold a joystick, 1 or 2. 1 up, 2 down, 4 left, 8 right, 10 fire ; 0 lets go.
 */
static void _Joystick(void) {
    uint32_t port,bits;
    if (!_Number(1,&port) || !_Number(2,&bits) || port < 1 || port > 2 || bits > 0x1F) { _Error("arguments",0);return; }
    KEYHoldJoystick(port - 1,bits);
    _Reply("OK");
}

#if defined(RUNTIME) && !defined(_WIN32)
/**
 * @brief      The display as it is now, a third of the size : each of the C64's pixels once.
 */
static bool _WritePicture(const char *name) {
    FILE *f = fopen(name,"wb");
    if (f == NULL) return false;
    fprintf(f,"P6\n%d %d\n255\n",DSP_WIDTH / 3,DSP_HEIGHT / 3);
    for (int y = 1;y < DSP_HEIGHT / 3 * 3;y += 3) {
        const uint8_t *p = (const uint8_t *)DSPGetFrameBuffer() + y * DSP_WIDTH * 3 + 3;
        for (int x = 0;x < DSP_WIDTH / 3;x++,p += 9) { fputc(p[2],f);fputc(p[1],f);fputc(p[0],f); }
    }
    return fclose(f) == 0;
}

static void _Picture(void) {
    char name[FS_MAXFILENAMESIZE+1];
    if (!_Name(1,name)) { _Error("arguments",0);return; }
    VIDRedraw();C64RunFrame(true);
    if (_WritePicture(name)) _Reply("OK"); else _Error("file",0);
}

static void _Branch(void) {
    static const uint8_t held[] = { 0,0x14,0x18,0x11,0x12,0x04,0x08,0x01,0x02 };    // The direction, and $10 for port 2
    char name[FS_MAXFILENAMESIZE+1],full[FS_MAXFILENAMESIZE+16];
    uint32_t frames,count;
    if (!_Number(1,&frames) || !_Name(2,name) || !_Number(3,&count) || count > sizeof(held)) { _Error("arguments",0);return; }
    fflush(NULL);
    for (uint32_t i = 0;i < count;i++) {
        const pid_t child = fork();
        if (child < 0) { _Error("fork",0);return; }
        if (child == 0) {
            KEYHoldJoystick((held[i] & 0x10) ? 1 : 0,held[i] & 0x0F);
            KEYSetJoystick(0,0xFF);KEYSetJoystick(1,0xFF);                          // (The main loop would.)
            for (uint32_t n = 0;n + 1 < frames;n++) C64RunFrame(false);
            VIDRedraw();C64RunFrame(true);
            snprintf(full,sizeof(full),"%s%d.ppm",name,(int)i);
            _exit(_WritePicture(full) ? 0 : 1);
        }
        int status;
        waitpid(child,&status,0);
    }
    _Reply("OK");
}
#endif

static void _Type(void) {
    int count = _Bytes(1,data,MAX_DATA - 1);
    if (count < 0) { _Error("arguments",0);return; }
    data[count] = '\0';
    KEYType((char *)data);
    _Reply("OK");
}

static void _Display(void) {
    uint32_t n;
    DSPTIMING t;
    if (argumentCount > 1) {
        if (!_Number(1,&n) || (n != 1 && n != 3)) { _Error("arguments",0);return; }
        VIDFlush();DSPSetBuffers(n);VIDRedraw();
    }
    DSPGetTiming(&t);
    _Reply("OK");
    C64STATISTICS *s = C64GetStatistics();
    const int values[] = { t.buffers,t.frames,t.longest,t.lateLines,t.margin,t.worstLine,t.repeated,t.missed,t.spare,s->longest,s->late,s->notReady };
    s->longest = s->late = s->notReady = 0;
    for (int i = 0;i < 12;i++) _AddText(" %d",values[i]);
}

static void _Speed(void) {
    uint32_t n;
    if (argumentCount > 1) {
        if (!_Number(1,&n) || n > C64_MAX_SPEED) { _Error("arguments",0);return; }
        C64SetSpeed(n);
    }
    _Reply("OK");_AddText(" %X",C64GetSpeed());
}

static void _Run(void) {
    uint32_t frames;
    if (!_Number(1,&frames)) { _Error("arguments",0);return; }
    C64RunFrames(frames);
    C64DrawNextFrame();                                                            // (So a picture is of now.)
    _Reply("OK");
}

static void _Disk(void) {
    char name[FS_MAXFILENAMESIZE+1];
    uint32_t unit;
    if (!_Number(1,&unit) || unit < 8 || unit >= 8 + DRV_UNITS) { _Error("unit",0);return; }
    if (argumentCount > 2 && (!_Name(2,name) || !DRVInsert(unit - 8,name))) { _Error("open",0);return; }
    if (argumentCount > 2 && unit == 8) C64DiskChanged();
    _Reply("OK ");
    _AddHex((const uint8_t *)DRVWhere(unit - 8),strlen(DRVWhere(unit - 8)));
}

/**
 * @brief      CARTRIDGE [name] : what is in, or put one in ("-" for none). It doesn't restart the machine.
 */
static void _Cartridge(void) {
    char name[FS_MAXFILENAMESIZE+1];
    if (argumentCount > 1 && (!_Name(1,name) || !CARInsert((strcmp(name,"-") == 0) ? "" : name))) { _Error("open",0);return; }
    _Reply("OK ");
    _AddHex((const uint8_t *)CARWhere(),strlen(CARWhere()));
}

static void _Tape(void) {
    char name[FS_MAXFILENAMESIZE+1];
    uint32_t n;
    const int last = argumentCount - 1;
    const bool moves = argumentCount > 1 && strlen(arguments[last]) == 1;           // 0-2 : a name has two digits or more
    if (argumentCount > (moves ? 2 : 1)) {
        if (!_Name(1,name) || !TAPInsert((strcmp(name,"-") == 0) ? "" : name)) { C64TapeChanged();_Error("open",0);return; }
        C64TapeChanged();
    }
    if (moves && _Number(last,&n)) { if (n == 2) TAPRewind(); else TAPPlay(n == 1); }
    _Reply("OK");_AddText(" %X",TAPPosition());_AddText(" %X ",(TAPPlayPressed() ? 1 : 0) | (TAPTurning() ? 2 : 0));
    _AddHex((const uint8_t *)TAPWhere(),strlen(TAPWhere()));
}

static void _Start(void) {
    char name[FS_MAXFILENAMESIZE+1];
    if (!_Name(1,name) || !PRGRunFile(name)) { _Error("open",0);return; }
    _Reply("OK");
}

static void _Screen(void) {
    const int at = (~CIAOutA(&cia2) & 3) * 0x4000 + (vic.reg[0x18] >> 4) * 0x400;
    _Reply("OK ");
    _AddHex(c64Memory.ram + at,1000);
}

static void _Statistics(void) {
    const C64STATISTICS *s = C64GetStatistics();
    snprintf(reply,LINE_SIZE,"OK %llX %llX %llX %X %X %X",(unsigned long long)COMClockMicroseconds(),
             (unsigned long long)s->cycles,(unsigned long long)s->busy,(unsigned)s->frames,(unsigned)s->drawn,
             (unsigned)COMGetFreeSystemMemory());
}

// *******************************************************************************************
//
//                                      Commands
//
// *******************************************************************************************

static void _Execute(void) {
    argumentCount = 0;                                                              // Split into words.
    char *p = command;
    while (*p != '\0' && argumentCount < 4) {
        while (*p == ' ') p++;
        if (*p == '\0') break;
        arguments[argumentCount++] = p;
        while (*p != ' ' && *p != '\0') p++;
        if (*p == ' ') *p++ = '\0';
    }
    if (argumentCount == 0) return;                                                 // (Blank : no reply.)
    char *word = arguments[0];
    for (char *q = word;*q != '\0';q++) *q = toupper(*q);
    if (strcmp(word,"HELLO") == 0) {
        connected = true;COMSetLogging(false);
        snprintf(reply,LINE_SIZE,"OK C64CONTROL %d",VERSION);
    } else if (!connected) {                                                        // Anything else first : ignored.
        return;
    } else if (waiting && strcmp(word,"STATUS") == 0) { _Reply("OK 1 0 0");         // Paused
    } else if (waiting && !_IsForFiles(word)) { _Error("it is waiting for its ROMs",0);
    } else if (strcmp(word,"BYE") == 0) { _Reply("OK"); }
    else if (strcmp(word,"STATUS") == 0) { _Reply("OK");_AddText(" %d",C64IsPaused());_AddText(" %X",C64FramesLeft());_AddText(" %X",C64GetStatistics()->frames);_AddText(" %d",D41IsBusy()); }
    else if (strcmp(word,"REGS") == 0) _Registers();
    else if (strcmp(word,"SETREG") == 0) _SetRegister();
    else if (strcmp(word,"PEEK") == 0) _Peek();
    else if (strcmp(word,"POKE") == 0) _Poke();
    else if (strcmp(word,"RAM") == 0) _RAM();
    else if (strcmp(word,"IO") == 0) _IO();
    else if (strcmp(word,"TURBO") == 0) _Turbo();
    else if (strcmp(word,"TYPE") == 0) _Type();
    else if (strcmp(word,"MOUSE") == 0) _Mouse();
    else if (strcmp(word,"JOYSTICK") == 0) _Joystick();
    else if (strcmp(word,"NMI") == 0) { C64PressNMI();_Reply("OK"); }
    else if (strcmp(word,"RESET") == 0) { C64Reset();_Reply("OK"); }
    else if (strcmp(word,"DISK") == 0) _Disk();
    else if (strcmp(word,"TAPE") == 0) _Tape();
    else if (strcmp(word,"START") == 0) _Start();
    else if (strcmp(word,"SCREEN") == 0) _Screen();
    else if (strcmp(word,"CARTRIDGE") == 0) _Cartridge();
    else if (strcmp(word,"DISPLAY") == 0) _Display();
    else if (strcmp(word,"FREEZE") == 0) { if (CARFreeze()) _Reply("OK"); else _Error("it has no button",0); }
    else if (strcmp(word,"1541") == 0) { _Reply("OK");_AddText(" %X",D41Position()); }
    #if defined(RUNTIME) && !defined(_WIN32)
    else if (strcmp(word,"PICTURE") == 0) _Picture();
    else if (strcmp(word,"BRANCH") == 0) _Branch();
    #endif
    else if (strcmp(word,"PAUSE") == 0) { C64Pause(true);C64DrawNextFrame();_Reply("OK"); }
    else if (strcmp(word,"RESUME") == 0) { C64Pause(false);_Reply("OK"); }
    else if (strcmp(word,"RUN") == 0) _Run();
    else if (strcmp(word,"SPEED") == 0) _Speed();
    else if (strcmp(word,"STATS") == 0) _Statistics();
    else if (_SharedCommand(word)) { }
    else _Error("unknown command",0);
    strcat(reply,"\n");
    COMSerialWriteBlock((const uint8_t *)reply,strlen(reply));
    if (strcmp(word,"BYE") == 0) { connected = false;COMSetLogging(true); }
}

/**
 * @brief      Do any commands that have come in, for up to 20ms.
 */
void CTLUpdate(void) {
    uint32_t start = COMClock();
    int c;
    if (command == NULL) {
        char *lines = malloc(LINE_SIZE * 2 + MAX_DATA);
        if (lines == NULL) return;
        command = lines;reply = lines + LINE_SIZE;data = (uint8_t *)(lines + LINE_SIZE * 2);
    }
    while (COMClock() - start < TIME_SLICE_MS && (c = COMSerialRead()) >= 0) {
        if (c == '\n' || c == '\r') {
            command[commandLength] = '\0';
            if (commandLength > 0) {
                _Execute();
                lastCommand = COMClock();                                           // (Afterwards, as some take a while.)
            }
            commandLength = 0;
        } else if (commandLength < LINE_SIZE - 1) {
            command[commandLength++] = c;
        }
    }
    if (connected && COMClock() - lastCommand > TIMEOUT_MS) {                       // Gone quiet : the log back.
        connected = false;COMSetLogging(true);
    }
}
