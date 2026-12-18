# Preserve the original FlipClock cartridge identity and startup header.
from pathlib import Path
import sys
p = Path(sys.argv[1])
rom = bytearray(p.read_bytes())
assert rom[:4] == b'6\0\0\xea' and 0x100 < len(rom) <= 33554432
rom[4:192] = bytes.fromhex('24ffae51699aa2213d84820a84e409ad11248b98c0817f21a352be199309ce2010464a4af82731ec58c7e83382e3cebf85f4df94ce4b09c194568ac01372a7fc9f844d73a3ca9a615897a327fc039876231dc7610304ae56bf38840040a70efdff52fe036f9530f197fbc08560d68025a963be03014e38e2f9a234ffbb3e0344780090cb88113a9465c07c6387f03cafd625e48b380aac7221d4f807464c4950434c4f434b0000004246434b30319600000000000000000000430000')
assert not any(rom[0xc0:0xe0])
rom[0xbc] = 2  # cartridge software revision for v1.0.2
rom[0xbd] = (-sum(rom[0xa0:0xbd]) - 25) & 255
p.write_bytes(rom)
print(p, len(rom))
