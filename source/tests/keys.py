# *******************************************************************************************
# *******************************************************************************************
#
#       Name :      keys.py
#       Purpose :   Keys that are let go at once : the debugger, menu and RESTORE still see them.
#       Date :      29th December 2026
#       Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
#
# *******************************************************************************************
# *******************************************************************************************
#
#   keys.py [program]       Each key goes down and up in the same moment, before anything can look at it.
#

import os,subprocess,sys,tempfile,time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0,os.path.join(HERE,"..","scripts"))
import control

PORT = 18150
SCROLL_LOCK,F5,ESC,F7,CTRL_F11,PAGE_DOWN = "47","3E","29","40","01 44","4E"

def Tap(link,key):
    link._Send("KEYS {0}\nKEYS 00\n".format(key if " " in key else "00 " + key).encode())
    link._ReadLine(5);link._ReadLine(5)
    time.sleep(0.3)

def IsRunning(link):
    seen = set()
    for i in range(4):
        seen.add(link.Command("STATS").split()[3])                              # Frames
        time.sleep(0.1)
    return len(seen) > 1

def PC(link):
    return link.Command("REGS").split()[5]

def Main():
    program = sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE,"..","..","build","c64")
    failed = []
    def Check(name,ok):
        print("{0:5} {1}".format("ok" if ok else "WRONG",name))
        if not ok: failed.append(name)
    with tempfile.TemporaryDirectory() as storage:
        p = subprocess.Popen([program,"-headless","-storage",storage,"-control",str(PORT)],stdout = subprocess.DEVNULL,stderr = subprocess.DEVNULL)
        try:
            time.sleep(4)
            link = control.Link("tcp:localhost:{0}".format(PORT))
            for run in (F5,ESC,SCROLL_LOCK):
                Tap(link,SCROLL_LOCK);Check("Scroll Lock stops it",not IsRunning(link))
                before = PC(link);Tap(link,F7);Check("F7 steps",PC(link) != before and not IsRunning(link))
                Tap(link,run);Check("Key {0} runs it".format(run),IsRunning(link))
            Tap(link,CTRL_F11);Check("Ctrl-F11 opens the menu",not IsRunning(link))
            Tap(link,SCROLL_LOCK);Tap(link,CTRL_F11);Check("and closes it, and what was pressed in it isn't the debugger's",IsRunning(link))
            link.Command("POKE","C000","EE20D0AD0DDD40");link.Command("POKE","0318","00C0") # NMI : the border's next colour
            colours = [int(link.Command("IO","D020"),16) & 15]
            for i in range(5):
                Tap(link,PAGE_DOWN);colours.append(int(link.Command("IO","D020"),16) & 15)
            Check("RESTORE is seen once each time",all((b - a) & 15 == 1 for a,b in zip(colours,colours[1:])))
        finally:
            p.kill();p.wait()
    print("{0} wrong".format(len(failed)))
    return 1 if failed else 0

sys.exit(Main())
