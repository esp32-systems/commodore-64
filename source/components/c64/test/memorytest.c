// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      memorytest.c
//      Purpose :   Is the memory map right ? Each of the PLA's 32 modes, against the table in the books.
//      Date :      29th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      The table is written out as it is published (documents/development/sources.md), not worked out as c64_memory.c does
//      it. Then each address is read and written through the real map.
//

#include <stdio.h>
#include <string.h>
#include "c64_memory.h"

C64CARTRIDGE c64Cartridge;
uint8_t CARReadLow(uint16_t a) { return 0xFF; }

static int tests = 0,wrong = 0;
static int chipWritten;
static int64_t now = 0;

static uint8_t _Read(uint16_t a,int left) { return 0xC1; }
static void _Write(uint16_t a,uint8_t d,int left) { chipWritten = a; }
static int64_t _Now(int left) { return now; }
static void _Motor(bool on,int left) { }
static const C64CHIPS chips = { _Read,_Write,NULL,_Now,_Motor };

uint8_t MEMTestRead(uint16_t a);                                                    // (In c64_memory.c, for this)
void MEMTestWrite(uint16_t a,uint8_t d);

static void _Check(bool ok,const char *what,int a,int b,int c) {
    tests++;
    if (!ok && ++wrong < 20) printf("Wrong : %s  %X %X %X\n",what,a,b,c);
}

//
//      What is at $0000 $1000 $8000 $A000 $C000 $D000 $E000 : a RAM, - nothing, B BASIC, K KERNAL, C characters, I chips,
//      L and H the cartridge's. A mode is EXROM, GAME, CHAREN, HIRAM and LORAM, 1 being high.
//
static const char *const modes[32] = {
    "aaaaaaa","aaaaaaa","aaaHaCK","aaLHaCK","aaaaaaa","aaaaaIa","aaaHaIK","aaLHaIK",
    "aaaaaaa","aaaaaCa","aaaaaCK","aaLBaCK","aaaaaaa","aaaaaIa","aaaaaIK","aaLBaIK",
    "a-L--IH","a-L--IH","a-L--IH","a-L--IH","a-L--IH","a-L--IH","a-L--IH","a-L--IH",
    "aaaaaaa","aaaaaCa","aaaaaCK","aaaBaCK","aaaaaaa","aaaaaIa","aaaaaIK","aaaBaIK"
};
static const uint16_t starts[8] = { 0,0x1000,0x8000,0xA000,0xC000,0xD000,0xE000,0xFFFF };

static uint8_t low[0x2000],high[0x2000];

static void _Mode(int mode) {
    c64Cartridge = (C64CARTRIDGE){ .present = true,.exrom = !(mode & 16),.game = !(mode & 8),.low = low,.high = high };
    MEMChanged();
    MEMTestWrite(1,(mode & 7) | 0x30);
    for (int part = 0;part < 7;part++) {
        const char what = modes[mode][part];
        for (int a = (part == 0) ? 2 : starts[part];a <= ((part == 6) ? 0xFFFF : starts[part + 1] - 1);a += 251) {
            uint8_t *ram = c64Memory.ram + a;
            *ram = 0x5A;
            const uint8_t expected = (what == 'a') ? 0x5A : (what == 'B') ? 0x55 : (what == 'K') ? 0x66 : (what == 'C') ? 0x43 :
                                     (what == 'I') ? 0xC1 : (what == 'L') ? 0x77 : (what == 'H') ? 0x88 : 0xFF;
            _Check(MEMTestRead(a) == expected,"read : mode, address, got",mode,a,MEMTestRead(a));
            chipWritten = 0;MEMTestWrite(a,0xA7);
            if (what == 'I') _Check(chipWritten == a && *ram == 0x5A,"write to a chip",mode,a,*ram);
            else _Check(*ram == (((mode & 24) == 16 && a >= 0x1000) ? 0x5A : 0xA7),"write goes to the RAM below",mode,a,*ram);
        }
    }
}

/**
 * @brief      The port : what is pulled up, and the two lines that go nowhere.
 */
static void _Port(void) {
    MEMReset();
    _Check(MEMTestRead(1) == 0x17,"the port, all inputs",MEMTestRead(1),0,0);
    MEMTestWrite(1,0x37);MEMTestWrite(0,0x2F);
    _Check(MEMTestRead(0) == 0x2F && MEMTestRead(1) == 0x37,"as the KERNAL sets it",MEMTestRead(0),MEMTestRead(1),0);
    MEMTestWrite(0,0xEF);MEMTestWrite(1,0xF7);MEMTestWrite(0,0x2F);
    _Check(MEMTestRead(1) == 0xF7,"bits 6 and 7 are kept",MEMTestRead(1),0,0);
    MEMPortTime(now += 1000);
    _Check(MEMTestRead(1) == 0xF7,"for a while",MEMTestRead(1),0,0);
    MEMPortTime(now += 1000000);
    _Check(MEMTestRead(1) == 0x37,"and then they aren't",MEMTestRead(1),0,0);
}

//
//      Where the KERNAL is caught there is a $02 in it. The 6510 gets that as an instruction, and doesn't when it reads.
//
static void _Caught(void) {
    c64Memory.kernal[0x0DEF] = 0x02;
    MEMTestWrite(1,0x37);
    _Check(MEMTestRead(0xEDEF) == 0x66,"KERNAL that is caught, read",MEMTestRead(0xEDEF),0,0);
    _Check(MEMPeekCode(0xEDEF) == 0x02,"and as an instruction",MEMPeekCode(0xEDEF),0,0);
    MEMTestWrite(1,0x35);
    _Check(MEMTestRead(0xEDEF) == c64Memory.ram[0xEDEF] && MEMPeekCode(0xEDEF) == c64Memory.ram[0xEDEF],"and without it",MEMTestRead(0xEDEF),0,0);
}

int main(void) {
    if (!MEMInitialise(&chips)) return 1;
    memset(c64Memory.characters,0x43,0x1000);memset(c64Memory.basic,0x55,0x2000);memset(c64Memory.kernal,0x66,0x2000);memset(c64Memory.kernalData,0x66,0x2000);
    memset(low,0x77,sizeof(low));memset(high,0x88,sizeof(high));
    MEMTestWrite(0,0x2F);
    for (int mode = 0;mode < 32;mode++) _Mode(mode);
    for (int mode = 31;mode >= 0;mode--) _Mode(mode);                               // (The maps that are kept)
    _Port();
    _Caught();
    printf("Memory : %d tests, %d wrong\n",tests,wrong);
    return wrong != 0;
}
