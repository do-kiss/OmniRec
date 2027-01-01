#pragma once
#include <algorithm>
#include <array>
#include <string>

// Measure with the active renderer, including Switch private-use button glyphs.
namespace layout {
// Ultrahand draws the focus outline 6 px below a row. Leave 11 px of clear space.
constexpr int afterFocus=6+11;

struct Line { std::string text; int font,width,overflow=0; };
template<class R>
int width(R* r,const std::string& text,int font) {
    return int(r->getTextDimensions(text,false,font).first);
}
template<class R>
Line fit(R* r,const std::string& text,int room,int font,int minimum=12) {
    int w=width(r,text,font);
    while(w>room && font>minimum) w=width(r,text,--font);
    if(w<=room) return {text,font,w};
    room=std::max(room,0);
    return {text,font,room,w-room};
}
// Pause at both ends. The restart always shows the first character.
inline unsigned long long scrollMs(int excess) { return (52ULL*excess+2)/3; }
inline int offset(int excess,unsigned long long elapsed) {
    if(excess<=0) return 0;
    const auto phase=elapsed%(1700ULL+scrollMs(excess));
    return phase<850?0:std::min(excess,int((phase-850)*3/52));
}
struct Row { Line left,right; };
template<class R>
Row row(R* r,const std::string& left,const std::string& right,int room,int a,int b,int gap=12) {
    room-=gap;
    int lw=width(r,left,a),rw=width(r,right,b);
    while(lw+rw>room && (a>12 || b>12)) {
        if(a>=b) lw=width(r,left,--a);
        else rw=width(r,right,--b);
    }
    if(lw+rw<=room) return {{left,a,lw},{right,b,rw}};
    const int split=std::clamp(room/2,room-rw,lw);
    return {fit(r,left,split,a),fit(r,right,room-split,b)};
}
struct Footer { std::array<Line,3> keys; int gap; };
template<class R>
Footer footer(R* r,const std::array<std::string,3>& labels,int room) {
    Footer out{};
    int font=23;
    for(;;--font) {
        int free=room;
        for(int i=0;i<3;i++) {
            const int w=width(r,labels[i],font);
            out.keys[i]={labels[i],font,w};
            free-=w;
        }
        out.gap=std::clamp(free/2,12,34);
        if(free>=24) return out;
        if(font==12) break;
    }
    // Divide spare space between the longer labels first.
    int spare=room-24;
    std::array<int,3> order{0,1,2};
    std::sort(order.begin(),order.end(),[&](int a,int b){return out.keys[a].width<out.keys[b].width;});
    int remaining=3;
    for(int i:order) {
        out.keys[i]=fit(r,labels[i],spare/remaining--,font);
        spare-=out.keys[i].width;
    }
    return out;
}
}
