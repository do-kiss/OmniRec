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
inline bool setBoot(bool enabled) {
    const auto before=bootState();
    if(before==BootState::Error) return false;
    if((before==BootState::On)==enabled) return true;
    if(!enabled) return unlink(LAUNCH_FLAG)==0;
    if(mkdir(LAUNCH_DIR,0777) && errno!=EEXIST) return false;
    const int file=open(LAUNCH_FLAG,O_CREAT|O_EXCL|O_WRONLY,0666);
    return file>=0 && close(file)==0;
}
}
