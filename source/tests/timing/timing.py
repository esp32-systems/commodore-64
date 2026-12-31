#!/usr/bin/env python3
# *******************************************************************************************
#
#       Name :      timing.py
#       Purpose :   Compares the CIAs', VIC's and REU's timing with VICE's x64sc, to the cycle.
#       Date :      24th December 2026
#       Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
#
# *******************************************************************************************
#
#       python3 timing.py [part of a test's name] [-v]
#
#       Each test starts something at exactly the same place in a frame, waits a number of cycles, and reads
#       something : for each number of cycles. The same program is run here, and by x64sc.
#

import concurrent.futures,os,subprocess,sys,tempfile,time

HERE = os.path.dirname(os.path.abspath(__file__))
C64 = os.path.join(HERE,"../../../build/c64")
VICE = "/aux/builds/svn-mirror/vice"
NTSC = "-ntsc" in sys.argv                                                       # A 6567R8, not a 6569
if NTSC: sys.argv.remove("-ntsc")
MODEL = "6567" if NTSC else "6569"
CIA = "1" if "-8521" in sys.argv else "0"                                  # The newer CIAs
if CIA == "1": sys.argv.remove("-8521")
MORE = 2 if NTSC else 0                                                      # Cycles in a line, more than 63
HERE = ["-ntsc"] if NTSC else ["-pal"]
if CIA == "1": HERE.append("-8521")
RESULTS = 0x6000
MOST_REU = 14                                                               # (They are longer.)
MOST = 40                                                                   # Tests in a program, so that it ends before $3F00, which they use

def Timer(base,latch): return f"""
    lda #0
    sta {base}+14
    sta {base}+15
    lda #<{latch}
    sta {base}+4
    lda #>{latch}
    sta {base}+5
    lda {base}+13
"""
def Set(address,value): return f"    lda #{value}\n    sta {address}\n"
def Get(*addresses):                                                        # One after another, 4 cycles apart
    s = "".join(f"    ld{r} {a}\n" for r,a in zip("axy",addresses)) + "    jsr put\n"
    if len(addresses) > 1: s += "    txa\n    jsr put\n"
    if len(addresses) > 2: s += "    lda save\n    jsr put\n"
    return s
def StartA(latch,control): return Timer("$dc00",latch) + Set("$dc0e",control)
FREE = Timer("$dd00",0xFFFF) + Set("$dd0e","$11")
def Line(n): return f"    ldx #{n - 0x13}\n-   #delay 58+more\n    dex\n    bne -\n"  # On to a line, from $13, and a few cycles
def Sprites(which,line):
    return Set("$d015",which) + f"    lda #{line}\n" + "".join(f"    sta $d0{i * 2 + 1:02x}\n" for i in range(8))
def Irq(source): return source + "    cli\n"
IRQGET = """
    nop
    inc $0400
    nop
    ldx $dd04
    nop
    nop
    nop
    nop
    nop
    nop
    sei
    lda #$7f
    sta $dc0d
    lda #0
    sta $d01a
    lda save+1
    jsr put
"""
def Pen(low):                                                               # Port B's bit 4 is joined to the light pen
    return Set("$dc03","$ff") + Set("$dc01","$ff") + Set("$d019","$ff") + Line(0x40) + low
PENOFF = Set("$dc01","$ff") + Set("$dc03",0)
SCREEN,BLANK = "$1b","$0b"
#
#       Timer A of CIA 2 makes an NMI, around an instruction. The handler keeps where it came from, and what its flags read.
#
NMI = """    jmp +
nmi pha
    txa
    pha
    tsx
    lda $0103,x
    sta $0402
    lda $0104,x
    sta $0401
    lda $dd0d
    sta $0403
    pla
    tax
    pla
    rti
+   lda #<nmi
    sta $fffa
    lda #>nmi
    sta $fffb
    lda #0
    sta $0401
    sta $0402
    sta $0403
    lda $dd0d
""" + Set("$dd0d","$81") + Timer("$dd00",22) + "    ldx #1\n    lda #0\n    cli\n" + Set("$dd0e","$19")
NMIGET = """    .fill 30,$ea
    lda $0401
    jsr put
    lda $0402
    jsr put
    lda $0403
    jsr put
    ldy #$7f
    sty $dd0d
"""

#
#       What is read where there is nothing is what the VIC has just fetched. So what it fetches is made to be all different.
#
BUS = """    ldx #0
-   txa
    sta $3f00,x
    sta $0400,x
    inx
    bne -
    ldx #7
-   txa
    and #3
    ora #$fc
    sta $07f8,x
    dex
    bpl -
"""

TESTS = [                                                                   # Name, cycles, $D011, started, read
    ("Timer A, 9, going round : count",40,BLANK,StartA(9,"$11"),Get("$dc04")),
    ("Timer A, 9, going round : flags",40,BLANK,StartA(9,"$11"),Get("$dc0d")),
    ("Timer A, 9, once : count",30,BLANK,StartA(9,"$19"),Get("$dc04")),
    ("Timer A, 9, once : control",30,BLANK,StartA(9,"$19"),Get("$dc0e")),
    ("Timer A, 0 : flags",12,BLANK,StartA(0,"$11"),Get("$dc0d","$dc0d")),
    ("Timer A, 1 : count",12,BLANK,StartA(1,"$11"),Get("$dc04")),
    ("Timer B counts A's : count",60,BLANK,Timer("$dc00",3) + Set("$dc06",2) + Set("$dc07",0) + Set("$dc0f","$51") + Set("$dc0e","$11"),Get("$dc06")),
    ("Timer B counts A's : flags",60,BLANK,Timer("$dc00",3) + Set("$dc06",2) + Set("$dc07",0) + Set("$dc0f","$51") + Set("$dc0e","$11"),Get("$dc0d")),
    ("Timer A stopped, and on again",30,BLANK,StartA(20,"$11"),Set("$dc0e",0) + "    ldx $dc04\n" + Set("$dc0e",1) + "    lda $dc04\n    jsr put\n    txa\n    jsr put\n"),
    ("Timer A loaded while it runs",30,BLANK,StartA(20,"$11"),Set("$dc0e","$11") + Get("$dc04","$dc04")),
    ("Timer A's latch changed",40,BLANK,StartA(9,"$11") + Set("$dc04",15),Get("$dc04")),
    ("Timer A's interrupt : when",50,BLANK,FREE + Timer("$dc00",25) + Set("$dc0d","$81") + Set("$dc0e","$19") + "    cli\n",IRQGET),
    ("Timer's NMI and BRK",50,BLANK,NMI,"    brk\n    nop\n" + NMIGET),
    ("Timer's NMI and a branch",50,BLANK,NMI,"    bne +\n+   nop\n" + NMIGET),
    ("Timer's NMI and reading its flags",50,BLANK,NMI,"    lda $dd0d\n    sta $0400\n" + NMIGET),
    ("Timer's NMI, by its latch, and BRK",40,BLANK,NMI + Set("$dd0e",0) + "    lda $dd0d\n","    lda count\n    sta $dd04\n    lda #0\n    sta $dd05\n    jsr +\n    brk\n    nop\n    jmp ++\n+   lda #$19\n    sta $dd0e\n    rts\n+\n" + NMIGET),
    ("Interrupt waiting, then masked",50,BLANK,FREE + Timer("$dc00",25) + Set("$dc0d","$81") + Set("$dc0e","$19") + "    #delay 60\n" + Set("$dc0d","$7f") + "    cli\n",IRQGET),
    ("Timer B's interrupt : when",50,BLANK,FREE + Set("$dc06",25) + Set("$dc07",0) + "    lda $dc0d\n" + Set("$dc0d","$82") + Set("$dc0f","$19") + "    cli\n",IRQGET),
    ("Timer B : flags, read twice",40,BLANK,Set("$dc06",20) + Set("$dc07",0) + "    lda $dc0d\n" + Set("$dc0f","$11"),Get("$dc0d","$dc0d")),
    ("Timer B : flags, masked, read twice",40,BLANK,Set("$dc06",20) + Set("$dc07",0) + "    lda $dc0d\n" + Set("$dc0d","$82") + Set("$dc0f","$11"),Get("$dc0d","$dc0d")),
    ("Timer A : flags, masked, read twice",40,BLANK,StartA(20,"$11") + Set("$dc0d","$81"),Get("$dc0d","$dc0d")),
    ("Flag waiting, then allowed",40,BLANK,FREE + Timer("$dc00",9) + Set("$dc0e","$19") + "    #delay 40\n    cli\n" + Set("$dc0d","$81"),IRQGET),
    ("Flags read as an interrupt comes",40,BLANK,FREE + Timer("$dc00",25) + Set("$dc0d","$81") + Set("$dc0e","$19") + "    cli\n","    lda $dc0d\n" + IRQGET),
    ("The raster, $D012",70,BLANK,Line(0x20),Get("$d012")),
    ("The raster's bit 8",70,BLANK,Line(0xFF),Get("$d011")),
    ("The last line : $D012",70,BLANK,Line(0xF0) + "    ldx #71\n-   #delay 58+more\n    dex\n    bne -\n",Get("$d012")),
    ("Raster interrupt's flag",70,BLANK,Set("$d012","$22") + Set("$d019","$ff") + Line(0x21),Get("$d019")),
    ("Raster interrupt : when",70,BLANK,FREE + Set("$d012","$22") + Set("$d019","$ff") + Set("$d01a",1) + Line(0x21) + "    cli\n",IRQGET),
    ("Bad line : the cycles taken",70,SCREEN,FREE + Line(0x32),Get("$dd04","$dd04","$dd04")),
    ("Bad line, writing",70,SCREEN,FREE + Line(0x32),"    inc $0400\n    inc $0400\n" + Get("$dd04")),
    ("Bad line made by $D011",70,BLANK,FREE + Line(0x34),"    lda #$1c\n    sta $d011\n" + Get("$dd04") + Set("$d011","$0b")),
    ("Sprite 0 : the cycles taken",70,BLANK,FREE + Sprites(1,0x18) + Line(0x1A),Get("$dd04","$dd04","$dd04")),
    ("Sprite 3 : the cycles taken",70,BLANK,FREE + Sprites(8,0x18) + Line(0x1A),Get("$dd04","$dd04","$dd04")),
    ("Sprites 0 and 2",70,BLANK,FREE + Sprites(5,0x18) + Line(0x1A),Get("$dd04","$dd04","$dd04")),
    ("Sprites 1 and 7",70,BLANK,FREE + Sprites(0x82,0x18) + Line(0x1A),Get("$dd04","$dd04","$dd04")),
    ("All the sprites",70,BLANK,FREE + Sprites(255,0x18) + Line(0x1A),Get("$dd04","$dd04","$dd04")),
    ("All the sprites, writing",70,BLANK,FREE + Sprites(255,0x18) + Line(0x1A),"    inc $0400\n    inc $0400\n" + Get("$dd04")),
    ("Sprites and a bad line",70,SCREEN,FREE + Sprites(255,0x34) + Line(0x38),Get("$dd04","$dd04","$dd04")),
    ("Sprites 5 to 7 and a bad line",70,SCREEN,FREE + Sprites(0xE0,0x34) + Line(0x38),Get("$dd04","$dd04","$dd04")),
    ("Sprites and a bad line, writing",70,SCREEN,FREE + Sprites(255,0x34) + Line(0x38),"    inc $0400\n    inc $0400\n" + Get("$dd04")),
    ("Sprites and a bad line, jumping",70,SCREEN,FREE + Sprites(255,0x34) + Line(0x38),"    jsr put\n    jsr put\n" + Get("$dd04")),
    ("A sprite's first line",70,BLANK,FREE + Sprites(1,0x20) + Line(0x1F),Get("$dd04","$dd04","$dd04")),
    ("A sprite's last line",70,BLANK,FREE + Sprites(1,0x18) + Line(0x2C),Get("$dd04","$dd04","$dd04")),
    ("Light pen : where, and its flag",70,BLANK,Pen(""),"    ldx #$ef\n    stx $dc01\n" + Get("$d013","$d014","$d019") + PENOFF),
    ("Light pen : only once a frame",20,BLANK,Pen("    ldx #$ef\n    stx $dc01\n    ldy #$ff\n    sty $dc01\n    #delay 100\n    stx $dc01\n"),Get("$d013","$d014") + PENOFF),
    ("Light pen : low as a frame starts",3,BLANK,Pen("    ldx #$ef\n    stx $dc01\n-   bit $d011\n    bpl -\n-   bit $d011\n    bmi -\n"),Get("$d013","$d014") + PENOFF),
    ("Sprites end before a bad line",70,SCREEN,FREE + Sprites(0xE0,0x26) + Line(0x3A),Get("$dd04","$dd04","$dd04")),
    ("Sprites end before a bad line, next",70,SCREEN,FREE + Sprites(0xE0,0x26) + Line(0x3B),Get("$dd04","$dd04","$dd04")),
    ("Sprites end after a bad line",70,SCREEN,FREE + Sprites(0xE0,0x27) + Line(0x3B),Get("$dd04","$dd04","$dd04")),
    ("Tall sprites before a bad line",70,SCREEN,FREE + Set("$d017","$ff") + Sprites(0xE0,0x21) + Line(0x4B),Get("$dd04","$dd04","$dd04")),
    ("Some sprites begin on a bad line",70,SCREEN,FREE + Sprites(255,0x32) + Set("$d009","$33") + Set("$d005","$33") + Line(0x33),Get("$dd04","$dd04","$dd04")),
    ("Sprites hit each other : when",70,SCREEN,Sprites(3,0x40) + "    lda $d01e\n" + Line(0x40),Get("$d01e")),
    ("Serial register's flag, sending",50,BLANK,StartA(9,"$51") + Set("$dc0c",0x55) + "    #delay 130\n",Get("$dc0d")),
    ("Serial register's flag, two sent",50,BLANK,StartA(9,"$51") + Set("$dc0c",0x55) + Set("$dc0c",0xAA) + "    #delay 170\n    lda $dc0d\n    #delay 120\n",Get("$dc0d")),
    ("Flags cleared by STA with an index",40,BLANK,StartA(20,"$11"),"    ldy #0\n    lda #1\n    sta $dc0d,y\n    lda $dc0d\n    jsr put\n"),
    ("Flags cleared by STA, before a carry",40,BLANK,StartA(20,"$11"),"    ldy #$80\n    lda #0\n    sta $dc8d,y\n    lda $dc0d\n    jsr put\n"),
    ("Nothing there : a blank line",70,BLANK,BUS + Line(0x20),Get("$de00")),
    ("Nothing there : sprites",70,BLANK,BUS + Sprites(255,0x18) + Line(0x1A),Get("$de00")),
    ("Nothing there : some sprites",70,BLANK,BUS + Sprites(0x52,0x18) + Line(0x1A),Get("$de00")),
    ("Nothing there : characters",70,SCREEN,BUS + Line(0x35),Get("$de00")),
    ("Nothing there : above the picture",70,SCREEN,BUS + Line(0x20),Get("$df00")),
    ("Colour RAM's top half",70,SCREEN,BUS + Line(0x35),Get("$d800")),
    ("Serial register's interrupt : when",50,BLANK,FREE + StartA(3,"$51") + Set("$dc0d","$88") + "    cli\n" + Set("$dc0c",0x55) + "    #delay 25\n",IRQGET),
]

#
#       The REU. Each test copies between $4000 and it, and count is where in a line it starts. What it does is then read, and how
#       long it took is seen by CIA 2's timer. CIA 1's or the VIC's interrupt can come as it copies.
#
def Reu(length,command,c64 = 0x4000,reu = 0,control = 0,mask = 0):           # All but the command
    s = "".join(f"    lda #{v}\n    sta $df{r:02x}\n" for r,v in ((2,c64 & 255),(3,c64 >> 8),(4,reu & 255),(5,(reu >> 8) & 255),(6,reu >> 16),(7,length & 255),(8,length >> 8),(9,mask),(10,control)))
    return s + f"    lda #{command}\n"
FILL = "    ldx #0\n-   txa\n    eor #$5a\n    sta $4000,x\n    sta $4100,x\n    inx\n    bne -\n"
READY = "    pha\n;\n"
SEND = FILL + Reu(0x200,0x90) + "    sta $df01\n    lda $df00\n"                # The REU has it too.
GO = "    sta $df01\n"
REGS = "".join(Get(f"$df{r:02x}") for r in range(12))
def Sum(): return "    ldx #0\n    lda #0\n    clc\n-   adc $4000,x\n    adc #1\n    inx\n    bne -\n    jsr put\n"
REUIRQ = """
    sta $df01
    inc $0400
    nop
    nop
    ldx $dd04
    nop
    nop
    nop
    sei
    lda $df00
    jsr put
    lda #$7f
    sta $dc0d
    lda #0
    sta $d01a
    lda save+1
    jsr put
"""
def Kind(n): return ("to it","from it","a swap","a comparison")[n]
REU = [("REU : registers",1,BLANK,"",REGS),
       ("REU : registers, written",1,BLANK,Reu(0x1234,0x4F,0x5678,0x9ABCD,0xC0,0) + GO,REGS),
       ("REU : one half of each written",1,BLANK,SEND + Set("$df02",0x33) + Set("$df05",0x44) + Set("$df08",0x55),REGS)]
for n in range(4):
    c = 0x90 + n
    REU += [(f"REU : {Kind(n)}, blank",70,BLANK,SEND + Reu(20,c) + READY + FREE + Line(0x20) + "    pla\n",GO + Get("$dd04","$df00")),
            (f"REU : {Kind(n)}, a bad line",70,SCREEN,SEND + "    sta $4003\n    sta $4100\n" * (n != 3) + Reu(40,c) + READY + FREE + Line(0x32) + "    pla\n",GO + Get("$dd04","$df00")),
            (f"REU : {Kind(n)}, 1 byte, a bad line",70,SCREEN,SEND + Reu(1,c) + READY + FREE + Line(0x32) + "    pla\n",GO + Get("$dd04","$df00")),
            (f"REU : {Kind(n)}, sprites",70,BLANK,SEND + Reu(50,c) + READY + FREE + Sprites(0x52,0x18) + Line(0x1A) + "    pla\n",GO + Get("$dd04","$df00")),
            (f"REU : {Kind(n)}, sprite 0",70,BLANK,SEND + Reu(50,c) + READY + FREE + Sprites(1,0x18) + Line(0x1A) + "    pla\n",GO + Get("$dd04","$df00")),
            (f"REU : {Kind(n)}, sprite 0's first line",70,BLANK,SEND + Reu(50,c) + READY + FREE + Sprites(1,0x1B) + Line(0x1A) + "    pla\n",GO + Get("$dd04","$df00")),
            (f"REU : {Kind(n)}, sprite 0 begins",70,BLANK,SEND + Reu(50,c) + READY + FREE + Sprites(1,0x1B) + Line(0x1B) + "    pla\n",GO + Get("$dd04","$df00")),
            (f"REU : {Kind(n)}, the registers after",1,BLANK,SEND + Reu(0x47,c,0x4010,0x10),GO + REGS),
            (f"REU : {Kind(n)}, and they are loaded",1,BLANK,SEND + Reu(0x47,c | 0x20,0x4010,0x10),GO + REGS),
            (f"REU : {Kind(n)}, the C64's fixed",1,BLANK,SEND + Reu(0x47,c,0x4010,0x20,0x80),GO + REGS + Sum() + Reu(0x100,0x91) + GO + Sum()),
            (f"REU : {Kind(n)}, its own fixed",1,BLANK,SEND + Reu(0x47,c,0x4010,0x20,0x40),GO + REGS + Sum() + Reu(0x100,0x91) + GO + Sum()),
            (f"REU : {Kind(n)}, past 512K",1,BLANK,SEND + Reu(0x20,c,0x4010,0x7FFF8),GO + REGS + Sum() + Reu(0x100,0x91) + GO + Sum()),
            (f"REU : {Kind(n)}, its interrupt",30,BLANK,FREE + SEND + Reu(9,c,0x4000,0,0,0xE0) + "    cli\n",REUIRQ),
            (f"REU : {Kind(n)}, a timer's interrupt",60,BLANK,SEND + Reu(30,c) + READY + FREE + Timer("$dc00",25) + Set("$dc0d","$81") + Set("$dc0e","$19") + "    pla\n    cli\n",REUIRQ),
            (f"REU : {Kind(n)}, the raster's interrupt",70,BLANK,SEND + Reu(40,c) + READY + FREE + Set("$d012","$22") + Set("$d019","$ff") + Set("$d01a",1) + Line(0x21) + "    pla\n    cli\n",REUIRQ)]
for at in (0,1,17,18,19):                                                   # Of 20
    REU.append((f"REU : byte {at} of 20 is different",12,BLANK,SEND + Set(f"$40{at:02x}",0) + Reu(20,0x93) + READY + FREE + "    pla\n",GO + Get("$dd04") + REGS))
REU += [("REU : two bytes at the end are different",12,BLANK,SEND + Set("$4012",0) + Set("$4013",0) + Reu(20,0x93) + READY + FREE + "    pla\n",GO + Get("$dd04") + REGS),
        ("REU : a comparison's interrupt",30,BLANK,FREE + SEND + Set("$4005",0) + Reu(20,0x93,mask = 0xA0) + "    cli\n",REUIRQ),
        ("REU : when $FF00 is written",20,BLANK,SEND + Reu(20,0x81) + GO + Set("$4000",0) + FREE + "    lda #$77\n","    ldx $df01\n    sta $ff00\n" + Get("$dd04","$4000","$ff00") + REGS),
        ("REU : $FF00 written when it isn't to be",1,BLANK,SEND + Reu(20,0x11) + GO + Set("$4000",0),"    sta $ff00\n" + Get("$4000") + REGS),
        ("REU : INC $DF01",30,BLANK,SEND + Reu(20,0x90) + "    and #$7f\n    sta $df01\n" + READY + FREE + "    pla\n","    asl $df01\n" + Get("$dd04") + REGS),
        ("REU : the timer, copied each cycle",20,BLANK,SEND + Reu(40,0x90,0xDD04,0x300,0x80) + READY + FREE + "    pla\n",GO + Reu(40,0x91,0x4000,0x300) + GO + Sum() + Get("$4000","$4001","$4027")),
        ("REU : the raster, copied each cycle",70,SCREEN,SEND + Reu(100,0x90,0xD012,0x300,0x80) + READY + Line(0x32) + "    pla\n",GO + Reu(100,0x91,0x4000,0x300) + GO + Sum() + Get("$4000","$4020","$4050")),
        ("REU : a timer started by it",20,BLANK,SEND + Set("$4000",0xFF) + Set("$4001",0xFF) + Set("$4002",0x11) + Set("$4003",0x11) + Set("$dd0e",0) + Reu(30,0x91,0xDD0E,0x100,0x80),"    pha\n    lda #$11\n    sta $4000\n    pla\n" + GO + Get("$dd04","$dd0e") + Set("$dd0e",0)),
        ("REU : page 0, there and back",1,BLANK,SEND + Set("$f0",0x99) + Reu(0x20,0x90,0xE0,0x400) + GO + Set("$f0",0),Reu(0x20,0x91,0xE0,0x400) + GO + Get("$f0")),
        ("REU : under the ROMs and chips",1,BLANK,SEND + Reu(0x100,0x91,0xD400,0) + GO + Set("$01","$34"),Get("$d400") + Set("$01","$35")),
        ("REU : a swap, and what is there",1,BLANK,SEND + "    ldx #0\n-   txa\n    sta $4000,x\n    inx\n    bne -\n" + Reu(0x80,0x92,0x4010,8) + GO,Sum() + Reu(0x100,0x91) + GO + Sum())]
TESTS += REU

START = f"more = {MORE}\nresults = {RESULTS}\n" + """
    * = $0801
    .word next,10
    .byte $9e
    .text "2061",0
next .word 0
zp = $fb
count = $fd
save = $02
delay .macro
    .if (\\1) % 5 == 1
    ldy #((\\1)-1)/5
    .elsif (\\1) % 5 == 3
    nop
    ldy #((\\1)-3)/5
    .elsif (\\1) % 5 == 0
    nop
    nop
    ldy #((\\1)-5)/5
    .elsif (\\1) % 5 == 2
    nop
    nop
    nop
    ldy #((\\1)-7)/5
    .else
    bit $ea
    ldy #((\\1)-4)/5
    .endif
d1  dey
    bne d1
    .cerror (>d1) != (>*), "a page is crossed"
    .endm
start sei
    lda #$7f
    sta $dc0d
    sta $dd0d
    lda $dc0d
    lda $dd0d
    lda #$35
    sta $01
    lda #0
    sta zp
    ldx #$2e
-   sta $d000,x
    dex
    bpl -
    lda #$1b
    sta $d011
    lda #8
    sta $d016
    lda #$14
    sta $d018
    lda #>results
    sta zp+1
    lda #<handler
    sta $fffe
    lda #>handler
    sta $ffff
    ldx #0
    lda #$ff
-   sta $3f00,x
    inx
    bne -
    ldx #7
    lda #$fc
-   sta $07f8,x
    dex
    bpl -
    ldx #14
    lda #100
-   sta $d000,x
    dex
    dex
    bpl -
    jmp tests
handler pha
    lda $dd04
    sta save+1
    lda $dc0d
    lda #$ff
    sta $d019
    pla
    rti
put sty save
    ldy #0
    sta (zp),y
    ldy save
    inc zp
    bne +
    inc zp+1
+   rts
    .align 256
;   sync : returns at exactly the same cycle of line $13. A place in a line is 0 to 6 cycles out, then
;   0 to 3, 0 to 1, and 0, as each time it is on the edge of a line that decides how long it waits.
sync bit $d011                              ; (Not line $10e)
    bmi sync
    lda #$0e
-   cmp $d012
    bne -
    ldx #$10
-   cpx $d012
    bne -
    inx
    #delay 52+more
    cpx $d012
    beq +
    nop
    bit $ea
+   inx
    #delay 52+more
    cpx $d012
    beq +
    bit $ea
+   inx
    #delay 53+more
    cpx $d012
    beq +
    nop
+   rts
tests
"""

def Test(n,test):
    name,cycles,mode,start,read = test
    before = ""
    if READY in start: before,start = start.split(READY);before += READY    # What takes long is done before a line is waited for.
    return f"""
test{n} .block
    lda #0
    sta count
loop
{before}-   bit $d011
    bpl -
    lda #{mode}
    sta $d011
    lda #0
    sta $d015
    jsr sync
    lda #<(end-2)
    sec
    sbc count
    sta vector+1
    lda #>(end-2)
    sbc #0
    sta vector+2
{start}
vector jmp end
    .fill 100,$c9
    .byte $c5,$ea
end
{read}
    inc count
    lda count
    cmp #{cycles}
    beq +
    jmp loop
+
    .bend
"""

ACKNOWLEDGE = ("    lda $dc0d\n    lda #$ff\n","    lda $dc0d\n    lda $df00\n    lda #$ff\n") # The handler, with an REU

def Build(tests,folder,pad = 0):                                            # pad moves them all on, if a delay crosses a page
    source,program = os.path.join(folder,"t.asm"),os.path.join(folder,"t.prg")
    with open(source,"w") as f:
        f.write((START.replace(*ACKNOWLEDGE) if tests[0][0].startswith("REU") else START) + f"    .fill {pad},$ea\n" + "".join(Test(n,t) for n,t in enumerate(tests)) + "done lda #$37\n    sta $01\n    lda #$1b\n    sta $d011\nstop jmp stop\n    .cerror * > $3f00, \"the program has reached the sprites\"\n")
    r = subprocess.run(["64tass","-a","--quiet","--labels=" + os.path.join(folder,"t.lbl"),"-o",program,source],capture_output = True,text = True)
    if "a page is crossed" in r.stderr and pad < 60: return Build(tests,folder,pad + 4)
    if r.returncode != 0: sys.exit(r.stderr[:2000])
    for l in open(os.path.join(folder,"t.lbl")):
        if l.split()[0] == "stop": return program,int(l.split("=")[1].strip().replace("$","0x"),0)

def Here(program,folder,frames,reu):
    dump = os.path.join(folder,"here.bin")
    os.makedirs(os.path.join(folder,"store"),exist_ok = True)
    subprocess.run([C64,*HERE,*(["-reu","512"] if reu else []),"-headless","-storage",os.path.join(folder,"store"),"-speed","0","-load",program,"-frames",str(frames),"-dump",dump],
                   stdout = subprocess.DEVNULL,timeout = 60)
    return open(dump,"rb").read()[RESULTS:]

def Vice(program,stop,folder,reu):
    dump,commands = os.path.join(folder,"vice.bin"),os.path.join(folder,"commands")
    open(commands,"w").write(f'break exec {stop:04x}\ncommand 1 "bsave \\"{dump}\\" 0 {RESULTS:04x} dfff"\n')
    vice = subprocess.Popen([VICE + "/src/x64sc","-config",os.path.join(folder,"rc"),"-directory",f"{VICE}/data/C64:{VICE}/data/DRIVES:{VICE}/data",
                    "-console",*(["-reu","-reusize","512"] if reu else []),"-VICIImodel",MODEL,"-cia1model",CIA,"-cia2model",CIA,"-sounddev","dummy","-warp","-limitcycles","200000000","-autostartprgmode","1","-moncommands",commands,"-autostart",program],
                   env = dict(os.environ,SDL_VIDEODRIVER = "dummy"),stdout = subprocess.DEVNULL,stderr = subprocess.DEVNULL,stdin = subprocess.DEVNULL)
    end = time.time() + 40
    while time.time() < end and vice.poll() is None and not (os.path.exists(dump) and os.path.getsize(dump) == 0xE000 - RESULTS): time.sleep(0.1)
    vice.kill();vice.wait()                                                 # (It waits for a command.)
    if not os.path.exists(dump): sys.exit("VICE didn't finish")
    return open(dump,"rb").read()

def Both(tests):                                                            # What each read, here and in VICE
    reu = tests[0][0].startswith("REU")
    with tempfile.TemporaryDirectory() as folder:
        program,stop = Build(tests,folder)
        with concurrent.futures.ThreadPoolExecutor() as pool:
            one,other = pool.submit(Here,program,folder,sum(t[1] for t in tests) * 2 + 600,reu),pool.submit(Vice,program,stop,folder,reu)
            size = sum(t[1] * t[4].count("jsr put") for t in tests)
            return one.result()[:size],other.result()[:size]

def Parts(tests):                                                           # Those that need an REU are run with one, by themselves
    for reu,most in ((False,MOST),(True,MOST_REU)):
        some = [t for t in tests if t[0].startswith("REU") == reu]
        for i in range(0,len(some),most): yield some[i:i + most]

def Main():
    words = [w for w in sys.argv[1:] if w != "-v"]
    tests = [t for t in TESTS if not words or words[0].lower() in t[0].lower()]
    with concurrent.futures.ThreadPoolExecutor() as pool:
        parts = list(pool.map(Both,Parts(tests)))
    here,vice = b"".join(p[0] for p in parts),b"".join(p[1] for p in parts)
    at,wrong = 0,0
    for name,cycles,mode,start,read in tests:
        size = cycles * read.count("jsr put")
        a,b = here[at:at + size],vice[at:at + size]
        different = sum(x != y for x,y in zip(a,b))
        wrong += different != 0
        print("{0:38} {1}".format(name,"the same" if different == 0 else "{0} of {1} different".format(different,size)))
        if different and "-v" in sys.argv:                                  # Each : the cycle, here, VICE's
            n = size // cycles
            print("   " + "  ".join("{0}: {1} {2}".format(i,a[i * n:i * n + n].hex(),b[i * n:i * n + n].hex()) for i in range(cycles) if a[i * n:i * n + n] != b[i * n:i * n + n]))
        at += size
    print("{0} of {1} tests are the same as VICE's".format(len(tests) - wrong,len(tests)))
    return wrong != 0

if __name__ == "__main__": sys.exit(Main())
