from pathlib import Path
import av, re, subprocess, tempfile
from sample_frames import scene
with tempfile.TemporaryDirectory() as tmp:
    subprocess.run(["c++","-std=c++20","-I../common","-I../sysmodules/sys-omnirec/source","-I../overlay/source","gap.cpp","-o",tmp+"/check"],check=True)
    data=b"".join(scene(v) for v in (32,160,32))
    for ext in ("mkv","mp4"):
        subprocess.run([tmp+"/check"]+(["mp4"] if ext=="mp4" else []),input=data,cwd=tmp,check=True)
        if ext=="mkv":
            raw=Path(tmp,"gap.mkv").read_bytes()
            times=[int.from_bytes(t,"big") for t in re.findall(b"\x1f\x43\xb6\x75....\xe7\x10\x00\x00\x04(....)",raw,re.S)]
            assert len(times)>360 and times==sorted(times)
        pcm=bytearray()
        frames=0
        with av.open(f"{tmp}/gap.{ext}") as c:
            for f in c.decode():
                if isinstance(f,av.VideoFrame):
                    assert abs(f.time*1000-frames*1000/60)<1.1
                    frames+=1
                else:
                    pcm.extend(bytes(f.planes[0])[:4*f.samples])
        print(ext,"frames",frames,"second tone starts at",pcm.index(b'\x02'*32)/192000,"s, PCM length",len(pcm)/192000)
        assert frames==360 and abs(pcm.index(b'\x02'*32)/192000-4)<0.001
        assert not any(pcm[2*192000:4*192000-4])
        assert abs(len(pcm)/192000-6)<0.001
