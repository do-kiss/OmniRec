#pragma once
#include "features.hpp"

namespace omnirec::timer {
// Quick picks are saved independently. Only A or Y changes the armed timer.
struct Picker {
    QuickPicks picks;
    uint64_t saveAfter=0;
    unsigned column=1;
    unsigned number[3]{},before[3]{};
    unsigned span=160;
    uint64_t changed=0,pressed=0,next=0;
    int direction=0,held=0;
    unsigned previousRemainder=0;
    explicit Picker(QuickPicks saved):picks(saved) {
        if(!picks.valid()) picks={};
        if(picks.selected==QuickPicks::None) picks.selected=0;
        set(value(picks.selected));
    }
    unsigned value(unsigned i) const {
        return i<QuickPicks::Fixed?QuickPicks::minutes[i]*60:picks.custom[i-QuickPicks::Fixed];
    }
    void set(unsigned v) {
        number[0]=v/3600;
        number[1]=v/60%60;
        number[2]=v%60;
        previousRemainder=0;
        if(number[0]==MaxHours) column=0;
    }
    unsigned seconds() const { return number[0]*3600+number[1]*60+number[2]; }
    bool fixed(unsigned col) const { return col!=0 && number[0]==MaxHours; }
    void release() { held=0; }
    void focus(unsigned col) { release(); column=fixed(col)?0:col%3; }
    void snapshot(int sign,uint64_t now,unsigned ms) {
        for(unsigned i=0;i<3;i++) before[i]=number[i];
        changed=now; direction=sign; span=ms;
    }
    void remember(uint64_t now) {
        // Never replace a valid slot with zero while the wheel passes through it.
        if(picks.selected>=QuickPicks::Fixed && picks.selected<QuickPicks::Count && seconds())
            picks.custom[picks.selected-QuickPicks::Fixed]=seconds();
        saveAfter=now+250;
    }
    void preset(unsigned index,uint64_t now) {
        if(index>=QuickPicks::Count) return;
        const unsigned v=value(index);
        focus(1);
        snapshot(v>=seconds()?1:-1,now,195);
        set(v);
        picks.selected=index;
        remember(now);
    }
    void cycle(uint64_t now) {
        preset(picks.selected==QuickPicks::None?0:(picks.selected+1)%QuickPicks::Count,now);
    }
    // At the whole-hour ceiling, lock both lower wheels. Keep their values
    // in the editor so one step back restores the exact previous duration.
    bool step(int sign,uint64_t now,unsigned ms=155) {
        if(fixed(column) || (!column && ((!number[0] && sign<0) ||
           (number[0]==MaxHours && sign>0)))) return false;
        snapshot(sign,now,ms);
        if(column) number[column]=(int(number[column])+60+sign)%60;
        else {
            if(number[0]==MaxHours) {
                number[1]=previousRemainder/60;
                number[2]=previousRemainder%60;
            }
            number[0]=int(number[0])+sign;
            if(number[0]==MaxHours) {
                previousRemainder=number[1]*60+number[2];
                number[1]=number[2]=0;
            }
        }
        if(picks.selected!=QuickPicks::None) {
            if(picks.selected<QuickPicks::Fixed) picks.selected=QuickPicks::None;
            remember(now);
        }
        return true;
    }
    bool repeat(int sign,bool edge,uint64_t now) {
        if(!sign) { release(); return false; }
        if(edge) {
            held=sign; pressed=now; next=now+385;
            return step(sign,now);
        }
        if(held!=sign || now<next) return false;
        const auto age=now-pressed;
        const unsigned interval=age<1000?145:age<1950?92:60;
        next=now+interval;
        return step(sign,now,interval);
    }
    float progress(uint64_t now) const {
        if(!direction || now-changed>=span) return 1.f;
        const float t=float(now-changed)/span;
        return t*t*(3.f-2.f*t);
    }
};
}
