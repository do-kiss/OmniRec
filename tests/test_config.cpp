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
    char buffer[768];
    for(unsigned i=0;i<24000;i++) {
        unsigned raw=withMode((i%3)|((i&7)<<2 & 12)|((i&24)<<4),i%KeyCount);
        raw=withTransparency(withCountdown(raw,i%6),i%101);
        raw=withPosition(withHoldStep(raw,i%7),(i/7)%6);
        raw=withNaming(raw,(i%12)|((i/12%2)*names::NoPrefix));
        Config input{{raw,(i/6)%101,bool(i%3),uint8_t(i%3),uint8_t(i%31)},bool(i%2)},out{};
        input.logging=bool(i%3);
        input.recording.layers=i&AllLayers;
        assert(encode(input,buffer,sizeof buffer) && decode(buffer,out));
        assert(input.recording.config==out.recording.config);
        assert(input.recording.countdownAlpha==out.recording.countdownAlpha);
        assert(input.recording.mp4==out.recording.mp4 && input.recording.layers==out.recording.layers);
        assert(input.recording.replay==out.recording.replay);
        assert(input.recording.gapStep==out.recording.gapStep);
        assert(input.showNames==out.showNames && input.logging==out.logging);
    }
    fs::create_directory("sdmc:");
    bool mode=true;
    assert(loadHistory(mode) && !mode);
    Config disk{};
    assert(readConfig<OverlayFile>(disk) && disk.recording.config==Default &&
           disk.recording.countdownAlpha==DefaultCountdownAlpha);
    assert(shortcutMode(disk.recording.config)==Capture && disk.recording.replay==1 &&
           gapMs(disk.recording.gapStep)==180);
    assert(!disk.logging);
    const bool enabled=true;
    assert(change<OverlayFile>(nullptr,nullptr,&enabled));
    Preferences previous{withMode(Default|4|8,5),88};
    assert(change<OverlayFile>(&previous,nullptr));
    assert(saveHistory(true) && loadHistory(mode) && mode);
    assert(readConfig<OverlayFile>(disk) && disk.recording.config==previous.config && disk.recording.countdownAlpha==88);
    previous.config=withNaming(previous.config,139);
    assert(change<OverlayFile>(&previous,nullptr));
    assert(loadHistory(mode) && mode);
    assert(readConfig<OverlayFile>(disk) && disk.recording.config==previous.config);
    assert(disk.recording.replay==1 && gapMs(disk.recording.gapStep)==180);
    assert(saveRecording(tapGapRequest(previous.config,30)));
    assert(!saveRecording(tapGapRequest(previous.config,31)));
    assert(saveRecording(replayRequest(previous.config,2)));
    assert(!saveRecording(uint64_t(4)<<48|previous.config));
    assert(disk.recording.layers==DefaultLayers && DefaultLayers==59);
    assert(saveRecording(layerRequest(previous.config,VideoLayer::Badge,true)));
    assert(saveRecording(layerRequest(previous.config,VideoLayer::Overlays,false)));
    assert(!disk.recording.mp4 && saveRecording(formatRequest(previous.config,true)));
    assert(saveRecording(updateRequest(withCountdown(Default,5),42)));
    assert(saveRecording(withCountdown(Default,1)));
    assert(readConfig<OverlayFile>(disk) && disk.showNames && disk.logging && disk.recording.countdownAlpha==42 &&
           countdown(disk.recording.config)==1 && disk.recording.mp4 && disk.recording.replay==2 && disk.recording.gapStep==30 && disk.recording.layers==(AllLayers^layerBit(VideoLayer::Overlays)));
    assert(saveRecording(formatRequest(disk.recording.config,false)));
    assert(readConfig<OverlayFile>(disk) && !disk.recording.mp4 && disk.recording.countdownAlpha==42);
    assert(!saveRecording(updateRequest(Default,101)));
    fs::rename(file,backup);
    assert(loadHistory(mode) && mode);
    mode=false;
    assert(!change<FailRename>(nullptr,&mode));
    assert(loadHistory(mode) && mode);
    assert(saveHistory(false) && loadHistory(mode) && !mode);
    assert(!fs::exists(backup) && !fs::exists(temp));
    assert(!fs::exists(OMNI_CONFIG_DIR "/overlay.ini") && !fs::exists(OMNI_CONFIG_DIR "/recording.ini"));
    std::ofstream(file)<<"[history]\nsecond_line = invalid\n";
    assert(!saveHistory(true));
    fs::remove(file);
    assert(loadHistory(mode) && !mode);
    assert(readConfig<OverlayFile>(disk) && disk.recording.config==Default);
    assert(!fs::exists(ROOT));
    puts("Single INI: 24000 round trips, clean defaults, offline ZL, settings isolation and interrupted commits OK");
}
