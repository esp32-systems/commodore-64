#!/usr/bin/env python3
# *******************************************************************************************
# *******************************************************************************************
#
#       Name :      machine.py
#       Purpose :   What belongs to the Commodore 64 in control.py.
#       Date :      27th December 2026
#       Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
#
# *******************************************************************************************
# *******************************************************************************************
#
#       control.py is the same in every emulator. The settings, and what they do, are at its start.
#
# *******************************************************************************************
# *******************************************************************************************

import time
from control import *

NAME = "the Commodore 64"
GREETING = "C64CONTROL"
ROMS = "commodore-64"
HAS = "sound network profile regs load type joy mouse nmi screen start try"
START_DIRECTORY = "/software/commodore-64"
FRAME_RATE = 985248 / (312 * 63)   # 50.12 frames a second
REGISTERS = ["A","X","Y","S","P","PC","PORT"]
REGISTER_ROW = [7]
FLAGS = ("P","NV-BDIZC")
JOYSTICK = { "up":1,"down":2,"left":4,"right":8,"fire":16 }
PLAYERS = { "1":"1","2":"2" }
DRIVES = { "8":"8","9":"9","10":"A","11":"B" }
CART_WORD = "CARTRIDGE"
TYPING = (5,0)
MEMORIES = { "ram":("RAM",None,"the RAM, without the ROMs or a cartridge over it") }

#
#       The text on the screen, from the picture's own registers.
#
def ScreenLines(link):
    width,height = 40,25
    data = bytes.fromhex(link.Command("SCREEN"))
    lines = []
    for y in range(height):
        row = [ c & 0x7F for c in data[y * width:(y + 1) * width] ]
        lines.append("".join(chr(c + 0x40) if c < 0x20 else chr(c) if c < 0x40 else chr(c) if 0x41 <= c < 0x5B or 0x61 <= c < 0x7B else "." for c in row).rstrip())
    return lines

def InDrive(link,drive,name = None):                                            # (A drive always has something : a directory, / for none.)
    if name is not None and TakenOut(name): name = "/"
    return Text(link.Command("DISK",drive,*([ Name(name) ] if name is not None else []),timeout = 60))

@Command("tape [name | -] [play | stop | rewind]","what tape is in and where it is, or change it, or press a button","media",words = (0,2))
def TapeCommand(link,storage,words,args):
    moves = { "stop":"0","play":"1","rewind":"2" }
    reply = link.Command("TAPE",*[ moves[w] if w in moves else Given(w) for w in words ],timeout = 60).split()
    state = int(reply[1],16)
    print("{0}, at {1}%, {2}".format(Text(reply[2]) if len(reply) > 2 else "nothing",int(reply[0],16),"turning" if state & 2 else "PLAY is down" if state else "stopped"))

@Command("cart [name | -]","what cartridge is in, or change it, and restart","media",(0,1))
def Cart(link,storage,words,args):
    ShowIn("cartridge",Text(link.Command(CART_WORD,*[ Given(w) for w in words ],timeout = 60)).replace(",",", "))
    if words: link.Command("RESET")

@Command("freeze","press the cartridge's button, if it has one","media")
def Freeze(link,storage,words,args):
    link.Command("FREEZE")

@Command("display [seconds] [1|3]","how drawing keeps up with the display (default : 10 seconds), or change its frame buffers first",words = (0,2))
def DisplayCommand(link,storage,words,args):
    link.Command("DISPLAY",*words[1:])
    time.sleep(float(words[0]) if words else 10)
    buffers,frames,longest,late,margin,line,repeated,missed,spare,slowest,behind,busy = [ int(v) for v in link.Command("DISPLAY").split() ]
    if buffers == 0:
        print("(The PC's window is drawn all at once.)")
        return
    print("{0} frame buffer{1}, {2} frames drawn, the longest in {3}us".format(buffers,"" if buffers == 1 else "s",frames,longest))
    print("The longest frame took core 0 {0}us. {1} weren't drawn as it was late, and {2} as the last was still being drawn".format(slowest,behind,busy))
    if buffers == 1:
        print("{0} lines were late. The worst was line {1}, {2}us {3}".format(late,line,abs(margin),"late" if margin < 0 else "early"))
    else:
        print("{0} were shown again, {1} were never shown, and one was ready only {2}us before it was wanted".format(repeated,missed,spare))

@Command("turbo [0|1]","the 6510 as fast as it will go, or not",words = (0,1))
def TurboCommand(link,storage,words,args):
    print("turbo" if link.Command("TURBO",*words) == "1" else "1MHz")

@Command("io <address> [value]","read a chip's register, or write it","memory",words = (1,2))
def IoCommand(link,storage,words,args):
    print(link.Command("IO",*[ "{0:X}".format(Number(w)) for w in words ]))
