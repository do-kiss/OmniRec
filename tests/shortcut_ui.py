"""Exercise the actual shortcut editor and confirmation paths without a Switch."""
from pathlib import Path
import subprocess, tempfile

root=Path(__file__).resolve().parents[1]
source=(root/'overlay/source/shortcuts_ui.hpp').read_text()
def method(start,end):
    a=source.index(start)
    return source[a:source.index(end,a)]

with tempfile.TemporaryDirectory() as folder:
    cpp=Path(folder)/'editor.cpp'
    cpp.write_text(r'''
#include "menu.hpp"
#include <functional>
#include <cassert>
#include <atomic>
#include <string>
namespace hot=omnirec::shortcut;
using u8=uint8_t;
using u32=uint32_t;
using u64=uint64_t;
constexpr u64 HidNpadButton_A=1,HidNpadButton_B=2;
struct HidTouchState{};
struct HidAnalogStickState{};
namespace ult { std::atomic<bool> simulatedBack{},simulatedSelect{}; }
const char* tr(const char* text) {return text;}
u32 reserved() {return omnirec::blockedBy(omnirec::UltraDefault);}
int writes=0;
bool fail=false;
omnirec::Preferences disk{};
bool sendSettings(u64 request,u32& rc) {
    if(fail) {rc=3; return true;}
    ++writes;
    return omnirec::applyUpdate(disk,request);
}
bool open=false;
namespace tsl { void goBack() { open=false; } }
struct SwapShortcuts {
    std::function<void()> accept;
'''+method('    bool handleInput(u64 down','\n};').replace(' override','')+r'''
} dialog;
namespace tsl {
    template<class T> void changeTo(int,hot::Set before,unsigned a,unsigned b,std::function<void()> save) {
        assert(!open && before.valid() && a!=b);
        open=true;
        dialog.accept=save;
    }
}
'''+method('static const char* shortcutError','// A separate GUI')+r'''
struct Editor {
    u32 config=omnirec::Default;
    hot::Set set{};
    u8 status=0;
    unsigned index=0;
    int frame=0;
    std::string message;
    void warn(const char* text) {message=text;}
    void refresh() {message.clear();}
'''+method('    hot::Binding current()','    void warn(')+method('    bool save(hot::Set','\npublic:')+r'''
};
int main() {
    Editor e;
    const auto start=e.set.pack();
    assert(e.comboOwner(omnirec::Capture)==hot::Count);
    auto press=[](u64 key) {
        assert(open && dialog.handleInput(key,0,{},{},{}) && !open);
    };
    // A on the selected Capture row changes 2x to 3x, which is taken.
    e.index=hot::Pause;
    e.choose(omnirec::Capture);
    assert(open && !writes && e.set.pack()==start);
    press(HidNpadButton_B);
    assert(!writes && e.set.pack()==start);
    e.choose(omnirec::Capture);
    press(HidNpadButton_A);
    assert(writes==1 && e.set.action[1].taps==3 && e.set.action[2].taps==2);
    assert(e.set.pack()==disk.bindings.pack());
    // Switching to hold conflicts with record. Skip Ultrahand and leave both other actions alone.
    const auto previous=e.set;
    e.cycle();
    assert(!open && e.message=="Shortcut reassigned" && e.current().key==6);
    assert(e.current().trigger==hot::Long && e.current().step==3);
    assert(e.comboOwner(6)==hot::Count);
    e.index=hot::Record;
    assert(e.comboOwner(6)==hot::Pause);
    e.index=hot::Pause;
    for(unsigned i:{0,2}) assert(e.set.action[i].bits()==previous.action[i].bits());
    e.cycle();
    assert(!e.current().enabled());
    e.index=hot::Replay;
    assert(e.comboOwner(6)==hot::Count);
    e.index=hot::Pause;
    const int saved=writes;
    e.choose(3);
    assert(!open && writes==saved && !e.current().enabled());
    e.cycle();
    assert(e.current().key==6 && e.current().trigger==hot::Tap);
    e.choose(1);
    assert(!open && e.current().key==6 && e.message=="Shortcut already in use");
    e.index=hot::Record;
    const auto original=e.set;
    e.choose(6);
    fail=true;
    press(HidNpadButton_A);
    assert(e.set.pack()==original.pack() && disk.bindings.pack()==original.pack());
    assert(e.message=="Settings not saved");
    fail=false;
    e.choose(6);
    press(HidNpadButton_A);
    assert(e.set.pack()==original.exchanged(0,1).pack());
    assert(e.comboOwner(6)==hot::Count);
    e.index=hot::Replay;
    assert(e.comboOwner(6)==hot::Record);
    e.index=hot::Record;
    assert(omnirec::modeOf(e.config)==6 && !omnirec::holdStep(e.config));
    e.choose(2);
    e.index=hot::Replay;
    assert(e.comboOwner(2)==hot::Record && e.comboOwner(12)==hot::Count);
    e.choose(12);
    assert(!open && e.message=="Shortcut already in use");
    assert(e.current().key==omnirec::Capture);
    // With one open tap slot, enabling a conflicting gesture stays on Capture.
    e.index=hot::Pause;
    e.cycle();
    assert(!e.current().enabled());
    e.cycle();
    assert(e.current().click() && e.current().taps==3 && !open);
    assert(e.set.valid() && disk.bindings.pack()==e.set.pack());
}
''')
    exe=Path(folder)/'editor'
    subprocess.run(['c++','-std=c++20','-I',root/'common',cpp,'-o',exe],check=True)
    subprocess.run([exe],check=True)
print('Shortcut editor: combo owners, automatic fallback, reserved keys, disabled state, A/B, tap and chord swaps, failed write OK')
