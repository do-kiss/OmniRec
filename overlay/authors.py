"""Set the author per NACP language before elf2nro embeds it."""
import sys
from pathlib import Path
path=Path(sys.argv[1])
data=bytearray(path.read_bytes())
assert len(data)==0x4000 and data.startswith(b'OmniRec\0')
for i in range(16):
    # NACP language order differs from SetLanguage. 13/14 are zh-Hant/Hans.
    start=i*0x300+0x200
    author="忘忧" if i in (13,14) else "dokiss"
    data[start:start+0x100]=author.encode().ljust(0x100,b'\0')
path.write_bytes(data)
