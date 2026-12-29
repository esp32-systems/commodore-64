// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      c64_keyboard.c
//      Purpose :   The keyboard and joysticks.
//      Date :      24th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      The keys' table is partly from xemu, by LGB (Gabor Lenart), https://github.com/lgblgblgb/xemu, GPL v2 or later.
//
//      A position is $RC : row R, which CIA 1's port A selects, and column C. With SHIFTED, SHIFT is pressed too.
//
//      PC key          C64 key             PC key          C64 key
//      Backspace       INST/DEL            Left Alt        Commodore
//      Home            CLR/HOME            Escape, End     RUN/STOP
//      Insert          Pound               Page Down       RESTORE
//      Delete          Up arrow            Caps Lock       SHIFT LOCK, which stays down
//      [  ]            @  *                `               Left arrow
//      '  =            :  =                \               +
//
//      The numeric keypad, which it hasn't got, is a joystick in port 2.
//

#include <string.h>
#include "common_module.h"
#include "c64_machine.h"
#include "keyboard_module.h"
#include "usb_keycodes.h"
#include "hid_module.h"

#define SHIFTED         (8)
#define RIGHT_SHIFT     (0x64)
#define LEFT_SHIFT      (0x17)
#define ROWS            (8)
#define NOTHING         (0xFF)

static const uint8_t keyMap[][2] = {
    { KEY_BACKSPACE,0x00 },{ KEY_ENTER,0x01 },{ KEY_RIGHT,0x02 },{ KEY_LEFT,0x02|SHIFTED },
    { KEY_F7,0x03 },{ KEY_F8,0x03|SHIFTED },{ KEY_F1,0x04 },{ KEY_F2,0x04|SHIFTED },
    { KEY_F3,0x05 },{ KEY_F4,0x05|SHIFTED },{ KEY_F5,0x06 },{ KEY_F6,0x06|SHIFTED },
    { KEY_DOWN,0x07 },{ KEY_UP,0x07|SHIFTED },
    { KEY_3,0x10 },{ KEY_W,0x11 },{ KEY_A,0x12 },{ KEY_4,0x13 },{ KEY_Z,0x14 },{ KEY_S,0x15 },{ KEY_E,0x16 },{ KEY_LEFTSHIFT,0x17 },
    { KEY_5,0x20 },{ KEY_R,0x21 },{ KEY_D,0x22 },{ KEY_6,0x23 },{ KEY_C,0x24 },{ KEY_F,0x25 },{ KEY_T,0x26 },{ KEY_X,0x27 },
    { KEY_7,0x30 },{ KEY_Y,0x31 },{ KEY_G,0x32 },{ KEY_8,0x33 },{ KEY_B,0x34 },{ KEY_H,0x35 },{ KEY_U,0x36 },{ KEY_V,0x37 },
    { KEY_9,0x40 },{ KEY_I,0x41 },{ KEY_J,0x42 },{ KEY_0,0x43 },{ KEY_M,0x44 },{ KEY_K,0x45 },{ KEY_O,0x46 },{ KEY_N,0x47 },
    { KEY_BACKSLASH,0x50 },{ KEY_P,0x51 },{ KEY_L,0x52 },{ KEY_MINUS,0x53 },{ KEY_DOT,0x54 },{ KEY_APOSTROPHE,0x55 },
    { KEY_LEFTBRACE,0x56 },{ KEY_COMMA,0x57 },
    { KEY_INSERT,0x60 },{ KEY_RIGHTBRACE,0x61 },{ KEY_SEMICOLON,0x62 },{ KEY_HOME,0x63 },{ KEY_RIGHTSHIFT,0x64 },
    { KEY_EQUAL,0x65 },{ KEY_DELETE,0x66 },{ KEY_SLASH,0x67 },
    { KEY_1,0x70 },{ KEY_GRAVE,0x71 },{ KEY_LEFTCTRL,0x72 },{ KEY_RIGHTCTRL,0x72 },
    { KEY_2,0x73 },{ KEY_SPACE,0x74 },{ KEY_LEFTALT,0x75 },{ KEY_Q,0x76 },{ KEY_END,0x77 },
    { KEY_ESC,0x77 },
};

//
//      The keypad : its key, and what it is of a joystick (up, down, left, right, fire).
//
static const uint8_t keypad[][2] = {
    { KEY_KP8,0x01 },{ KEY_KP5,0x10 },{ KEY_KP2,0x02 },{ KEY_KP4,0x04 },{ KEY_KP7,0x05 },
    { KEY_KP1,0x06 },{ KEY_KP6,0x08 },{ KEY_KP9,0x09 },{ KEY_KP3,0x0A },{ KEY_KP0,0x10 },
};

static uint8_t matrix[ROWS];                                                        // Bit clear : pressed
static bool restore = false;
static volatile bool isTapped = false;                                              // RESTORE has been pressed since the last frame
static uint8_t pads[2] = { 0xFF,0xFF },joystick[2] = { 0xFF,0xFF };                 // Ports 1 and 2

// *******************************************************************************************
//
//                                          Typing
//
// *******************************************************************************************

static const char typeChars[] = "abcdefghijklmnopqrstuvwxyz0123456789 \n\":;,.=+-*/()!$<>?#%&'@[]^";
static const uint8_t typeKeys[] = {
    0x12,0x34,0x24,0x22,0x16,0x25,0x32,0x35,0x41,0x42,0x45,0x52,0x44,               // a-m
    0x47,0x46,0x51,0x76,0x21,0x15,0x26,0x36,0x37,0x11,0x27,0x31,0x14,               // n-z
    0x43,0x70,0x73,0x10,0x13,0x20,0x23,0x30,0x33,0x40,                              // 0-9
    0x74,0x01,0x73|SHIFTED,0x55,0x62,0x57,0x54,0x65,0x50,0x53,0x61,0x67,            // space ... /
    0x33|SHIFTED,0x40|SHIFTED,0x70|SHIFTED,0x13|SHIFTED,0x57|SHIFTED,0x54|SHIFTED,0x67|SHIFTED,
    0x10|SHIFTED,0x20|SHIFTED,0x23|SHIFTED,0x30|SHIFTED,0x56,0x55|SHIFTED,0x62|SHIFTED,0x66
};
static const uint8_t typeSpecial[][2] = {                                           // The C64's control codes
    { 0x03,0x77 },{ 0x13,0x63 },{ 0x93,0x63|SHIFTED },{ 0x14,0x00 },{ 0x11,0x07 },{ 0x91,0x07|SHIFTED },
    { 0x1D,0x02 },{ 0x9D,0x02|SHIFTED },{ 0x85,0x04 },{ 0x86,0x05 },{ 0x87,0x06 },{ 0x88,0x03 },
};

#define KEY_LOOP        (0xE5CD)                                                    // Where the KERNAL waits for one
#define KEY_LOOP_END    (0xE5D6)
#define TYPE_FRAMES     (3)                                                         // A key is down, then up for 2

static char typing[1024];
#define TYPE_WAIT       (10)                                                        // Frames the cursor must have been there
static int typeAt = -1,typeFrame = 0,typeWait = 0;                                  // -1 : not typing

/**
 * @brief      Type some text : a key every 5 frames.
 */
void KEYType(const char *text) {
    strncpy(typing,text,sizeof(typing) - 1);
    typeAt = 0;typeFrame = typeWait = 0;
}
bool KEYIsTyping(void) { return typeAt >= 0; }

/**
 * @return     true if the 6510 is in the KERNAL's loop that waits for a key, with the cursor on. $CC, that says if the cursor
 *             is, isn't enough : it is 0 as the memory is tested, and some games' loaders leave it so.
 */
bool KEYIsWaiting(void) {
    return c64Memory.ram[0xCC] == 0 && cpu6510.pc >= KEY_LOOP && cpu6510.pc < KEY_LOOP_END && (MEMPort() & 2);
}

static void _Press(int at) {
    matrix[at >> 4] &= ~(1 << (at & 7));
    if (at & SHIFTED) matrix[RIGHT_SHIFT >> 4] &= ~(1 << (RIGHT_SHIFT & 7));
}

static void _PressTyped(void) {
    if (typeAt < 0) return;
    uint8_t c = typing[typeAt];
    if (c == '\0') { typeAt = -1;return; }
    if (typeFrame == 0 && typeAt > 0 && typing[typeAt - 1] == '\n' && typeWait < TYPE_WAIT) {
        if (c64Memory.ram[0xCC] != 0 || c64Memory.ram[0xC6] != 0) typeWait = 0;     // A new line : BASIC must want it.
        else if (KEYIsWaiting()) typeWait++;
        return;
    }
    typeWait = 0;
    if (typeFrame < TYPE_FRAMES) {
        const bool upper = c >= 'A' && c <= 'Z';
        const char *p = strchr(typeChars,upper ? c + 32 : c);
        int at = (p != NULL) ? typeKeys[p - typeChars] | (upper ? SHIFTED : 0) : NOTHING;
        for (unsigned i = 0;i < sizeof(typeSpecial) / 2;i++) if (typeSpecial[i][0] == c) at = typeSpecial[i][1];
        if (at != NOTHING) _Press(at);
    }
    if (++typeFrame == TYPE_FRAMES + 2) { typeFrame = 0;typeAt++; }
}

// *******************************************************************************************
//
//                                      What is pressed
//
// *******************************************************************************************

static uint8_t held[2];                                                             // By the control link, set is pressed
void KEYSetJoystick(int port,uint8_t bits) { pads[port & 1] = bits & ~held[port & 1]; }
void KEYHoldJoystick(int port,uint8_t bits) { held[port & 1] = bits; }

/**
 * @brief      A 1351 mouse : port 0 or 1, or -1 for none. Its position is how far it has moved, up being more.
 */
static int mousePort = -1,mouseX,mouseY;
void KEYSetMouse(int port,int x,int y,bool left,bool right) {
    mousePort = port;mouseX = x;mouseY = y;
    if (port >= 0) pads[port] &= ~((left ? 0x10 : 0) | (right ? 0x01 : 0));
}

/**
 * @brief      Read the SID's paddle inputs.
 *
 * @param      axis    0 X, 1 Y
 * @param      select  Bits 6 and 7 of CIA 1's port A : 1 for port 1, 2 for port 2
 *
 * @return     From a mouse, bits 1-6 are its position. 0xFF if nothing is there.
 */
uint8_t KEYReadPaddle(int axis,int select) {
    if (mousePort < 0 || !(select & (1 << mousePort))) return 0xFF;
    return (((axis ? mouseY : mouseX) & 63) << 1) + 64;
}

static bool isWaiting = false;
/**
 * @brief      The C64 doesn't see the keys that are down now, until all have been let go : they were for the menu.
 */
void KEYWaitForRelease(void) { isWaiting = true; }

void KEYUpdate(void) {
    static bool wasCaps = false,isLocked = false;
    bool isDown = false;
    memset(matrix,0xFF,sizeof(matrix));
    for (unsigned i = 0;i < sizeof(keyMap) / 2;i++) {
        if (!KBDIsUSBKeyDown(keyMap[i][0])) continue;
        isDown = true;
        if (!isWaiting) _Press(keyMap[i][1]);
    }
    if (!isDown) isWaiting = false;
    memcpy(joystick,pads,sizeof(joystick));
    for (unsigned i = 0;i < sizeof(keypad) / 2;i++) {
        if (KBDIsUSBKeyDown(keypad[i][0])) joystick[1] &= ~keypad[i][1];
    }
    _PressTyped();
    restore = KBDIsUSBKeyDown(KEY_PAGEDOWN);
    if (isTapped) { isTapped = false;restore = true; }
    const bool isCaps = KBDIsUSBKeyDown(KEY_CAPSLOCK);
    if (isCaps && !wasCaps) isLocked = !isLocked;
    wasCaps = isCaps;
    if (isLocked) _Press(LEFT_SHIFT);
}

bool KEYRestore(void) { return restore; }
void KEYTapRestore(void) { isTapped = true; }                                       // (Even if it is up again by the next frame)

/**
 * @brief      Port B : the columns of the rows that are selected.
 */
uint8_t KEYReadB(uint8_t a,uint8_t b) {
    uint8_t result = b & joystick[0];
    const uint8_t rows = a & joystick[1];                                           // (A joystick selects rows too.)
    for (int r = 0;r < 8;r++) if (!(rows & (1 << r))) result &= matrix[r];
    return result;
}

/**
 * @brief      Port A : the rows, for the columns that port B has low.
 */
uint8_t KEYReadA(uint8_t a,uint8_t b) {
    uint8_t result = a & joystick[1];
    const uint8_t columns = ~(b & joystick[0]);
    for (int r = 0;r < 8;r++) if (~matrix[r] & columns) result &= ~(1 << r);
    return result;
}
