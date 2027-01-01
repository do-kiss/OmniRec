#pragma once
#include "omni_ini.hpp"
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace omnirec::ini {
struct OverlayFile {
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
    Config cfg{};
    if(!load<OverlayFile>(cfg) || !applyUpdate(cfg.recording,request)) return false;
    return save<OverlayFile>(cfg);
}
inline bool saveTimerPicks(const timer::QuickPicks& picks) {
    Config config{};
    if(!load<OverlayFile>(config)) return false;
    if(config.timerPicks==picks) return true;
    config.timerPicks=picks;
    return save<OverlayFile>(config);
}
inline bool saveHistory(bool names,bool rightTime) {
    Config config{};
    if(!load<OverlayFile>(config)) return false;
    config.showNames=names;
    config.rightTime=rightTime;
    return save<OverlayFile>(config);
}
inline bool loadHistory(bool& names,bool& rightTime) {
    Config config{};
    if(!load<OverlayFile>(config)) return false;
    names=config.showNames;
    rightTime=config.rightTime;
    return true;
}
}
