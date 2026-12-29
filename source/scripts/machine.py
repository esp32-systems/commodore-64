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

from control import *

NAME = "the Commodore 64"
GREETING = "C64CONTROL"
ROMS = "commodore-64"
HAS = "sound network profile regs load type joy mouse nmi screen"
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
    def IO(a): return int(link.Command("IO","{0:X}".format(a)),16)
    width,height = 40,25
    start = (~IO(0xDD00) & 3) * 0x4000 + (IO(0xD018) >> 4) * 0x400
    data = ReadMemory(link,start,width * height,"RAM")
    lines = []
    for y in range(height):
        row = [ c & 0x7F for c in data[y * width:(y + 1) * width] ]
        lines.append("".join(chr(c + 0x40) if c < 0x20 else chr(c) if c < 0x40 else chr(c) if 0x41 <= c < 0x5B or 0x61 <= c < 0x7B else "." for c in row).rstrip())
    return lines

def InDrive(link,drive,name = None):                                            # (A drive always has something : a directory, / for none.)
    if name is not None and TakenOut(name): name = "/"
    return Text(link.Command("DISK",drive,*([ Name(name) ] if name is not None else []),timeout = 60))

@Command("cart [name | -]","what cartridge is in, or change it, and restart","media",(0,1))
def Cart(link,storage,words,args):
    ShowIn("cartridge",Text(link.Command(CART_WORD,*[ Given(w) for w in words ],timeout = 60)).replace(",",", "))
    if words: link.Command("RESET")

@Command("turbo [0|1]","the 6510 as fast as it will go, or not",words = (0,1))
def TurboCommand(link,storage,words,args):
    print("turbo" if link.Command("TURBO",*words) == "1" else "1MHz")

@Command("io <address> [value]","read a chip's register, or write it","memory",words = (1,2))
def IoCommand(link,storage,words,args):
    print(link.Command("IO",*[ "{0:X}".format(Number(w)) for w in words ]))
