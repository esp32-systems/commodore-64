#!/usr/bin/env python3
# *******************************************************************************************
# *******************************************************************************************
#
#       Name :      freeze.py
#       Purpose :   Presses the button of each type of cartridge that has one.
#       Date :      29th December 2026
#       Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
#
# *******************************************************************************************
# *******************************************************************************************
#
#       freeze.py <roms> [port]
#
#       roms is the directory with the C64's ROMs. It makes a small cartridge of each type, with 64tass. That puts a
#       program in RAM, which turns the cartridge off and then counts. The button must bring the cartridge back, with
#       its own NMI routine at $E000, and that must be able to turn it off again, and go back to the counting.
#
import os,shutil,struct,subprocess,sys,tempfile,time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0,os.path.join(HERE,"../../scripts"))
import control

C64 = os.path.join(HERE,"../../../build/c64")
ENV = dict(os.environ,SDL_VIDEODRIVER = "dummy",SDL_AUDIODRIVER = "dummy")
TYPES = {                                                                       # Type, EXROM, GAME, banks, 16K banks, how it is turned off
    "action":(1,0,1,4,False,0xDE00,0x44),"kcs":(2,0,0,1,True,0xDE02,0),"final3":(3,0,0,4,True,0xDFFF,0x70),
    "atomic":(9,0,1,4,False,0xDE00,0x44),"ocean":(5,0,1,16,False,0xDE00,0)
}
NOBUTTON = ("ocean",)
SOURCE = '''
        *=$8000
        .word start,start
        .byte $C3,$C2,$CD,$38,$30
start   sei
        cld
        ldx #$ff
        txs
        lda #$37
        sta $01
        lda #$2f
        sta $00
        lda #$7f
        sta $dc0d
        sta $dd0d
        lda $dd0d
        ldx #0
-       lda main,x
        sta $0900,x
        inx
        cpx #mainend-main
        bne -
        lda #0
        sta $0a00
        sta $0a01
        sta $0a02
        jmp $0900
main    lda #OFF
        sta REG
-       inc $0a00
        bne -
        inc $0a01
        jmp $0905
mainend
nmi     pha
        inc $0a02
        lda #OFF
        jmp $0900+back-main
        .cerror *>$9000
'''
SOURCE = SOURCE.replace("mainend\n","back    sta REG\n        pla\n        rti\nmainend\n") + "        *=$9ffa\n        .word nmi-$8000+$e000,start,nmi-$8000+$e000\n"

def Make(directory,name):
    kind,exrom,game,banks,both,register,off = TYPES[name]
    source,binary = os.path.join(directory,name + ".asm"),os.path.join(directory,name + ".bin")
    with open(source,"w") as f: f.write("REG = ${0:04X}\nOFF = ${1:02X}\n".format(register,off) + SOURCE)
    subprocess.run(["64tass","-b","-q","-o",binary,source],check = True)
    rom = open(binary,"rb").read()
    if both: rom += rom
    out = b"C64 CARTRIDGE   " + struct.pack(">IHHBB",0x40,0x100,kind,exrom,game) + bytes(6) + name.upper().encode().ljust(32,b"\0")
    for b in range(banks): out += b"CHIP" + struct.pack(">IHHHH",16 + len(rom),0,b,0x8000,len(rom)) + rom
    with open(os.path.join(directory,name + ".crt"),"wb") as f: f.write(out)

def Try(directory,name,port):
    Make(directory,name)
    emulator = subprocess.Popen([C64,"-storage",directory,"-headless","-speed","0","-control",str(port),"-cart","/" + name + ".crt"],
                                env = ENV,stdout = subprocess.DEVNULL,stderr = subprocess.DEVNULL)
    try:
        time.sleep(1);link = control.Link("tcp:localhost:" + str(port));link.Command("PAUSE")
        def Run(frames): link.Command("RUN","{0:X}".format(frames));control.WaitFrames(link,30)
        def Look(): m = control.ReadMemory(link,0x0A00,3);return m[0] + m[1] * 256,m[2]
        Run(200);before,pressed = Look();Run(2);after,pressed = Look()
        if before == after or pressed != 0: return "the program doesn't run"
        try: link.Command("FREEZE")
        except Exception: return "ok, it has no button" if name in NOBUTTON else "IT HAS NO BUTTON"
        if name in NOBUTTON: return "IT HAS A BUTTON"
        Run(3);first,pressed = Look();Run(3);second,again = Look()
        if pressed != 1 or again != 1: return "THE BUTTON DID NOTHING" if pressed == 0 else "IT CAME {0} TIMES".format(again)
        return "ok" if first != second else "IT DIDN'T GO BACK"
    finally:
        emulator.kill();emulator.wait()

if len(sys.argv) < 2: sys.exit("freeze.py <roms> [port]")
work = tempfile.mkdtemp()
os.makedirs(os.path.join(work,"systems/roms"));os.symlink(os.path.abspath(sys.argv[1]),os.path.join(work,"systems/roms/commodore-64"))
results = [ (name,Try(work,name,int(sys.argv[2]) if len(sys.argv) > 2 else 18190)) for name in TYPES ]
for name,result in results: print("{0:<10}{1}".format(name,result))
shutil.rmtree(work)
sys.exit(any(not r.startswith("ok") for n,r in results))
