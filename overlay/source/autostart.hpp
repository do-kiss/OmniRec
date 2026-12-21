#pragma once
#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include "control.h"

namespace omnirec {
enum class BootState { Off, On, Error };
inline BootState bootState() {
    struct stat st{};
    if(stat(LAUNCH_FLAG,&st)==0) return S_ISREG(st.st_mode)?BootState::On:BootState::Error;
    return errno==ENOENT?BootState::Off:BootState::Error;
}
inline BootState flipBoot() {
    const auto before=bootState();
    if(before==BootState::Error) return before;
    if(before==BootState::On) {
        if(unlink(LAUNCH_FLAG)) return BootState::Error;
    } else {
        if(mkdir(LAUNCH_DIR,0777) && errno!=EEXIST) return BootState::Error;
        const int file=open(LAUNCH_FLAG,O_CREAT|O_EXCL|O_WRONLY,0666);
        if(file<0 || close(file)) return BootState::Error;
    }
    const auto after=bootState();
    return after==before?BootState::Error:after;
}
}
