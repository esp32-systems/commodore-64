#!/usr/bin/env python3
# *******************************************************************************************
# *******************************************************************************************
#
#       Name :      tapes.py
#       Purpose :   Loads tapes that it makes, quickly and as slowly as a real one, and looks at what got to memory.
#       Date :      29th December 2026
#       Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
#
# *******************************************************************************************
# *******************************************************************************************
#
#       tapes.py [part of a name]           Some seconds. It needs build/c64, its ROMs, and 64tass.
#
#       Each tape starts with a program in the KERNAL's own blocks. Then most have DATA, as shorter waves : less than
#       264 cycles is a 0, and more is a 1. The program has a loader for that, of one of the kinds that games had :
#
#           polls       It looks at the FLAG line itself, and a timer that ran out or didn't is the bit.
#           counts      The same, but it reads the timer, to see how much is left.
#           interrupts  The FLAG line interrupts, while the program waits for a byte in memory to change.
#           over vectors  The KERNAL's block is loaded over its own variables, so that it starts by itself.
#
import concurrent.futures,os,subprocess,sys,tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
C64 = os.path.normpath(os.path.join(HERE,"../../../build/c64"))
QUIET = dict(os.environ,SDL_VIDEODRIVER = "dummy",SDL_AUDIODRIVER = "dummy")
DATA = bytes((i * 7 + (i >> 8) * 31 + (i * i >> 5)) & 255 for i in range(0x900))
TO = 0x4000
SHORT,MEDIUM,LONG = 0x30,0x42,0x56
ZERO,ONE = 0x1A,0x28

# *******************************************************************************************
#
#                                       Making tapes
#
# *******************************************************************************************

def Byte(d):                                                                    # As the KERNAL has it
    waves = [ LONG,MEDIUM ]
    for bit in [ d >> i & 1 for i in range(8) ] + [ 1 ^ bin(d).count("1") & 1 ]:
        waves += [ MEDIUM,SHORT ] if bit else [ SHORT,MEDIUM ]
    return waves

def Block(data,leader,first = True,wrong = ()):                                 # wrong : bytes that are bad in the first copy
    check = 0
    for d in data: check ^= d
    waves = []
    for copy in (0x80,0):
        waves += [ SHORT ] * (leader if copy else 0x4F)
        for d in range(9,0,-1): waves += Byte(copy | d)
        for i,d in enumerate(data):
            b = Byte(d)
            if copy and i in wrong: b[2:4] = b[3],b[2]                          # (A bit, but not its parity)
            waves += b
        waves += Byte(check) + [ LONG,SHORT ]
    return waves + [ SHORT ] * 0x4E

def File(start,data,name,kind = 1,wrong = ()):
    end = start + len(data)
    header = bytes([ kind,start & 255,start >> 8,end & 255,end >> 8 ]) + name.encode().ljust(187)
    return Block(header,0x1000,wrong = wrong) + [ -40000 ] + Block(data,0x700,wrong = wrong) + [ -200000 ]

def Turbo(data):
    waves,check = [],0
    for d in data: check ^= d
    for d in [ 2 ] * 200 + [ 0x52 ] + list(data) + [ check,0,0 ]: waves += [ ONE if d >> i & 1 else ZERO for i in range(7,-1,-1) ]
    return waves

def Tap(waves,version = 1):                                                     # A negative one is a gap, in cycles
    out = b""
    for w in waves:
        if version == 2:                                                        # Half waves
            out += bytes([ w // 2,w - w // 2 ]) if w > 0 else b"".join(b"\0" + (n).to_bytes(3,"little") for n in (-w // 2,-w - -w // 2))
        elif w > 0: out += bytes([ w ])
        else: out += b"\0" + ((-w).to_bytes(3,"little") if version == 1 else b"")
    return b"C64-TAPE-RAW" + bytes([ version,0,0,0 ]) + len(out).to_bytes(4,"little") + out

def T64(files):
    head = b"C64S tape image file".ljust(32,b"\0") + bytes([ 0,1,len(files),0,len(files),0,0,0 ]) + b"TEST".ljust(24)
    at,entries,body = 64 + 32 * len(files),b"",b""
    for name,start,data in files:
        end = start + len(data)
        entries += bytes([ 1,0x82,start & 255,start >> 8,end & 255,end >> 8,0,0 ]) + (at + len(body)).to_bytes(4,"little") + bytes(4) + name.encode().ljust(16)
        body += data
    return head + entries + body

# *******************************************************************************************
#
#                                       The loaders
#
# *******************************************************************************************

START = """
        * = $0801
        .word next,10
        .byte $9e
        .text "2064",0
next    .word 0
        * = $0810
start   sei
        lda #$0b
        sta $d011
        lda #$07                    ; The motor
        sta $01
        sta $c0
        lda #<264
        sta $dd06
        lda #>264
        sta $dd07
        lda #0
        sta $fd
        lda #<TO
        sta $fb
        lda #>TO
        sta $fc
        lda #$7f
        sta $dc0d
        sta $dd0d
        lda $dc0d
"""
BODY = """
sync    jsr getbit
        rol $fe
        lda $fe
        cmp #$02
        bne sync
again   jsr getbyte
        cmp #$02
        beq again
        cmp #$52
        bne sync
        ldy #0
data    jsr getbyte
        sta ($fb),y
        eor $fd
        sta $fd
        inc $fb
        bne same
        inc $fc
same    lda $fb
        cmp #<TO+SIZE
        bne data
        lda $fc
        cmp #>TO+SIZE
        bne data
        jsr getbyte
        eor $fd
        sta $cfff                   ; 0 if it is right
        lda #$5a
        sta $cffe
stop    jmp stop
getbyte lda #1
        sta $fe
more    jsr getbit
        rol $fe
        bcc more
        lda $fe
        rts
"""
POLLS = START + BODY + """
getbit  lda #$10
wait    bit $dc0d
        beq wait
        lda $dd0d
        pha
        lda #$19
        sta $dd0f
        pla
        lsr a
        lsr a
        rts
"""
COUNTS = (START + BODY + """
getbit  lda $dc0d
        and #$10
        beq getbit
        ldx $dd07                   ; $ff if it has gone past 0
        lda #$11
        sta $dd0f
        cpx #$80
        rts
""").replace("lda #<264\n        sta $dd06\n        lda #>264\n        sta $dd07","lda #<264\n        sta $dd06\n        lda #>264\n        sta $dd07\n        lda #$ff\n        sta $dd04")
COUNTS = COUNTS.replace("lda #<264","lda #<$8000+264").replace("lda #>264","lda #>$8000+264").replace("cpx #$80","txa\n        eor #$80\n        asl a")
INTERRUPTS = START + """
        lda #<came
        sta $0314
        lda #>came
        sta $0315
        lda #$90
        sta $dc0d
        lda #0
        sta mode
        cli
wait    lda mode
        cmp #3
        bne wait
        sei
        lda sum
        sta $cfff
        lda #$5a
        sta $cffe
stop    jmp stop
mode    .byte 0
value   .byte 0
sum     .byte 0
came    lda $dc0d
        lda $dd0d
        pha
        lda #$19
        sta $dd0f
        pla
        lsr a
        lsr a
        rol value
        ldx mode
        bne synced
        lda value
        cmp #$02
        bne done
        inc mode
        lda #1
        sta value
        jmp done
synced  bcc done
        lda value
        ldx #1
        stx value
        ldx mode
        cpx #2
        beq store
        cmp #$52
        bne done
        inc mode
        bne done
store   tax
        eor sum
        sta sum
        lda $fc
        cmp #>TO+SIZE
        bne into
        inc mode
        bne done
into    txa
        ldy #0
        sta ($fb),y
        inc $fb
        bne done
        inc $fc
done    jmp $ea81
"""
VECTORS = """                       ; From $029f : what the KERNAL will put back as the interrupt's address
        * = $029f
        .word begin
        .byte $00,$91,$91,$91,$00,$01 ; (It is using these.)
begin   lda #$7f
        sta $dc0d
        lda $dc0d
        sei
        lda #0
        sta $cfff
        lda #$5a
        sta $cffe
        ldx #0
copy    lda more,x
        sta TO,x
        inx
        bne copy
stop    jmp stop
more
"""

def Assemble(source,folder,name):
    text,program = os.path.join(folder,name + ".asm"),os.path.join(folder,name + ".bin")
    with open(text,"w") as f: f.write("TO = ${0:04x}\nSIZE = {1}\n".format(TO,len(DATA)) + source)
    r = subprocess.run([ "64tass","-a","--quiet","-o",program,text ],capture_output = True,text = True)
    if r.returncode != 0: sys.exit(name + "\n" + r.stderr[:2000])
    data = open(program,"rb").read()
    return data[0] | data[1] << 8,data[2:]

# *******************************************************************************************
#
#                                       The tests
#
# *******************************************************************************************

def Run(tape,options,frames,store):
    dump = os.path.join(store,"dump")
    subprocess.run([ C64,"-storage",store,"-headless","-speed","0","-frames",str(frames),"-dump",dump,*options ],env = QUIET,stdout = subprocess.DEVNULL,stderr = subprocess.DEVNULL,timeout = 120)
    return open(dump,"rb").read()

def Screen(memory): return "".join(chr(c + 64) if c < 32 else chr(c) if c < 64 else "." for c in (c & 127 for c in memory[0x400:0x7E8]))

BASIC = 0x0801
LINES = bytes([ 0x0B,0x08,10,0,0x99,0x20 ]) + b"1" + bytes([ 0 ])               # 10 PRINT 1
def Program(size):                                                              # That, and enough REMs to be this long
    out,at = b"",BASIC
    def Line(n,text):
        nonlocal out,at
        at += len(text) + 5
        out += bytes([ at & 255,at >> 8,n & 255,n >> 8 ]) + text + b"\0"
    Line(10,b"\x99 6\xac7")                                                       # PRINT 6*7
    n = 20
    while len(out) < size: Line(n,b"\x8f " + bytes(65 + (n + i) % 26 for i in range(60)));n += 10
    return out + b"\0\0"

def Tests(folder):
    program = Program(1000)
    def Loaded(memory): return memory[BASIC:BASIC + len(program)] == program and " 42 " in Screen(memory)
    def Turbos(memory): return memory[TO:TO + len(DATA)] == DATA and memory[0xCFFF] == 0 and memory[0xCFFE] == 0x5A
    def Mended(memory): return Loaded(memory) or "?LOAD  ERROR" in Screen(memory) # (The KERNAL can't, for these, nor in VICE. Quickly, it is.)
    wrong = { 3,40,100 }
    yield "KERNAL blocks","tap",Tap(File(BASIC,program,"TEST")),[],3600,Loaded
    yield "KERNAL blocks, version 0","tap",Tap(File(BASIC,program,"TEST"),0),[],3600,Loaded
    yield "KERNAL blocks, version 2","tap",Tap(File(BASIC,program,"TEST"),2),[],3600,Loaded
    yield "The first copy is bad","tap",Tap(File(BASIC,program,"TEST",wrong = wrong)),[],3600,Mended
    yield "10% slower","tap",Tap([ w * 11 // 10 for w in File(BASIC,program,"TEST") ]),[],3800,Loaded
    yield "The second file, by name","tap",Tap(File(BASIC,Program(400),"ONE") + [ -8000000 ] + File(BASIC,program,"TWO")),[ "-type",'load"two"\\nrun\\n' ],9000,Loaded
    yield "NTSC","tap",Tap(File(BASIC,program,"TEST")),[ "-ntsc" ],4200,Loaded
    yield "A .t64's second file","t64",T64([ ("ONE",BASIC,LINES + b"\0\0"),("TWO",BASIC,program) ]),[ "-type",'load"two"\\nrun\\n' ],900,Loaded
    yield "A .t64","t64",T64([ ("ONE",BASIC,program) ]),[],900,Loaded
    big = LINES + b"\0\0" + bytes((i * 7 + (i >> 8)) & 255 for i in range(0xE800 - BASIC - len(LINES) - 2))
    yield "A .t64 under all of the ROMs","t64",T64([ ("ONE",BASIC,big) ]),[],900,lambda memory: memory[BASIC + 2:BASIC + len(big)] == big[2:] and "?LOAD" not in Screen(memory)
    for name,source in (("polls",POLLS),("counts",COUNTS),("interrupts",INTERRUPTS)):
        start,code = Assemble(source,folder,name)
        yield "Turbo, " + name,"tap",Tap(File(start,code,"TURBO") + Turbo(DATA) + [ -100000 ]),[],3600,Turbos
    start,code = Assemble(VECTORS,folder,"vectors")
    yield "Over vectors","tap",Tap(File(start,code + DATA[:0x100][:0x314 - start - len(code)],"OVER",3)),[],3600,lambda m : m[0xCFFE] == 0x5A and m[TO:TO + 8] == DATA[:8]

def Main():
    words = [ w for w in sys.argv[1:] if w != "-v" ]
    failed = done = 0
    with tempfile.TemporaryDirectory() as folder,concurrent.futures.ThreadPoolExecutor(max_workers = 8) as pool:
        jobs = []
        for n,(name,kind,data,options,frames,check) in enumerate(Tests(folder)):
            if words and words[0].lower() not in name.lower(): continue
            for speed in ([],[ "-slowtape" ]):
                store = os.path.join(folder,"{0}{1}".format(n,len(speed)))
                os.mkdir(store)
                with open(os.path.join(store,"test." + kind),"wb") as f: f.write(data)
                start = [ "-tape","/test." + kind ] if options and "-type" in options else [ "-start","/test." + kind ]
                quick = not speed
                jobs.append((name + (", quickly" if quick else ", as a real one"),check,pool.submit(Run,None,start + options + speed,900 if quick else frames,store)))
        for name,check,job in jobs:
            memory = job.result();right = check(memory);done += 1;failed += not right
            print("{0:<50} {1}".format(name,"right" if right else "WRONG"))
            if not right and "-v" in sys.argv:
                s = Screen(memory)
                for i in range(0,1000,40):
                    if s[i:i + 40].strip(" @"): print("    " + s[i:i + 40])
    print("{0} of {1} are right".format(done - failed,done))
    sys.exit(1 if failed else 0)

if __name__ == "__main__": Main()
