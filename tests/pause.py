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
    for fps in (30,60):
        data=scene(80,320,180,fps)
        for ext in ('mkv','mp4'):
            for sound in (0,1):
                subprocess.run([work+'/test',ext,str(fps),str(sound)],input=data,cwd=work,check=True)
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
                print(ext,fps,'fps, audio',sound,'100 pauses, 1212 frames, PCM boundaries, seek and save OK')
