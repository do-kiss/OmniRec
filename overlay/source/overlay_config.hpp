#pragma once
#include "omni_ini.hpp"
#include "autostart.hpp"
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace omnirec::ini {
struct OverlayFile {
    static bool setBoot(bool enabled) { return omnirec::setBoot(enabled); }
    static void prepare() {
        mkdir("sdmc:/config",0777);
        mkdir(OMNI_CONFIG_DIR,0777);
    }
    static size_t read(const char *path,void *buf,size_t cap) {
        const int fd=open(path,O_RDONLY);
        if(fd<0) return 0;
        struct stat st{};
        const bool ok=fstat(fd,&st)==0 && st.st_size>0 && size_t(st.st_size)<=cap &&
                      ::read(fd,buf,st.st_size)==st.st_size;
        close(fd);
        return ok?size_t(st.st_size):0;
    }
    static bool missing(const char *path) {
        struct stat st{};
        return stat(path,&st)!=0 && errno==ENOENT;
    }
    static bool move(const char *from,const char *to) { return missing(to) && std::rename(from,to)==0; }
    static bool remove(const char *path) { return unlink(path)==0; }
    static bool write(const char *path,View text) {
        const int fd=open(path,O_CREAT|O_EXCL|O_WRONLY,0666);
        if(fd<0) return false;
        const bool ok=::write(fd,text.data(),text.size())==ssize_t(text.size());
        return close(fd)==0 && ok;
    }
};
// Same request format as the core. Partial edits preserve countdown opacity
// and the history view even when no recorder process is running.
inline bool saveRecording(uint64_t request) {
    if(feedback::isModeRequest(request))
        return setFeedbackMode<OverlayFile>(feedback::Mode(uint8_t(request)));
    if(viewRequest(request)) return saveView<OverlayFile>(request);
    if(request==BootOn || request==BootOff) return OverlayFile::setBoot(request==BootOn);
    if(request==LogOn || request==LogOff) {
        const bool on=request==LogOn;
        return change<OverlayFile>(nullptr,nullptr,&on);
    }
    if((request>>56)==(feedback::Command>>56)) {
        unsigned scene;
        feedback::Effect effect{};
        return feedback::decode(request,scene,effect) && setEffect<OverlayFile>(scene,effect);
    }
    Config cfg{};
    if(!load<OverlayFile>(cfg) || !applyUpdate(cfg.recording,request)) return false;
    return save<OverlayFile>(cfg);
}
inline bool loadHistory(bool& names,bool& rightTime) {
    Config config{};
    if(!inspect<OverlayFile>(config)) return false;
    names=config.showNames;
    rightTime=config.rightTime;
    return true;
}
}
