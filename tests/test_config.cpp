#include "overlay_config.hpp"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <string>
using namespace omnirec;
namespace fs=std::filesystem;
using namespace omnirec::ini;
struct FailRename : OverlayFile {
    static bool move(const char *a,const char *b) {
        return View(a)!=temp && OverlayFile::move(a,b);
    }
};
int main() {
    using feedback::Mode;
    static_assert(feedback::nextMode(Mode::Default)==Mode::Custom &&
                  feedback::nextMode(Mode::Custom)==Mode::Off && feedback::nextMode(Mode::Off)==Mode::Default);
    char buffer[ConfigBytes];
    for(unsigned i=0;i<24000;i++) {
        unsigned raw=withMode((i%3)|((i&7)<<2 & 12)|((i&24)<<4),i%KeyCount);
        raw=withTransparency(withCountdown(raw,i%6),i%101);
        raw=withPosition(withHoldStep(raw,i%7),(i/7)%6);
        raw=withNaming(raw,(i%12)|((i/12%2)*names::NoPrefix));
        Config input{{raw,(i/6)%101,bool(i%3),uint8_t(i%31)},bool(i%2)},out{};
        auto& keys=input.recording.bindings;
        for(unsigned j=0;j<3;++j) {
            auto b=shortcut::Binding{uint8_t(1+(i+11*j)%(KeyCount-1)),uint8_t((i/7+j)%3),
                                     uint8_t(1+(i/3+j)%6),uint8_t(2+(i+j)%2)};
            // Generate conflict-free samples without changing the gesture being tested.
            while(keys.conflict(j,b)!=shortcut::Count) b.key=uint8_t(b.key%(KeyCount-1)+1);
            keys.action[j]=b;
        }
        input.recording.config=showRecord(raw,keys.action[0]);
        input.recording.stopSeconds=i%(timer::MaxSeconds+1);
        input.timerPicks={{uint16_t(1+i%timer::MaxSeconds),uint16_t(1+i/2),uint16_t(1+i/3)},uint8_t(i%9)};
        input.logging=bool(i%3);
        input.feedbackMode=Mode(i%3);
        input.rightTime=i&2;
        input.recording.layers=i&AllLayers;
        const auto scene=i%feedback::Count;
        auto& e=input.controller.scenes[scene];
        if(feedback::isLoop(scene)) e.light=feedback::Slow;
        else e={uint8_t(i/5%5),uint8_t(1+i%100),uint8_t(i%6),uint8_t(1+i/11%5)};
        if(scene==feedback::Countdown) {
            e.cadence=(i/feedback::Count)%2?feedback::EachSecond:feedback::Once;
            e.repeats=1;
        }
        e.brightness=1+(i/5)%15;
        e.speed=(i/75)%feedback::speeds;
        assert(encode(input,buffer,sizeof buffer) && decode(buffer,out));
        assert(input.feedbackMode==out.feedbackMode);
        assert(out.controller.scenes[scene].pack()==e.pack());
        assert(input.recording.config==out.recording.config);
        assert(input.recording.countdownAlpha==out.recording.countdownAlpha);
        assert(input.recording.mp4==out.recording.mp4 && input.recording.layers==out.recording.layers);
        assert(keys.pack()==out.recording.bindings.pack());
        assert(input.recording.gapStep==out.recording.gapStep);
        assert(input.recording.stopSeconds==out.recording.stopSeconds);
        assert(input.timerPicks==out.timerPicks);
        assert(input.rightTime==out.rightTime);
        assert(input.showNames==out.showNames && input.logging==out.logging);
    }
    // Longest labels, three long combinations, and custom controller
    // feedback must still fit the shared INI buffer on every device.
    Config large{};
    auto &prefs=large.recording;
    prefs.config=withMode(withPosition(withTransparency(withNaming(Default|4|8|256,9|128),100),4),30);
    prefs.layers=0; prefs.countdownAlpha=100; prefs.stopSeconds=timer::MaxSeconds;
    prefs.bindings={{{30,shortcut::Long,6,3},{6,shortcut::Long,6,3},{16,shortcut::Long,6,2}}}; large.rightTime=true;
    prefs.config=showRecord(prefs.config,prefs.bindings.action[0]);
    for(auto& e:large.controller.scenes) e={feedback::Triple,100,feedback::Heart,5,15,4};
    for(auto scene:{feedback::Running,feedback::Paused})
        large.controller.scenes[scene]={feedback::Silent,100,feedback::Heart,1,15,4};
    large.controller.scenes[feedback::Countdown]={feedback::Triple,100,feedback::Heart,1,15,4,feedback::EachSecond};
    large.timerPicks={{14400,14400,14400},7};
    assert(encode(large,buffer,sizeof buffer));
    Config parsed{};
    assert(decode(buffer,parsed) && parsed.recording.stopSeconds==14400 && parsed.timerPicks==large.timerPicks);
    const std::string encoded(buffer);
    auto invalidLimit=encoded;
    invalidLimit.replace(invalidLimit.find("14400"),5,"14401");
    assert(!decode(invalidLimit,parsed));
    for(auto invalid:{"selected = nope","custom_1_seconds = 14401","custom_2_seconds = -1",
                      "custom_3_seconds = 0","custom_3_seconds = 123456","custom_4_seconds = 10",
                      "selected = 5min\nselected = custom_1"}) {
        auto text=encoded;
        const auto at=text.find("[timer]");
        text.replace(at,text.find("[shortcut]")-at,std::string("[timer]\n")+invalid+"\n");
        assert(!decode(text,parsed));
    }
    Config old{};
    std::string legacy(buffer);
    auto pos=legacy.find("record =");
    assert(pos!=std::string::npos);
    legacy.replace(pos,legacy.find("\n\n",pos)-pos,"buttons = CAPTURE\nhold_ms = 1500\nreplay = double\ntap_interval_ms = 180");
    assert(decode(legacy,old) && old.recording.bindings.pack()==shortcut::Set{}.pack());
    legacy.insert(legacy.find("\n\n",pos),"\npause_buttons = LS+RS\npause_hold_ms = 2000");
    assert(decode(legacy,old) && old.recording.bindings.action[1].key==3 && old.recording.bindings.action[2].taps==2);
    shortcut::Binding b;
    for(auto bad:{"unknown,tap,500,2","CAPTURE,hold,0,2","off,tap,500,2","CAPTURE,x,500,3",
                  "CAPTURE,hold,1000,4","CAPTURE,hold,1200,2","CAPTURE,hold,1000,","LS+RS,hold,500,2,3"})
        assert(!readBinding(bad,b));
    // Fresh SD install: the language directory exists but there is no INI.
    fs::create_directories(OMNI_CONFIG_DIR "/lang");
    Config first{};
    first.controller.scenes[feedback::Countdown].strength=0;
    assert(!fs::exists(file) && load<OverlayFile>(first));
    assert(!first.recording.stopSeconds && !first.timerPicks.selected);
    for(auto value:first.timerPicks.custom) assert(value==180);
    const auto bytes=OverlayFile::read(file,buffer,sizeof buffer);
    assert(first.feedbackMode==Mode::Default);
    constexpr View preset=
        "[controller]\nmode = default\n; rumble, strength, light, repeats/cadence, brightness, speed\n"
        "start = long,50,single,1,10,2\nrecording = off,70,breathe,1,8,3\n"
        "saved = triple,70,triple,1,10,5\ncancelled = short,50,single,1,10,2\n"
        "failed = triple,70,rapid,1,10,5\ncountdown = double,50,heartbeat,each_second,10,4\n"
        "pause = double,50,double,1,10,5\npaused = off,70,slow,1,10,3\nresume = double,70,double,1,10,5\n";
    assert(View(buffer,bytes).ends_with(preset));
    assert(!saveRecording(feedback::request(feedback::Start,{})));
    assert(!saveRecording(feedback::ModeCommand+3));
    assert(!saveRecording(feedback::ModeCommand+256));
    bool mode=false,rightTime=true;
    assert(loadHistory(mode,rightTime) && mode && !rightTime);
    Config disk{};
    assert(readConfig<OverlayFile>(disk) && disk.recording.config==Default &&
           disk.recording.countdownAlpha==DefaultCountdownAlpha);
    assert(modeOf(disk.recording.config)==Capture && holdStep(disk.recording.config)==3 && !disk.logging &&
           disk.recording.bindings.pack()==shortcut::Set{}.pack() && gapMs(disk.recording.gapStep)==180);
    auto selection=shortcut::Set{}.exchanged(0,1);
    selection.action[1]={30,shortcut::Long,6,3};
    assert(saveRecording(shortcut::request(selection)));
    auto bad=selection;
    bad.action[1]=bad.action[0];
    assert(!saveRecording(shortcut::request(bad)));
    assert(!saveRecording(shortcut::request(selection)|(1ull<<40)));
    assert(saveRecording(formatRequest(Default,true)));
    assert(readConfig<OverlayFile>(disk) && disk.recording.bindings.pack()==selection.pack() && disk.recording.mp4);
    assert(!holdStep(disk.recording.config) && modeOf(disk.recording.config)==Capture);
    feedback::Effect previousLed{};
    assert(readEffect("short,75,single,2",feedback::Start,previousLed));
    assert(previousLed.brightness==10 && previousLed.speed==2);
    for(auto bad:{"short,75,single,2,7","short,75,single,2,0,1","off,50,solid,1,16,3",
                  "short,75,single,2,1,0","short,75,single,2,1,6","short,75,single,2,1,3,4"})
        assert(!readEffect(bad,feedback::Start,previousLed));
    assert(disk.feedbackMode==Mode::Default);
    assert(encode(disk,buffer,sizeof buffer));
    const View all(buffer);
    const auto cut=all.find("[controller]");
    assert(cut!=View::npos);
    Config defaults{};
    assert(decode(all.substr(0,cut),defaults));
    assert(defaults.feedbackMode==Mode::Default);
    assert(!decode(std::string(all)+"mode = off\n",defaults));
    assert(!decode(std::string(all.substr(0,cut))+"[controller]\nmode = unknown\n",defaults));
    assert(decode(std::string(all.substr(0,cut))+"[controller]\nstart = short,50,off,1,10,3\n",defaults));
    assert(defaults.controller.scenes[feedback::Start].strength==50);
    assert(defaults.controller.scenes[feedback::Saved].strength==70);
    assert(decode(all.substr(0,all.find("pause = double,50,double,1,10,5")),defaults));
    for(auto scene:{feedback::Pause,feedback::Paused,feedback::Resume})
        assert(defaults.controller.scenes[scene].pack()==feedback::Preset.scenes[scene].pack());
    assert(saveRecording(feedback::modeRequest(Mode::Custom)));
    assert(!setEffect<OverlayFile>(feedback::Paused,{feedback::Double,70,feedback::Slow}));
    assert(!setEffect<OverlayFile>(feedback::Paused,{0,70,feedback::Slow,2}));
    assert(setEffect<OverlayFile>(feedback::Pause,{feedback::Double,70,feedback::Twice}));
    assert(setEffect<OverlayFile>(feedback::Paused,{0,70,feedback::Breathe}));
    assert(setEffect<OverlayFile>(feedback::Resume,{feedback::Short,70,feedback::Single}));
    assert(readConfig<OverlayFile>(disk));
    assert(disk.controller.scenes[feedback::Pause].motor==feedback::Double);
    assert(disk.controller.scenes[feedback::Paused].light==feedback::Breathe);
    assert(disk.controller.scenes[feedback::Resume].motor==feedback::Short);
    assert(!decode(std::string(all)+"failed = off,100,off,1\n",defaults));
    assert(!decode(std::string(all.substr(0,cut))+"[controller]\nrecording = short,50,off,1\n",defaults));
    assert(!setEffect<OverlayFile>(feedback::Start,{feedback::Short,101,0,1}));
    assert(setEffect<OverlayFile>(feedback::Start,{feedback::Double,73,feedback::Breathe,4,7,4}));
    feedback::Profile active{};
    assert(setFeedbackMode<OverlayFile>(Mode::Off,&active));
    for(auto e:active.scenes) assert(!e.enabled());
    assert(!saveRecording(feedback::request(feedback::Start,{})));
    assert(!setFeedbackMode<FailRename>(Mode::Default,&active));
    assert(!active.scenes[feedback::Start].enabled());
    assert(setFeedbackMode<OverlayFile>(Mode::Default,&active));
    assert(active.scenes[feedback::Start].motor==feedback::Long);
    assert(!setEffect<OverlayFile>(feedback::Start,{}));
    assert(setFeedbackMode<OverlayFile>(Mode::Custom,&active));
    assert(active.scenes[feedback::Start].motor==feedback::Double);
    const bool enabled=true;
    assert(change<OverlayFile>(nullptr,nullptr,&enabled));
    Preferences previous{withMode(Default|4|8,5),88};
    assert(change<OverlayFile>(&previous,nullptr));
    assert(saveRecording(historyRequest(true,true)) && loadHistory(mode,rightTime) && mode && rightTime);
    assert(readConfig<OverlayFile>(disk) && disk.recording.config==previous.config && disk.recording.countdownAlpha==88);
    previous.config=withNaming(previous.config,139);
    assert(change<OverlayFile>(&previous,nullptr));
    assert(loadHistory(mode,rightTime) && mode);
    assert(readConfig<OverlayFile>(disk) && disk.recording.config==previous.config);
    assert(disk.recording.bindings.pack()==shortcut::Set{}.pack() && gapMs(disk.recording.gapStep)==180);
    assert(saveRecording(tapGapRequest(previous.config,30)));
    assert(!saveRecording(tapGapRequest(previous.config,31)));
    assert(saveRecording(shortcut::request(selection)));
    assert(!saveRecording(uint64_t(4)<<48|previous.config));
    assert(disk.recording.layers==DefaultLayers && DefaultLayers==59);
    assert(saveRecording(layerRequest(previous.config,VideoLayer::Badge,true)));
    assert(saveRecording(layerRequest(previous.config,VideoLayer::Overlays,false)));
    assert(!disk.recording.mp4 && saveRecording(formatRequest(previous.config,true)));
    assert(saveRecording(updateRequest(withCountdown(Default,5),42)));
    assert(saveRecording(withCountdown(Default,1)));
    assert(readConfig<OverlayFile>(disk) && disk.showNames && disk.rightTime && disk.logging && disk.recording.countdownAlpha==42 &&
           countdown(disk.recording.config)==1 && disk.recording.mp4 && disk.recording.bindings.pack()==selection.pack() && disk.recording.gapStep==30 && disk.recording.layers==(AllLayers^layerBit(VideoLayer::Overlays)));
    assert(saveRecording(formatRequest(disk.recording.config,false)));
    assert(readConfig<OverlayFile>(disk) && !disk.recording.mp4 && disk.recording.countdownAlpha==42);
    const feedback::Effect expected{feedback::Double,73,feedback::Breathe,4,7,4};
    assert(disk.controller.scenes[feedback::Start].pack()==expected.pack());
    assert(!saveRecording(updateRequest(Default,101)));
    assert(saveRecording(timer::request(30)) && !saveRecording(timer::request(14401)));
    assert(readConfig<OverlayFile>(disk) && disk.recording.stopSeconds==30);
    timer::QuickPicks picks{{30,14400,30},7};
    assert(saveRecording(timer::picksRequest(picks)));
    assert(readConfig<OverlayFile>(disk) && disk.recording.stopSeconds==30 && disk.timerPicks==picks);
    assert(disk.showNames && disk.rightTime && disk.logging && disk.controller.scenes[feedback::Start].pack()==expected.pack());
    assert(saveRecording(timer::request(0)));
    assert(readConfig<OverlayFile>(disk) && !disk.recording.stopSeconds && disk.timerPicks==picks);
    assert(saveRecording(timer::request(14400)) && saveRecording(timer::request(0)));
    assert(readConfig<OverlayFile>(disk) && !disk.recording.stopSeconds && disk.timerPicks==picks);
    assert(!saveRecording(timer::picksRequest({{14401,180,180},5})));
    assert(!saveRecording(timer::picksRequest({{180,180,180},9})));
    assert(!saveRecording(historyRequest(true,true)|4));
    assert(change<OverlayFile>(&disk.recording,nullptr) && saveRecording(historyRequest(true,true)));
    assert(readConfig<OverlayFile>(disk) && disk.timerPicks==picks);
    fs::rename(file,backup);
    assert(loadHistory(mode,rightTime) && mode);
    assert(fs::exists(backup) && !fs::exists(file) && !fs::exists(temp));
    mode=false;
    assert(!change<FailRename>(nullptr,&mode));
    assert(loadHistory(mode,rightTime) && mode);
    assert(saveRecording(historyRequest(false,false)) && loadHistory(mode,rightTime) && !mode && rightTime);
    assert(saveRecording(historyRequest(true,false)) && loadHistory(mode,rightTime) && !mode && !rightTime);
    assert(!fs::exists(backup) && !fs::exists(temp));
    assert(!fs::exists(OMNI_CONFIG_DIR "/overlay.ini") && !fs::exists(OMNI_CONFIG_DIR "/recording.ini"));
    std::ofstream(file)<<"[history]\nsecond_line = invalid\n";
    assert(!saveRecording(historyRequest(false,true)));
    fs::remove(file);
    assert(loadHistory(mode,rightTime) && mode && !rightTime);
    assert(!fs::exists(file) && !fs::exists(backup) && !fs::exists(temp));
    assert(saveRecording(LogOn) && readConfig<OverlayFile>(disk) && disk.recording.config==Default && disk.logging);
    assert(saveRecording(feedback::modeRequest(Mode::Custom)));
    assert(saveRecording(feedback::request(feedback::Start,expected)));
    assert(readConfig<OverlayFile>(disk) && disk.controller.scenes[feedback::Start].pack()==expected.pack());
    assert(!fs::exists(ROOT));
    puts("Single INI: 24000 round trips, clean defaults, offline L/R, settings isolation and interrupted commits OK");
}
