import av, re, struct, subprocess, tempfile
from sample_frames import scene

with tempfile.TemporaryDirectory() as tmp:
    subprocess.run(["c++","-O2","-std=c++20","-I../common","-I../sysmodules/sys-omnirec/source","test_feedback.cpp","-o",tmp+"/feedback"],check=True)
    subprocess.run([tmp+"/feedback"],check=True)
    with open("../sysmodules/sys-omnirec/source/recording_input.cpp") as src:
        source=src.read()
    with open(tmp+"/feedback_step.hpp","w") as step:
        step.write(source[source.index("u64 StepFeedback()"):source.index("void InputThread(")])
    subprocess.run(["c++","-O2","-std=c++20","-I../common","-I../sysmodules/sys-omnirec/source","-I"+tmp,"test_feedback_hid.cpp","-o",tmp+"/feedback_hid"],check=True)
    subprocess.run([tmp+"/feedback_hid"],check=True)
    subprocess.run(["c++","-O2","-std=c++20","-I../common","-I../sysmodules/sys-omnirec/source","-I../overlay/source","test_config.cpp","-o",tmp+"/config"],check=True)
    subprocess.run([tmp+"/config"],cwd=tmp,check=True)
    subprocess.run(["c++","-O2","-std=c++20","-I../common","-I../sysmodules/sys-omnirec/source","-I../overlay/source","test_locale.cpp","-o",tmp+"/locale"],check=True)
    subprocess.run([tmp+"/locale"],check=True)
    subprocess.run(["c++","-std=c++20","-I../common","-I../sysmodules/sys-omnirec/source","-I../overlay/source","test.cpp","-o",tmp+"/check"],check=True)
    subprocess.run(["c++","-std=c++20","-I../common","-I../sysmodules/sys-omnirec/source","-I../overlay/source","test_names.cpp","-o",tmp+"/names"],check=True)
    subprocess.run([tmp+"/names"],check=True)
    data=b"".join(scene(v) for v in (32,160,32))
    subprocess.run([tmp+"/check"],input=data,cwd=tmp,check=True)
    subprocess.run(["c++","-std=c++20","-I../common","-I../sysmodules/sys-omnirec/source","-I../overlay/source","test_history.cpp","-o",tmp+"/history"],check=True)
    subprocess.run([tmp+"/history",tmp+"/0.mkv"],check=True)
    with av.open(f"{tmp}/0.mkv") as container:
        tags={k.upper():v for k,v in container.metadata.items()}
        print(tags,flush=True)
        assert tags["OMNIREC_ID"]=="ab"+"00"*15 and int(tags["OMNIREC_PART"])==1
        assert tags["OMNIREC_START"]=="2026-12-18T23:59:58+08:00"
        assert tags["OMNIREC_END"]=="2026-12-19T01:00:01+08:00"
        assert tags["CREATION_TIME"].startswith("2026-12-18T15:59:58")
        frames=samples=0
        for frame in container.decode():
            if isinstance(frame,av.VideoFrame):
                assert abs(frame.pts-(frames*1000/60+(3000 if frames>=240 else 0)))<1.1
                if frames%120==0: assert frame.key_frame
                assert abs(bytes(frame.planes[0])[0]-(160 if 120<=frames<240 else 32))<3
                frames+=1
            else:
                assert abs(frame.pts-samples/48)<1.1
                samples+=frame.samples
        assert frames==360 and abs(samples-432000)<48
        print("HOME round trip OK",frames,samples)
    subprocess.run([tmp+"/check","split"],input=data,cwd=tmp,check=True)
    for i,count in enumerate((120,240)):
        with av.open(f"{tmp}/{i}.mkv") as container:
            tags={k.upper():v for k,v in container.metadata.items()}
            assert tags["OMNIREC_ID"]=="ab"+"00"*15 and int(tags["OMNIREC_PART"])==i+1
            assert tags["OMNIREC_START"]==f"2026-12-18T23:59:{58+i}+08:00"
            assert tags["OMNIREC_END"]==f"2026-12-19T01:00:0{1+i}+08:00"
            assert sum(1 for _ in container.decode(video=0))==count
    print("Size split OK")
    for mode,counts in [("normal",[360]),("split",[120,240])]:
        subprocess.run([tmp+"/check",mode,"mp4"],input=data,cwd=tmp,check=True)
        for i,count in enumerate(counts):
            with av.open(f"{tmp}/{i}.mp4") as c:
                assert c.streams.audio[0].codec_context.name=="pcm_s16le"
                frames=samples=0
                for f in c.decode():
                    if isinstance(f,av.VideoFrame):
                        assert not f.is_corrupt
                        assert abs(f.time-(frames/60+(3 if frames+120*i>=240 else 0)))<.001
                        frames+=1
                    else:
                        assert f.pts==samples
                        samples+=f.samples
                duration=count/60+(3 if count>=240 else 0)
                assert frames==count and abs(samples/48000-duration)<.001
                assert abs(c.duration/1000000-duration)<.001
            with av.open(f"{tmp}/{i}.mp4") as c:
                # Seek between IDRs, including on a freshly opened file.
                c.seek(1100000)
                frame=next(c.decode(video=0))
                assert frame.key_frame and abs(frame.time-1)<.001
    print("MP4 split, timestamps, PCM and seek OK")
    data=scene(96,1920,1080,30)*3
    subprocess.run([tmp+"/check","1080"],input=data,cwd=tmp,check=True)
    with av.open(f"{tmp}/0.mkv") as container:
        count=0
        for frame in container.decode():
            assert isinstance(frame,av.VideoFrame)
            assert (frame.width,frame.height)==(1920,1080)
            assert abs(frame.pts-(count*1000/30+(3000 if count>=240 else 0)))<1.2
            count+=1
        assert count==360
    subprocess.run([tmp+"/check","1080","mp4"],input=data,cwd=tmp,check=True)
    with av.open(f"{tmp}/0.mp4") as c:
        assert not c.streams.audio and sum(1 for f in c.decode() if f.width==1920)==360
    print("1080p 30 fps video-only OK")

# Replay the upstream M85 Switch NVENC trace, using the current SFTR prefix.
from pathlib import Path
root=Path("..")
trace=Path("trace")
if not (trace/"nvp-index.bin").exists():
    print("Skipping optional M85 hardware replay (no tests/trace fixture)")
    raise SystemExit(0)
hdr=(root/"sysmodules/sys-omnirec/source/nvenc_grc_hdrs.h").read_text()
prefix=bytes(int(x,16) for x in re.findall(r"0x([0-9a-fA-F]{2})",hdr))
raw=b"".join(p.read_bytes() for p in sorted(trace.glob("nvp-stream-*.bin")))
count,*lengths=struct.unpack("<31I",(trace/"nvp-index.bin").read_bytes())
assert count==30 and sum(lengths)==len(raw)
stream=bytearray()
pos=0
for n in lengths:
    au=prefix+raw[pos:pos+n]
    stream.extend(struct.pack("<I",len(au))+au)
    pos+=n
with tempfile.TemporaryDirectory() as tmp:
    subprocess.run(["c++","-std=c++20","-I../common","-I../sysmodules/sys-omnirec/source","-I../overlay/source","test.cpp","-o",tmp+"/check"],check=True)
    subprocess.run([tmp+"/check"],input=stream*12,cwd=tmp,check=True)
    with av.open(f"{tmp}/0.mkv") as container:
        frames=list(container.decode(video=0))
        assert len(frames)==360 and all(f.width==1280 and f.height==720 and not f.is_corrupt for f in frames)
    subprocess.run([tmp+"/check","normal","mp4"],input=stream*12,cwd=tmp,check=True)
    with av.open(f"{tmp}/0.mp4") as c:
        assert sum(1 for f in c.decode(video=0) if not f.is_corrupt)==360
    print("M85 NVENC replay OK")
