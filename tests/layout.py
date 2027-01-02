"""macOS host check of the production layout code with Pillow font metrics."""
import os, ctypes as c, json, subprocess, tempfile, math
from functools import lru_cache
from pathlib import Path
from PIL import ImageFont
root=Path(__file__).resolve().parents[1]
version=(root/'VERSION').read_text().strip()
languages=Path(os.environ.get('ULTRAHAND_LANG',root.parent/'Ultrahand-Overlay/lang'))
fonts=Path('/System/Library/Fonts')
paths={'ko':fonts/'AppleSDGothicNeo.ttc','ja':next(fonts.glob('*角* W4.ttc')),
       'zh-cn':fonts/'Hiragino Sans GB.ttc','zh-tw':fonts/'Hiragino Sans GB.ttc'}
tmp=tempfile.TemporaryDirectory()
src=Path(tmp.name)/'test.cpp'
src.write_text(r'''
#include "layout.hpp"
static_assert(layout::afterFocus-6>=10);
#include <cassert>
using Measure=int(*)(const char*,int);
struct Mock {
    Measure measure;
    auto getTextDimensions(const std::string& t,bool,int font) {
        return std::pair{measure(t.c_str(),font),0};
    }
};
extern "C" int check(Measure measure,int room,int a,int b,const char* l,const char* r,const char* p) {
    Mock m{measure};
    assert(layout::offset(100,850+520)==30);
    int flags=0;
    auto verify=[&](const layout::Line& f,const char* original,int font) {
        assert(f.width+f.overflow==measure(f.text.c_str(),f.font));
        assert(f.font>=12 && f.font<=font);
        if(f.font<font) flags|=1;
        assert(f.text==original);
        if(f.overflow) {
            flags|=2;
            assert(layout::offset(f.overflow,0)==0);
            assert(layout::offset(f.overflow,850+layout::scrollMs(f.overflow))==f.overflow);
            assert(layout::offset(f.overflow,1700+layout::scrollMs(f.overflow))==0);
        }
    };
    if(p) {
        auto f=layout::footer(&m,{l,r,p},room);
        int used=2*f.gap;
        for(int i=0;i<3;++i) {
            verify(f.keys[i],i==0?l:i==1?r:p,23);
            used+=f.keys[i].width;
        }
        assert(used<=room && f.gap>=12);
    } else if(r) {
        auto pair=layout::row(&m,l,r,room,a,b);
        verify(pair.left,l,a); verify(pair.right,r,b);
        assert(pair.left.width+pair.right.width+12<=room);
    } else {
        auto line=layout::fit(&m,l,room,a,b?b:12);
        verify(line,l,a);
        assert(line.width<=room);
    }
    return flags;
}
''')
lib=src.with_suffix('.dylib')
subprocess.run(['c++','-std=c++20','-shared','-fPIC','-I',root/'overlay/source',src,'-o',lib],check=True)
check=c.CDLL(str(lib)).check
Measure=c.CFUNCTYPE(c.c_int,c.c_char_p,c.c_int)
check.argtypes=[Measure,c.c_int,c.c_int,c.c_int,c.c_char_p,c.c_char_p,c.c_char_p]
count=scaled=limited=0
@lru_cache(None)
def font(path,sz):return ImageFont.truetype(str(path),sz)
@lru_cache(None)
def width(path,s,sz):
    # Reserve one full em per button glyph plus a margin for font differences.
    normal=''.join(i for i in s if not 0xe000<=ord(i)<=0xf8ff)
    return math.ceil((font(path,sz).getlength(normal)+sz*(len(s)-len(normal)))*1.08)
@Measure
def measure(s,sz):return width(path,s.decode(),sz)
def test(room,a,l,b=0,r=None,p=None):
    global count,scaled,limited
    assert room>0
    flags=check(measure,room,a,b,l.encode(),r.encode() if r is not None else None,p and p.encode())
    count+=1
    scaled+=flags&1
    if flags&2:
        limited+=1
        assert l.startswith('OmniRec-'), (code,l,r,room)

for f in sorted((root/'lang').glob('*.json')):
    code=f.stem
    path=paths.get(code,fonts/'Supplemental/Arial.ttf')
    d=json.loads(f.read_text())
    u=json.loads((languages/f.name).read_text())
    for k,v in d.items(): test(331,19,v.replace('{n}','9999'),17)
    test(331,18,'OmniRec-Start-20261218-153025-End-20261218-153444-001.mkv',18)
    assert d['Controls   Auto-start'].startswith(d['Controls']+'  ')
    for heading in ('Recording','Controls','Controls   Auto-start'):
        test(372-24,16,d[heading],16)
    for cmd in ('Hold  to start','Hold  to cancel','Hold  to stop'):
        test(348,16,d['Recording']+'  '+d[cmd],16)
    for state in ('Locked','Toggle'):
        # The auto-start legend is fixed. Leave ±4 px for the A hint.
        prefix=d['Controls   Auto-start']+''
        hint=' '+d[state]
        room=348-(8 if state=='Locked' else 0)
        assert measure(prefix.encode(),16)+measure(hint.encode(),16)<=room, (code,state)
        test(room,16,prefix+hint,16)
    def setting(key,value):
        # 372 px item, 66 px value slot padding, 16 px reclaimed by AutoRow.
        room=372-66+16-measure(value.encode(),20)
        assert measure(value.encode(),20)<=200, (code,key,value)
        test(room,23,d[key],18)
    def submenu(key,value,inset=0):
        # Margins 19 px per side, native arrow and an 8 px gap.
        room=372-38-8-measure(''.encode(),20)-inset
        test(room,23,d[key],20,value)
    for key in ('Settings','Visuals and haptics'):
        setting(key,'\uE14A')
    for label,choices in [('Quality',['High','Medium','Low']),('Record audio',['On','Off']),
                          ('Record OmniRec menu',['On','Off']),('Runtime log',['On','Off']),('OmniRec prefix',['On','Off']),
                          ('Controller feedback',['Default','Custom','Off']),
                          ('Trigger mode',['Disabled','Press','Hold'])]:
        for v in choices: setting(label,d[v])
    # The mode value moves up to 7 px either way on a rejected edit.
    for mode in ('Default','Off'):
        value_width=measure(d[mode].encode(),20)
        title_width=measure(d['Controller feedback'].encode(),18)
        assert 372-19-value_width-7 >= 19+title_width+5, (code,mode)
    combo='+++'
    setting('Shortcuts','\uE14A')
    for key in ('Assignments','Shortcut activation','Shortcut in use · Not saved','Button combinations','Capture button'):
        test(336,16,d[key],16)
    # Dialog inset, footer halves and two equal key columns around the arrow.
    modal=400
    body=modal-40
    column=(body-36)//2
    test(body,24,d['Swap shortcuts?'])
    test(modal//2-32,20,''+u.get('GAP_2','  ')+d['Cancel'])
    test(modal//2-32,20,''+u.get('GAP_2','  ')+d['Swap'])
    test(28,20,'→',16)
    test(280-measure(d['{n} s'].replace('{n}','1.5').encode(),16),16,d['Hold time'],16)
    # Nintendo Extended Capture occupies a single button cell, in every language.
    capture='\ue0f5'
    taps=[capture+' · '+d[key] for key in ('Double tap','Triple tap')]
    holds=[capture+' · '+d['{n} s'].replace('{n}',s) for s in ('0.5','1','1.5','2','2.5','3')]
    test(348,16,capture+' '+d['Capture button'],16)
    for name in ('Start / Stop','Pause / Resume','Save replay'):
        test(181,26,d[name])
        test(body,16,d[name],16)
        test(322-measure(d[name].encode(),17),23,combo,18)
        for v in (d['Off'],combo,*taps,*holds,combo+' · '+d['{n} s'].replace('{n}','2.5')):
            submenu(name,v)
    # The preview is the second line in the fixed right-hand header, independent of list width.
    for v in (d['No shortcut'],combo,*taps,*holds):
        test(181,18,v,15)
        if v!=d['No shortcut']: test(column,19,v,14)
    for seconds in ('0.5','1','1.5','2','2.5','3'):
        v=combo+' · '+d['{n} s'].replace('{n}',seconds)
        test(181,18,v,15)
        test(column,19,v,14)
    for label in (capture,*taps):
        test(302,23,label,18)
        for name in ('Start / Stop','Pause / Resume','Save replay'):
            test(322-measure(d[name].encode(),17),23,label,18)
    # Cancel has no shortcut value, but keeps the same 28 px home icon inset.
    test(372-62+16-28,23,d['Cancel countdown'],12)
    for value in taps:
        for name in ('Start recording','Stop and save','Record now'):
            test(372-38-28,23,d[name],20,value)
    for label in ('Enable module','Starting'):
        test(372-66+16-28-measure(d[label].encode(),20),23,d['Start recording'],12)
    for action in ('Start recording','Stop and save','Record now'):
        test(372-38-28,23,d[action],20,d['No shortcut'])
        for key in (capture,'+','++',combo):
            for seconds in ('0.5','1','1.5','2','2.5','3'):
                test(372-38-28,23,d[action],20,key+' · '+d['{n} s'].replace('{n}',seconds))
    submenu('Recording visibility','5 / 6')
    # X occupies the status row in both views, even when a file is loading.
    for status,action in (('Ready','Last recording'),('Last recording','Current status')):
        hint=' '+d[action]
        limit=363*55//100
        test(limit,17,hint,13)
        hw=next(measure(hint.encode(),font) for font in range(17,12,-1)
                if measure(hint.encode(),font)<=limit)
        test(331-hw-14,19,d[status],15)
        # Long errors can scroll and shake inside the remaining column.
        assert 331-hw-14>110
        check(measure,331-hw-14,19,15,d['Saved · Rename failed'].encode(),None,None)
    # The live status is independent of the format row and has a fixed right-hand hint.
    for state,action in (('Recording now','Hold  to pause'),('Paused','Hold  to resume')):
        hint=d[action]
        limit=363*55//100
        test(limit,17,hint,13)
        hw=next(measure(hint.encode(),font) for font in range(17,12,-1)
                if measure(hint.encode(),font)<=limit)
        test(331-hw-14,19,d[state],15)
        # A shaking error still has a separate, clipped viewport.
        assert 331-hw-14>100
        check(measure,331-hw-14,19,15,d['Wait for recording and saving to finish'].encode(),None,None)
    if code=='zh-cn':
        assert d['Recording now']=='录制中' and d['Recording']=='录制'
        assert d['Capture button']=='截图键'
    assert not any(c in d['Recording now'] for c in '·・')
    for clock,value in (('--:--:--',d['Reading…']),('00:08:26','251.79 MiB'),('100:59:59','1024.00 GiB')):
        test(331,44,clock,19,value)
    for left in ('00:00:00','00:00:01','03:59:59','04:00:00'):
        test(372-38-28,23,d['Timer left'],20,left)
    divider='～' if code.startswith('zh-') else ' – '
    for end in ('23:59','12-31 23:59','2027-01-01 00:07'):
        test(331,18,d['Recorded'],19,'2026-12-30 23:58'+divider+end)
    test(331,18,d['Video format'],19,'1080p · 59.94 FPS')
    test(331,18,d['Video format'],19,d['Mixed']+' · 59.94 FPS')
    for val in (d['Off'],'04:00:00'): submenu('Stop timer',val,28)
    test(181,26,d['Stop timer'])
    test(348,16,d['Recording duration'],14)
    test(348,16,d['Quick pick']+'   '+d['Cycle'],14)
    for unit in ('Hours','Minutes','Seconds'): test(114,18,d[unit])
    for num in (5,10,15,30,60): test(62,17,d['{n} min'].replace('{n}',str(num)))
    for num in (1,2,3): test(113,16,d['Custom {n}'].replace('{n}',str(num)))
    for value in ('00:03:00','04:00:00'): test(113,22,value)
    test(354,17,d['Set at least 1 second'],14)
    test(388,23,'  '+u['BACK'],23,'  '+u['OK'],'  '+d['Turn off timer'])
    for status in ('Copy saved','Low space','Recovery failed'):
        test(306,23,d['Recover a copy'],20,d[status])
    for k in ('Other overlays','Recorded badge','Volume bar','Quick settings','Power menu'):
        for option in ('On','Off'): setting(k,d[option])
    setting('Max resolution','1080p')
    setting('Max frame rate','60 FPS')
    for container in ('MKV','MP4'):
        for audio in ('PCM',d['No audio']):
            test(331,18,d['Media format'],19,container+' · '+audio)
    for suffix in ('',' · '+d['Estimating…'],' · 123:45:59'):
        test(331,18,d['Free space'],19,'1999.99 GiB'+suffix)
    setting('File format','.mp4')
    test(296,16,d['System action unavailable'],16)
    test(331,17,d['Wait for recording and saving to finish'],17)
    for k in ('Recordings','Video details','File naming','Recording settings','Recording visibility','Visuals and haptics','Shortcuts'):
        test(181,26,d[k])
    # The left byline ends 16 px before the divider. A live timer must fit
    # even when a shortcut or a duplicate-file notice occupies the right side.
    # The shake stays inside the 13 px left and 16 px right margins.
    test(235-85-16,18,d['Stop recording first'],14)
    for elapsed in ('00:00:00','88:58:58','291:16:15'):
        test(235-85-16,18,elapsed,18)
    test(181,15,d['Duplicate part · Listed separately'])
    test(176,20,u['SYSTEM_RAM'])
    test(176,20,'999.9 MB '+u['FREE'])
    test(331,19,d['Module v{n} · Version mismatch'].replace('{n}',version))
    test(278,19,d['Used: {n}'].replace('{n}','1999.99 GiB'))
    test(331,19,d['Video length'],23,d['Unreadable'])
    for label,value in [('Video','MP4 · H.264 Baseline'),('Audio','PCM 16-bit'),
                        ('Resolution','1920 × 1080'),('Resolution',d['Mixed']),
                        ('Frames','12345678'),('Average FPS','59.95 FPS'),
                        ('Overall bitrate','100.00 Mbps'),('Video bitrate','100.00 Mbps'),
                        ('Sample rate','48 kHz · '+d['Stereo']),('Audio bitrate','1536 kbps'),
                        ('Start time','2026-12-29  23:59:59'),('End time','2026-12-30  00:00:00')]:
        test(340,18,d[label],20 if label in ('Video','Audio') else 18,value)
    for v in ('Filename','Duration'):
        test(388,23,'  '+u['BACK'],23,'  '+u['OK'],'  '+d[v])
    test(278,19,d['Folder: {n}'].replace('{n}','sdmc:/OmniRec/'))
    test(388,23,'  '+u['BACK'],23,'  '+u['OK'],'  '+d['Recordings'])
    for right in ('Size','Duration'):
        test(388,23,'  '+d['Multi-select'],23,'  '+d[right],'  '+d['Details'])
    for state in ('On','Off'): test(278,20,d['Runtime log'],20,d[state])
    test(280-measure(b'400 ms',16),16,d['Tap interval'])
    test(331,15,d['Longer intervals delay screenshots'],15)
    test(388,23,'  '+u['BACK'],23,'  '+u['OK'],'  '+d['Preview'])
    # Preserve compact feedback labels and check the arrow column separately.
    def feedback_row(key,value):
        lw=measure(d[key].encode(),23)
        rw=measure(value.encode(),20)
        assert rw<=200 and lw+rw<=322,(code,key,d[key],value,lw,rw)
        if key=='Trigger mode': setting(key,value)
        else: submenu(key,value)
    def feedback_bar(key,value):
        room=280-measure(value.encode(),16)
        assert measure(d[key].encode(),16)<=room,(code,d[key],value,room)
        test(room,16,d[key],16)
    for k in ('On-screen cues','Rumble and light','Countdown feedback','Rumble','HOME light'):
        test(339,16,d[k],16)
    for title in ('Countdown','Recording started','While recording','Recording paused','While paused','Recording resumed','Save complete','Countdown cancelled','Recording failed'):
        test(181,26,d[title],20)
        # Off uses the full row without a navigation arrow.
        test(372-38,23,d[title],20,d['Off'])
        for motor in ('','Short pulse','Long pulse','Double pulse','Triple pulse'):
            loop=title in ('While recording','While paused')
            if loop and motor: continue
            lamps=['','Breathing','Heartbeat']
            if loop: lamps+=['Steady','Slow blink']
            else: lamps+=['One flash','Two flashes','Three flashes']
            if title=='Recording failed': lamps+=['Rapid flash']
            for lamp in lamps:
                value=' · '.join(d[k] for k in (motor,lamp) if k) or d['Off']
                feedback_row(title,value)
    for option in ('At start only','Every second'):
        feedback_row('Trigger mode',d[option])
    for label,options in (
        ('Rumble pattern',('Off','Short pulse','Long pulse','Double pulse','Triple pulse')),
        ('Light pattern',('Off','One flash','Two flashes','Three flashes','Breathing','Heartbeat','Rapid flash','Steady','Slow blink'))):
        for option in options:
            feedback_bar(label,d[option])
    for n in range(1,6):
        feedback_bar('LED repeats',f'{n}×')
        feedback_bar('Countdown',d['{n} s'].replace('{n}',str(n)))
    feedback_bar('Countdown',d['Off'])
    for n in range(1,16):
        feedback_bar('LED brightness',str(n))
    for speed in ('Very slow','Slow','Standard','Fast','Very fast'):
        feedback_bar('LED speed',d[speed])
    for k in ('Countdown transparency','Badge transparency','Rumble strength'):
        for n in range(1 if k=='Rumble strength' else 0,101):
            feedback_bar(k,f'{n}%')
    for v in ('Off','Top left','Top center','Top right','Bottom left','Bottom center','Bottom right'):
        feedback_bar('Recording badge',d[v])
    for k in ('Start','End','Length','Range'):
        for j in ('Standard','Compact','Full'):submenu('File naming',d[k]+' · '+d[j])
    for k in ('Start time','End time'):test(331,19,d[k],19,'2026-12-19  23:59:59')
    test(331,44,'1234:59:59',19,'1999.99 GiB')
    test(331-34,44,'1234:59:59',19,'1999.99 GiB')
    test(331,18,d['Live video'],19,'1080p · — FPS')
    test(331,22,d["File format"],20,".mp4")
    for k in ('High','Medium','Low'):test(331,18,d['Video format'],19,'1080p · 60 FPS · '+d[k])
    for k in ('Split','Copy'):
        badge=max(46,min(90,measure(d[k].encode(),15))+14)
        for end in (d['Unknown'],'23:59:59'):
            for inset in (0,26):
                for value in ('1999.99 GiB','123:59:59',d['Reading…'],d['Unreadable']):
                    test(331-badge-10-inset,17,'23:59:59 – '+end,19,value)
    for k in d:
        if '' in k:
            test(331,16,'9999/9999',17,d[k])
    test(278,19,d['Count: {n}'].replace('{n}','9999'),19,d['Selected: {n}'].replace('{n}','9999'))
    for v in ('On','Off'):
        room=372-66-measure((''+d[v]).encode(),20)+20
        label=d['sys-module']+''+version
        assert measure(label.encode(),23)<=room,(code,label,room)
        test(room,23,label)
        test(278,23,label)
    for k in ('Countdown','Hold time'):
        for val in ('0.5','1','1.5','2','2.5','3','4','5'):
            test(280-measure(d['{n} s'].replace('{n}',val).encode(),16),16,d[k])
    assert measure(d['Enable module'].encode(),20)<306,code
    assert 'After recording' not in d
    assert check(measure,160,19,0,('長い名前é'*40).encode(),None,None)&2
print(f'{count} layouts, {scaled} scaled, {limited} scrolling, all bounds OK')
assert limited==14  # only the deliberately long filename in each language
