import av, re, struct
from fractions import Fraction

def scene(value,width=1280,height=720,fps=60):
    codec=av.CodecContext.create("libx264","w")
    codec.width,codec.height=width,height
    codec.pix_fmt="yuv420p"
    codec.time_base=Fraction(1,fps)
    codec.options={"preset":"ultrafast","tune":"zerolatency","threads":"1",
                   "x264-params":"sliced-threads=0:keyint=60:repeat-headers=1"}
    params={}
    stream=bytearray()
    for i in range(120):
        frame=av.VideoFrame(width,height,"yuv420p")
        for j,p in enumerate(frame.planes):
            p.update(bytes([128 if j else value])*p.buffer_size)
        frame.pts=i
        packet,=codec.encode(frame)
        for nal in re.split(b"\x00\x00\x00?\x01",bytes(packet)):
            if not nal: continue
            t=nal[0]&31
            if t in (7,8): params[t]=nal
            if t in (1,5):
                au=b"".join(b"\0\0\0\1"+x for x in (params[7],params[8],nal))
                stream.extend(struct.pack("<I",len(au))+au)
    return stream
