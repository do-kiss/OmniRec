import av, re, struct, subprocess, tempfile
from sample_frames import scene
from pathlib import Path

def check_details(tmp,name):
    path=Path(tmp,name)
    def inspect(f):
        return list(map(int,subprocess.check_output([tmp+"/details",str(f)]).split()))
    with av.open(str(path)) as c:
        video=c.streams.video[0]
        profile=video.codec_context.extradata[1]
        packets=[p for p in c.demux() if p.size]
        frames=[p for p in packets if p.stream.index==0]
        vbytes=sum(p.size for p in frames)
        abytes=sum(p.size for p in packets)-vbytes
        fps=30 if video.codec_context.width==1920 else 60
        assert bool(c.streams.audio)==bool(abytes)
        duration=frames[-1].pts*float(video.time_base)+1/fps
        expected=[video.codec_context.width,video.codec_context.height,profile,len(frames),vbytes,abytes]
    actual=inspect(path)
    assert actual[:6]==expected and abs(actual[6]/1e6-duration)<.0011
    assert actual[7]==fps and actual[8]<=1536+4096
    # Recreate the old layout without the fast counters, leaving packet offsets intact.
    raw=bytearray(path.read_bytes())
    if name.endswith('.mp4'):
        at=raw.index(b'OmniRec-AVS-v001')-8
        moov=raw.index(b'moov',150+int.from_bytes(raw[150:154],"big"))-4
        size=int.from_bytes(raw[at:at+4],"big")
        del raw[at:at+size]
        struct.pack_into(">I",raw,moov,len(raw)-moov)
    else:
        at=raw.index(b'OMNIREC_AV_V1')-6
        size=3+raw[at+2]-128
        raw[at:at+size]=bytes((0xec,128+size-2))+bytes(size-2)
    legacy=Path(tmp,'legacy')
    legacy.write_bytes(raw)
    old=inspect(legacy)
    assert old[:6]==expected and abs(old[6]/1e6-duration)<.0011

def check_mp4_header(path,audio=True):
    data=Path(path).read_bytes()
    assert data[:32]==struct.pack(">I4s4sI",32,b"ftyp",b"isom",512)+b"isomiso2avc1mp41"
    assert data[36:56]==b"uuidOmniRec-MP4-v001" and data[154:158]==b"mdat"
    tail=150+int.from_bytes(data[150:154],"big")
    assert data[tail+4:tail+8]==b"moov" and tail+int.from_bytes(data[tail:tail+4],"big")==len(data)
    # Match the tested sowt sample description, including the stereo channel layout.
    entry=bytes.fromhex("0000003c736f7774000000000000000100000000000000000002001000000000"
                        "bb800000000000186368616e00000000006500020000000000000000")
    assert (entry in data[tail:])==audio
    assert b"ipcm" not in data[tail:] and b"pcmC" not in data[tail:]

def check_mkv(path, duration, keys):
    data=Path(path).read_bytes()
    base=data.index(bytes.fromhex("18538067"))+12
    assert int.from_bytes(data[base-8:base],"big")==2**56+len(data)-base
    assert data[base:base+4].hex()=="114d9b74"
    for i,expected in enumerate(("1549a966","1654ae6b","1254c367","1c53bb6b")):
        entry=base+8+26*i
        pos=base+int.from_bytes(data[entry+22:entry+26],"big")
        assert data[entry+12:entry+16].hex()==data[pos:pos+4].hex()==expected
    assert len(data)-pos==8+19*len(keys)
    for i,ms in enumerate(keys):
        point=pos+8+19*i
        assert int.from_bytes(data[point+4:point+8],"big")==ms
        cluster=base+int.from_bytes(data[point+15:point+19],"big")
        assert data[cluster:cluster+4].hex()=="1f43b675"
        assert data[cluster+22]==0x81 and data[cluster+25]==0x80
    with av.open(path) as c:
        assert c.duration==duration*1000000
        c.seek((keys[-1]+100)*1000)
        frame=next(c.decode(video=0))
        assert frame.key_frame and frame.pts==keys[-1]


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
    subprocess.run(["c++","-std=c++20","-I../common","-I../overlay/source","test_media_details.cpp","-o",tmp+"/details"],check=True)
    subprocess.run(["c++","-std=c++20","-I../common","-I../overlay/source","test_last_recording.cpp","-o",tmp+"/last"],check=True)
    def card(ext,mode):
        subprocess.run([tmp+"/last",ext,mode,"15" if mode=="silent" else "9"],cwd=tmp,check=True)
    data=b"".join(scene(v) for v in (32,160,32))
    subprocess.run([tmp+"/check","interrupt"],input=data,cwd=tmp,check=True)
    raw=Path(tmp,"0.mkv").read_bytes()
    assert bytes.fromhex("1853806701ffffffffffffffecee") in raw
    with av.open(tmp+"/0.mkv") as c:
        assert sum(1 for f in c.decode(video=0))==360
    subprocess.run([tmp+"/check"],input=data,cwd=tmp,check=True)
    subprocess.run(["c++","-std=c++20","-I../common","-I../sysmodules/sys-omnirec/source","-I../overlay/source","test_history.cpp","-o",tmp+"/history"],check=True)
    subprocess.run([tmp+"/history",tmp+"/0.mkv"],check=True)
    check_details(tmp,"0.mkv")
    card("mkv","normal")
    check_mkv(tmp+"/0.mkv",9,[0,1000,2000,3000,7000,8000])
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
        check_details(tmp,f"{i}.mkv")
        check_mkv(f"{tmp}/{i}.mkv",7 if i else 2,[0,1000,5000,6000] if i else [0,1000])
        with av.open(f"{tmp}/{i}.mkv") as container:
            tags={k.upper():v for k,v in container.metadata.items()}
            assert tags["OMNIREC_ID"]=="ab"+"00"*15 and int(tags["OMNIREC_PART"])==i+1
            assert tags["OMNIREC_START"]==f"2026-12-18T23:59:{58+i}+08:00"
            assert tags["OMNIREC_END"]==f"2026-12-19T01:00:0{1+i}+08:00"
            assert sum(1 for _ in container.decode(video=0))==count
    card("mkv","split")
    print("Size split OK")
    for mode,counts in [("normal",[360]),("split",[120,240])]:
        subprocess.run([tmp+"/check",mode,"mp4"],input=data,cwd=tmp,check=True)
        card("mp4",mode)
        for i,count in enumerate(counts):
            check_details(tmp,f"{i}.mp4")
            check_mp4_header(f"{tmp}/{i}.mp4")
            with av.open(f"{tmp}/{i}.mp4") as c:
                assert c.streams.audio[0].codec_context.codec_tag=="sowt"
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
        assert container.duration==15000000
        count=0
        for frame in container.decode():
            assert isinstance(frame,av.VideoFrame)
            assert (frame.width,frame.height)==(1920,1080)
            assert abs(frame.pts-(count*1000/30+(3000 if count>=240 else 0)))<1.2
            count+=1
        assert count==360
    subprocess.run([tmp+"/check","1080","mp4"],input=data,cwd=tmp,check=True)
    check_details(tmp,"0.mkv")
    check_details(tmp,"0.mp4")
    check_mp4_header(f"{tmp}/0.mp4",audio=False)
    with av.open(f"{tmp}/0.mp4") as c:
        assert not c.streams.audio and sum(1 for f in c.decode() if f.width==1920)==360
    card("mkv","silent")
    card("mp4","silent")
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
    subprocess.run([tmp+"/check","interrupt"],input=data,cwd=tmp,check=True)
    raw=Path(tmp,"0.mkv").read_bytes()
    assert bytes.fromhex("1853806701ffffffffffffffecee") in raw
    with av.open(tmp+"/0.mkv") as c:
        assert sum(1 for f in c.decode(video=0))==360
    subprocess.run([tmp+"/check"],input=stream*12,cwd=tmp,check=True)
    with av.open(f"{tmp}/0.mkv") as container:
        frames=list(container.decode(video=0))
        assert len(frames)==360 and all(f.width==1280 and f.height==720 and not f.is_corrupt for f in frames)
    subprocess.run([tmp+"/check","normal","mp4"],input=stream*12,cwd=tmp,check=True)
    with av.open(f"{tmp}/0.mp4") as c:
        assert sum(1 for f in c.decode(video=0) if not f.is_corrupt)==360
    print("M85 NVENC replay OK")
