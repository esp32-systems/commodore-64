# *******************************************************************************************
# *******************************************************************************************
#
#       Name :      getroms.py
#       Purpose :   Copies the C64's ROMs from VICE's data, if they are the right ones.
#       Date :      25th December 2026
#       Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
#
# *******************************************************************************************
# *******************************************************************************************
#
#       python3 getroms.py <vice's data directory> [directory]
#
#       The second is build/roms/commodore-64 if not given, where the PC's emulator looks as well as in
#       /systems/roms/commodore-64 on its storage. "control.py roms" sends them from there to the SD card. Any that
#       aren't there, or aren't right, are listed : the rest are still copied. See documents/roms.md.
#
import hashlib,os,sys

TARGET = os.path.join(os.path.dirname(os.path.abspath(__file__)),"../../build/roms/commodore-64")
ROMS = {                                                                        # SHA-256 of each
    "C64/basic-901226-01.bin":"89878cea0a268734696de11c4bae593eaaa506465d2029d619c0e0cbccdfa62d",
    "C64/kernal-901227-03.bin":"83c60d47047d7beab8e5b7bf6f67f80daa088b7a6a27de0d7e016f6484042721",
    "C64/chargen-901225-01.bin":"fd0d53b8480e86163ac98998976c72cc58d5dd8eb824ed7b829774e74213b420",
    "DRIVES/dos1541-325302-01+901229-05.bin":"d1d45afb46fd4e2b48d93ca367b889d75654a3b7acf73044e51f6d880c09369e",
}

if len(sys.argv) < 2: sys.exit("getroms.py <vice's data directory> [directory]")
target = sys.argv[2] if len(sys.argv) > 2 else TARGET
os.makedirs(target,exist_ok = True)
bad = 0
for name,sha in ROMS.items():
    try: data = open(os.path.join(sys.argv[1],name),"rb").read()
    except OSError: data = b""
    if hashlib.sha256(data).hexdigest() != sha:
        print("{0} {1}".format(name,"isn't the right ROM" if data else "isn't there"));bad += 1
        continue
    with open(os.path.join(target,os.path.basename(name)),"wb") as f: f.write(data)
print("{0} of {1} ROMs, in {2}".format(len(ROMS) - bad,len(ROMS),target))
sys.exit(1 if bad else 0)
