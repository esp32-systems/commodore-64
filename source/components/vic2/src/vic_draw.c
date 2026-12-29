// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      vic_draw.c
//      Purpose :   The VIC-II : a line's pixels, and its collisions.
//      Date :      24th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      Two steps. First every pixel gets a code : 0 to 15 are colours, and above that a colour register.
//      Then the codes become colours, a register's as it was at that pixel : so a register can change
//      anywhere in the line, and only the second step has to know.
//

#include <string.h>
#include "common_module.h"
#include "vic_module.h"

#define BACK            (16)                                                        // Codes : $D021 to $D024,
#define BORDER          (20)                                                        // $D020,
#define SHARED          (21)                                                        // $D025, $D026,
#define SPRITE          (23)                                                        // $D027 to $D02E
#define PAD             (64)                                                        // Room at each side, so nothing is clipped

const uint32_t vicColours[16] = {
    0x000000,0xFFFFFF,0x813338,0x75CEC8,0x8E3C97,0x56AC4D,0x2E2C9B,0xEDF171,
    0x8E5029,0x553800,0xC46C71,0x4A4A4A,0x7B7B7B,0xA9FF9F,0x706DEB,0xB2B2B2 };

typedef struct {
    uint8_t codes[VIC_WIDTH + PAD * 2] __attribute__((aligned(4)));
    uint8_t front[VIC_WIDTH + PAD * 2] __attribute__((aligned(4)));                 // Not 0 : in front of some sprites
    uint8_t *code,*isFront;                                                         // Where x = 0 is in each
    uint8_t last;                                                                   // The last character of the line before
} WORK;

#define FOUR(n)         ((n) * 0x01010101U)                                         // Four pixels alike

//
//      Four pixels at once : for each value of half a byte, $FF where its pixel is on. The first is the lowest byte.
//
#define M(n)            (((n) & 8 ? 0xFFU : 0) | ((n) & 4 ? 0xFF00U : 0) | ((n) & 2 ? 0xFF0000U : 0) | ((n) & 1 ? 0xFF000000U : 0))
static const uint32_t masks[16] = { M(0),M(1),M(2),M(3),M(4),M(5),M(6),M(7),M(8),M(9),M(10),M(11),M(12),M(13),M(14),M(15) };

static inline __attribute__((always_inline)) void _Hires(uint32_t *c,uint32_t *f,uint32_t bits,uint8_t on,uint8_t off) {
    const uint32_t a = masks[bits >> 4],b = masks[bits & 15],other = FOUR(on ^ off);
    f[0] = a;f[1] = b;
    c[0] = FOUR(off) ^ (a & other);c[1] = FOUR(off) ^ (b & other);
}
static inline __attribute__((always_inline)) void _Multi(uint32_t *c,uint32_t *f,uint32_t bits,const uint8_t *four) {
    const uint32_t up = bits & 0xAA;                                                // The high bit of each pair, and so both
    f[0] = masks[(up | (up >> 1)) >> 4];f[1] = masks[(up | (up >> 1)) & 15];
    c[0] = (four[bits >> 6] | (four[(bits >> 4) & 3] << 16)) * 0x0101U;
    c[1] = (four[(bits >> 2) & 3] | (four[bits & 3] << 16)) * 0x0101U;
}

static inline __attribute__((always_inline)) void _Character(const VICLINE *l,int i,int mode,uint32_t *c,uint32_t *f) {
    const uint8_t g = l->graphics[i];
    const uint8_t m = l->display ? l->matrix[i] : 0,colour = l->display ? l->colour[i] : 0;
    switch (mode) {
        case 0:     _Hires(c,f,g,colour,BACK);break;
        case 1:     if (colour & 8) { const uint8_t four[4] = { BACK,BACK + 1,BACK + 2,colour & 7 };_Multi(c,f,g,four); }
                    else _Hires(c,f,g,colour,BACK);
                    break;
        case 2:     _Hires(c,f,g,m >> 4,m & 15);break;
        case 3:     { const uint8_t four[4] = { BACK,m >> 4,m & 15,colour };_Multi(c,f,g,four); }
                    break;
        case 4:     _Hires(c,f,g,colour,BACK + (m >> 6));break;
        default: {                                                                  // Not real modes : black
            static const uint8_t black[4] = { 0,0,0,0 };
            if (mode & 1) _Multi(c,f,g,black); else _Hires(c,f,g,0,0);
            break;
        }
    }
}

#define MODE(r11,r16)   ((((r11) & 0x60) >> 4) | (((r16) & 0x10) >> 4))

/**
 * @brief      The characters or bitmap. They are drawn as if they weren't scrolled, so that they are lined up, and
 *             where x = 0 is moved instead. Only if the mode or the scroll change in the line does it have to do more.
 */
static void KEEPINRAM(_Graphics)(const VICLINE *l,WORK *w) {
    uint8_t r11 = l->reg[0x11],r16 = l->reg[0x16];
    int scrolled = r16 & 7;                                                         // This character's, and the next's
    bool isSteady = true;
    for (int i = 0;i < l->changes;i++) {
        if (l->change[i].reg != 0x11 && l->change[i].reg != 0x16) continue;
        isSteady = false;
        if (l->change[i].reg == 0x16 && l->change[i].x < 32) scrolled = l->change[i].value & 7;
    }
    const int moved = isSteady ? scrolled : 0,mode = MODE(r11,r16);
    w->code = w->codes + PAD - moved;w->isFront = w->front + PAD - moved;
    if (isSteady) {                                                                 // All but the picture, to a multiple of 4
        memset(w->code,BACK,32 + moved);memset(w->isFront,0,32 + moved);
        memset(w->code + 352 + moved,BACK,32);memset(w->isFront + 352 + moved,0,32);
    } else {
        memset(w->code,BACK,VIC_WIDTH);memset(w->isFront,0,VIC_WIDTH);
    }
    if (scrolled != 0) {                                                             // Before the first, when scrolled : nothing, in the
        const uint8_t gap = (mode == 2) ? w->last & 15 : (mode == 4) ? BACK + (w->last >> 6) : (mode > 4) ? 0 : BACK;
        memset(w->code + 32,gap,scrolled);                                          // colours of the last there was
    }
    if (!l->border) w->last = l->display ? l->matrix[39] : 0;
    if (isSteady) {
        uint32_t *c = (uint32_t *)(w->codes + PAD + 32),*f = (uint32_t *)(w->front + PAD + 32);
        for (int i = 0;i < 40;i++,c += 2,f += 2) _Character(l,i,mode,c,f);
        return;
    }
    int next = 0;
    for (int i = 0;i < 40;i++) {
        const int x = 32 + i * 8,scroll = scrolled;
        while (next < l->changes && l->change[next].x <= x) {
            if (l->change[next].reg == 0x11) r11 = l->change[next].value;
            if (l->change[next].reg == 0x16) r16 = l->change[next].value;
            next++;
        }
        scrolled = r16 & 7;                                                         // (It is seen a character after the mode is.)
        uint32_t c[2],f[2];
        _Character(l,i,MODE(r11,r16),c,f);
        memcpy(w->code + x + scroll,c,8);memcpy(w->isFront + x + scroll,f,8);
    }
}

/**
 * @brief      Call something for each pixel of a sprite that isn't see through.
 */
#define SPRITE_PIXELS(l,s,DO) {                                                                             \
    uint32_t bits = (l->sprite[s][0] << 16) | (l->sprite[s][1] << 8) | l->sprite[s][2];                     \
    int x = _SpriteX(l,s);                                                                                  \
    const int wide = (l->reg[0x1D] >> (s)) & 1;                                                             \
    const bool multi = (l->reg[0x1C] >> (s)) & 1;                                                           \
    for (;bits != 0 && x < VIC_WIDTH;) {                                                                    \
        const int step = multi ? 2 : 1;                                                                     \
        const int n = multi ? (bits >> 22) & 3 : ((bits >> 23) & 1) << 1;                                   \
        const int size = step << wide;                                                                      \
        if (n != 0) for (int k = 0;k < size;k++) { const int at = x + k;DO; }                               \
        x += size;bits = (bits << step) & 0xFFFFFF;                                                         \
    }                                                                                                       \
}

static inline int _SpriteX(const VICLINE *l,int s) {                                // -16 or more
    const int x = l->reg[s * 2] | (((l->reg[0x10] >> s) & 1) << 8);
    return (x >= 480) ? x - 504 + 8 : x + 8;
}

/**
 * @brief      The sprites, first to a layer of their own, as the one in front decides if the picture hides it, even if
 *             there is another behind it. Only the part of it used is looked at, and that is left clear for the next line.
 */
static void KEEPINRAM(_Sprites)(const VICLINE *l,WORK *w) {
    static uint8_t space[VIC_WIDTH + PAD * 2] __attribute__((aligned(4)));          // The code, and $80 if behind
    uint8_t *layer = space + PAD;
    int from = VIC_WIDTH,to = 0;
    for (int s = 7;s >= 0;s--) {
        if (!(l->spritesOn & (1 << s))) continue;
        const uint8_t behind = ((l->reg[0x1B] >> s) & 1) << 7;
        const uint8_t codes[4] = { 0,SHARED | behind,(SPRITE + s) | behind,(SHARED + 1) | behind };
        const int left = _SpriteX(l,s);
        if (left >= VIC_WIDTH) continue;
        if (left < from) from = left;
        if (left + 48 > to) to = left + 48;
        SPRITE_PIXELS(l,s,layer[at] = codes[n]);
    }
    uint8_t *c = w->code,*f = w->isFront;
    for (int x = from & ~3;x < to;x += 4) {
        uint32_t *four = (uint32_t *)(layer + x);
        if (*four == 0) continue;
        for (int i = x;i < x + 4;i++) {
            const uint8_t n = layer[i];
            if (n != 0 && !((n & 0x80) && f[i])) c[i] = n & 0x7F;
        }
        *four = 0;
    }
}

/**
 * @brief      The border at the sides : it is turned on and off at two places, by CSEL as it is then. So
 *             changing it at the right time opens it.
 */
static void KEEPINRAM(_Border)(const VICLINE *l,WORK *w,bool *open) {
    bool on = !*open;
    static const struct { int16_t x;uint8_t csel;bool on; } places[4] = { { 32,8,false },{ 39,0,false },{ 343,0,true },{ 352,8,true } };
    int from = 0,next = 0;
    uint8_t csel = l->reg[0x16] & 8;
    for (int i = 0;i <= 4;i++) {
        const int x = (i == 4) ? VIC_WIDTH : places[i].x;
        while (next < l->changes && l->change[next].x < x) {
            if (l->change[next].reg == 0x16) csel = l->change[next].value & 8;
            next++;
        }
        if (on) memset(w->code + from,BORDER,x - from);
        from = x;
        if (i < 4 && csel == places[i].csel) { if (places[i].on) on = true; else if (!l->border) on = false; }
    }
    *open = !on;
}

/**
 * @brief      Draw a line, three times as wide.
 *
 * @param      to    VIC_WIDTH * 3 pixels of three bytes : blue, green, red. So four of the VIC's are 9 words
 * @param      open  The side border was off as the line before ended, and then as this one does
 */
void KEEPINRAM(VICDraw)(const VICLINE *l,uint32_t *to,bool *open) {
    static WORK w;
    uint32_t colours[32];
    for (int i = 0;i < 16;i++) colours[i] = vicColours[i];
    #define SET(r,v) { const int _r = (r);const uint32_t _c = vicColours[(v) & 15];                         \
        if (_r == 0x20) colours[BORDER] = _c; else if (_r <= 0x24) colours[BACK + _r - 0x21] = _c;          \
        else if (_r <= 0x26) colours[SHARED + _r - 0x25] = _c; else colours[SPRITE + _r - 0x27] = _c; }
    for (int r = 0x20;r <= 0x2E;r++) SET(r,l->reg[r]);
    _Graphics(l,&w);
    if (l->spritesOn != 0) _Sprites(l,&w);
    _Border(l,&w,open);
    const uint8_t *c = w.code;
    int next = 0;
    for (;next < l->changes && l->change[next].x < 0;next++) if (l->change[next].reg >= 0x20) SET(l->change[next].reg,l->change[next].value);
    for (int x = 0;x < VIC_WIDTH;x += 4,c += 4,to += 9) {                           // (Changes are at the start of a character,
        const uint32_t p = colours[c[0]];                                           // but seen a pixel later.)
        while (__builtin_expect(next < l->changes && l->change[next].x <= x,0)) {
            if (l->change[next].reg >= 0x20) SET(l->change[next].reg,l->change[next].value);
            next++;
        }
        const uint32_t q = colours[c[1]],r = colours[c[2]],s = colours[c[3]];
        const uint32_t p0 = p | (p << 24),p1 = p >> 8;
        const uint32_t s1 = s << 16,s2 = (s >> 16) | (s << 8);
        to[0] = p0;to[8] = s2;
        if (p == q && r == s) {                                                     // Most are pairs.
            const uint32_t p2 = p1 | (p << 16);
            to[1] = p2;to[2] = (p >> 16) | (p << 8);to[3] = p0;
            to[4] = p1 | s1;
            to[5] = s2;to[6] = s | (s << 24);to[7] = (s >> 8) | s1;
        } else {
            to[1] = p1 | (p << 16);to[2] = (p >> 16) | (q << 8);to[3] = q | (q << 24);
            to[4] = (q >> 8) | (r << 16);
            to[5] = (r >> 16) | (r << 8);to[6] = r | (s << 24);to[7] = (s >> 8) | s1;
        }
    }
}

/**
 * @brief      Which sprites touch each other, or the picture, in a line. (On core 0.)
 */
void VICCollide(const VICLINE *l,uint8_t *sprites,uint8_t *background) {
    static WORK w;
    static uint8_t space[VIC_WIDTH + PAD * 2];
    uint8_t *who = space + PAD;
    _Graphics(l,&w);
    memset(space,0,sizeof(space));
    uint8_t ss = 0,sb = 0;
    const uint8_t *f = w.isFront;
    for (int s = 0;s < 8;s++) {
        if (!(l->spritesOn & (1 << s))) continue;
        const uint8_t bit = 1 << s;
        SPRITE_PIXELS(l,s,if (at >= 0 && at < VIC_WIDTH) { if (who[at]) ss |= who[at] | bit;who[at] |= bit;if (f[at] && !l->border) sb |= bit; });
    }
    *sprites = ss;*background = sb;
}
