import zlib,struct
from pathlib import Path
def png(f,b,width=240,height=160):
 def chunk(n,d):
  return struct.pack('>I',len(d))+n+d+struct.pack('>I',zlib.crc32(n+d))
 assert len(b)==width*height*3
 d=b''.join(b'\0'+b[i:i+3*width] for i in range(0,len(b),3*width))
 f.write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',width,height,8,2,0,0,0))+chunk(b'IDAT',zlib.compress(d,7))+chunk(b'IEND',b''))
if __name__=='__main__':
 for f in Path('.').glob('*.rgb'):
  png(f.with_suffix('.png'),f.read_bytes())
