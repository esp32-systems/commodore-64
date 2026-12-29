# *******************************************************************************************
# *******************************************************************************************
#
#       Name :      restart.py
#       Purpose :   Reset, or starting a file, is turning it off and on : nothing of the last game is left.
#       Date :      29th December 2026
#       Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
#
# *******************************************************************************************
# *******************************************************************************************
#
#   restart.py [program]    A program with CBM80 is put at $8000, which the KERNAL would start.
#

import os,subprocess,sys,tempfile,time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0,os.path.join(HERE,"..","scripts"))
import control

PORT = 18151
LEFT = bytes([ 0x09,0x80,0x09,0x80,0xC3,0xC2,0xCD,0x38,0x30,0x4C,0x09,0x80 ])   # Its starts, CBM80, and JMP $8009
GAME = bytes([ 0x01,0x08,0x0B,0x08,0x0A,0x00,0x9E ]) + b"2061" + bytes([ 0,0,0,0x4C,0x0D,0x08 ]) # 10 SYS 2061, and JMP to itself

def Run(link,frames):
    link.Command("RUN","{0:X}".format(frames))
    control.WaitFrames(link,30)

def Main():
    program = sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE,"..","..","build","c64")
    failed = 0
    with tempfile.TemporaryDirectory() as storage:
        with open(os.path.join(storage,"game.prg"),"wb") as f: f.write(GAME)
        p = subprocess.Popen([program,"-headless","-speed","0","-storage",storage,"-control",str(PORT)],stdout = subprocess.DEVNULL,stderr = subprocess.DEVNULL)
        try:
            for i in range(100):
                try: link = control.Link("tcp:localhost:" + str(PORT));break
                except Exception: time.sleep(0.05)
            link.Command("PAUSE");Run(link,150)
            for name,command,low,high in (("RESET",[ "RESET" ],0xE000,0xFFFF),("START",[ "START",control.Name("/game.prg") ],0x080D,0x080D)):
                control.WriteMemory(link,0x8000,LEFT)
                link.Command(*command);Run(link,250)
                pc = int(link.Command("REGS").split()[5],16)
                ok = low <= pc <= high
                print("{0:5} {1} : at ${2:04X}".format("ok" if ok else "WRONG",name,pc))
                failed += not ok
        finally:
            p.kill();p.wait()
    print("{0} wrong".format(failed))
    return 1 if failed else 0

sys.exit(Main())
