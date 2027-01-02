"""Decode the actual MKV and MP4 streams after 100 alternating short/long pauses."""
from pathlib import Path
import av, subprocess, tempfile
from sample_frames import scene

src=Path(__file__).resolve().parents[1]/'sysmodules/sys-omnirec/source'
output=(src/'recording_output.cpp').read_text()
def section(start,end):
    return output[output.index(start):output.index(end,output.index(start))]

with tempfile.TemporaryDirectory() as work:
    Path(work,'pause_control.inc').write_text(
        section('u64 duration()', 'alignas(')+
        section('void pauseControl(', 'u64 cardFreeBytes()')+
        section('void RecordingStreamEnded()', 'bool RecordingRoom()')+
        'void waitForCommand() {\n'+section('if(active.load()) os::TimedWaitEvent(&commandWake,','const u64 now=nowMs();')+'}\n'+
        section('bool NetClientPresent()', 'bool NetPostAsync('))
    subprocess.run(['c++','-O2','-std=c++20','-I../common','-I'+str(src),'-I'+work,
                    'pause.cpp','-o',work+'/test'],check=True)
    subprocess.run(['c++','-O2','-std=c++20','-I../common','-I../overlay/source',
                    'recovery.cpp','-o',work+'/recover'],check=True)
    def recover(path,ok=True):
        src=Path(work,path)
        data=src.read_bytes()
        rc=subprocess.run([work+'/recover',path],cwd=work).returncode
        assert rc==(0 if ok else 1) and data==src.read_bytes(),(path,rc)
        return data
    for fps in (30,60):
        frames=scene(80,320,180,fps)
        for ext in ('mkv','mp4'):
            for sound in (0,1):
                subprocess.run([work+'/test',ext,str(fps),str(sound)],input=frames,cwd=work,check=True)
                pcm=bytearray()
                video=0
                with av.open(work+'/pause.'+ext) as c:
                    assert bool(c.streams.audio)==bool(sound)
                    for frame in c.decode():
                        if isinstance(frame,av.VideoFrame):
                            assert abs(frame.time-video/fps)<.0011
                            if video%12==0: assert frame.key_frame
                            video+=1
                        else:
                            assert abs(frame.time-len(pcm)/192000)<.0011
                            pcm.extend(bytes(frame.planes[0])[:frame.samples*4])
                    assert video==1212
                    if sound:
                        # Every segment has a distinct PCM marker. No stale samples,
                        # drift, duplicated keyframes or pause-length silence.
                        n=192000//fps
                        assert pcm==b''.join(bytes([i+1])*(11*n)+bytes(n) for i in range(101))
                    c.seek(8_000_000)
                    assert abs(next(c.decode(video=0)).time-8)<.0011
                recover('pause.'+ext,False)
                data=recover('interrupted')
                with av.open(work+'/copy') as c:
                    pts=[]
                    recovered=bytearray()
                    for frame in c.decode():
                        if isinstance(frame,av.VideoFrame):
                            assert abs(frame.time-len(pts)/fps)<.0011
                            pts.append(frame.time)
                        else:
                            assert abs(frame.time-len(recovered)/192000)<.0011
                            recovered.extend(bytes(frame.planes[0])[:frame.samples*4])
                    assert len(pts)==1212 and recovered==pcm
                    c.seek(8_000_000)
                    assert abs(next(c.decode(video=0)).time-8)<.0011
                damaged=Path(work,'damaged')
                damaged.write_bytes(data[:-5])
                recover('damaged')
                with av.open(work+'/copy') as c:
                    count=sum(1 for frame in c.decode(video=0))
                    assert count==(1200 if ext=='mp4' else 1212 if sound else 1211),count
                if ext=='mp4':
                    damaged.write_bytes(data[:-1]+bytes([data[-1]^1])+bytes(70000))
                    recover('damaged')
                    with av.open(work+'/copy') as c: assert sum(1 for _ in c.decode(video=0))==1200
                elif not sound:
                    # Allocated but unwritten tail after a power loss.
                    damaged.write_bytes(data[:-24]+bytes(200000))
                    recover('damaged')
                    with av.open(work+'/copy') as c: assert sum(1 for _ in c.decode(video=0))==1211
                damaged.write_bytes(data[:250])
                recover('damaged',False)
                print(ext,fps,'fps, audio',sound,'100 pauses, 1212 frames, PCM boundaries, seek and save OK')
