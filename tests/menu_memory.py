"""Simulate IPC rejection and a fragmented overlay heap during menu recording."""
from pathlib import Path
import subprocess, tempfile

src=Path(__file__).resolve().parents[1]/'overlay/source'
main=(src/'main.cpp').read_text()
submit=main[main.index('static void submitMenu('):main.index('class Frame :')]
code=r'''
#include <cstdlib>
#include <memory>
static bool exhausted=false;
void* allocate(size_t alignment,size_t size) {
    return exhausted?nullptr:aligned_alloc(alignment,size);
}
#define aligned_alloc allocate
#include "heap_buffer.hpp"
#undef aligned_alloc
#include <cassert>
#include <cstring>
int live=0;
struct alignas(16) Scratch {
    unsigned char data[128*1024];
    Scratch() noexcept {++live;}
    ~Scratch(){--live;}
};
using u8=uint8_t; using u32=uint32_t; using u64=uint64_t;
namespace tsl::cfg { constexpr unsigned FramebufferWidth=448,FramebufferHeight=720; }
namespace ult { bool useRightAlignment=false; }
static u8 pixels[672*1024];
struct Renderer { const void* getCurrentFramebuffer(){return pixels;} };
static u64 tick=1;
u64 uiTime(){return tick;}
bool server=true,sendMenuPixels=true,allowMap=true;
bool serviceIsActive(bool* s){return *s;}
int direct=0,copied=0,attempts=0;
size_t available=0;
namespace omnirec {
template<class T> auto limitedBuffer(size_t n) {
    ++attempts;
    assert(n*sizeof(T)==sizeof pixels);
    return tryBuffer<T>(available<sizeof pixels?0:n);
}
}
#define tryBuffer limitedBuffer
int dispatch(const void* data) {
    if(data==pixels) { ++direct; return allowMap?0:1; }
    assert(!std::memcmp(data,pixels,sizeof pixels));
    ++copied;
    return 0;
}
#define R_SUCCEEDED(x) ((x)==0)
#define serviceDispatchIn(service,cmd,right,...) dispatch(data)
'''+submit+r'''
int main(){
    exhausted=true;
    assert(!omnirec::tryObject<Scratch>() && !live);
    exhausted=false;
    auto scratch=omnirec::tryObject<Scratch>();
    assert(scratch && live==1 && uintptr_t(scratch.get())%16==0);
    scratch.reset();
    assert(!live);
    Renderer renderer;
    pixels[0]=1; pixels[sizeof pixels-1]=2;
    submitMenu(&renderer);
    assert(direct==1 && !attempts);
    tick+=33;allowMap=false;available=sizeof pixels-1;
    submitMenu(&renderer);
    assert(direct==2 && attempts==1 && !copied);
    tick+=99; submitMenu(&renderer);
    assert(attempts==1);
    tick++;available=sizeof pixels;submitMenu(&renderer);
    assert(direct==3 && attempts==2 && copied==1);
    // Lose the contiguous block during an animation after staging succeeded.
    tick+=50;available=0;submitMenu(&renderer);
    assert(direct==3 && attempts==3 && copied==1);
    tick+=100;allowMap=true;submitMenu(&renderer);
    assert(direct==4 && attempts==3 && copied==1);
    tick+=100;sendMenuPixels=false;submitMenu(&renderer);
    assert(direct==4 && attempts==3);
}
'''
with tempfile.TemporaryDirectory() as tmp:
    path=Path(tmp)/'menu.cpp'
    path.write_text(code)
    subprocess.run(['c++','-std=c++20','-fno-exceptions','-I',src,path,'-o',path.with_suffix('')],check=True)
    subprocess.run([path.with_suffix('')],check=True)
print('Menu IPC: direct, 672 KiB fallback, allocation failure, retry and recovery OK')
