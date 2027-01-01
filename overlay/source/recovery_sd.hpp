// Own the temporary file exclusively until all media, index and metadata
// are flushed. Cancel, error and overlay exit remove only our own partial.
class RecoverySD {
    FsFileSystem* fs=nullptr;
    FsFile source{},target{};
    bool reading=false,writing=false,owned=false;
    std::string temp,dest;
    uint64_t pos=0;
    char id[32];
public:
    omnirec::recovery::Job job;
    omnirec::dates::Stamp startTime{};
    alignas(16) uint8_t buffer[128*1024];
    ~RecoverySD() {
        if(reading) fsFileClose(&source);
        if(writing) fsFileClose(&target);
        if(owned) fsFsDeleteFile(fs,temp.c_str());
    }
    bool begin(const hist::Part& part) {
        fs=fsdevGetDeviceFileSystem("sdmc");
        if(!fs || !hist::safeName(part.name) ||
           R_FAILED(fsFsOpenFile(fs,recordPath(part.name).c_str(),FsOpenMode_Read,&source))) return false;
        reading=true;
        s64 bytes=0;
        if(R_FAILED(fsFileGetSize(&source,&bytes)) || bytes!=s64(part.bytes) ||
           !job.begin(*this,part)) return false;
        uint8_t nonce[16];
        randomGet(nonce,sizeof nonce);
        omnirec::dates::idHex(id,nonce);
        const auto name=std::string("OmniRec_Recovered_")+std::string(id,16);
        temp=recordPath("."+name+".tmp");
        dest=recordPath(name+(job.mp4?".mp4":".mkv"));
        if(R_FAILED(fsFsCreateFile(fs,temp.c_str(),0,0))) return false;
        owned=true;
        writing=R_SUCCEEDED(fsFsOpenFile(fs,temp.c_str(),FsOpenMode_Read|FsOpenMode_Write|FsOpenMode_Append,&target));
        return writing;
    }
    bool space(uint64_t size) {
        s64 free=0;
        return R_SUCCEEDED(fsFsGetFreeSpace(fs,recordDir,&free)) &&
               free>0 && uint64_t(free)>size+omnirec::Reserve;
    }
    bool read(uint64_t at,uint8_t* p,size_t n) {
        u64 got=0;
        return R_SUCCEEDED(fsFileRead(&source,at,p,n,FsReadOption_None,&got)) && got==n;
    }
    uint64_t position() const { return pos; }
    bool append(const void* p,size_t n) {
        if(R_FAILED(fsFileWrite(&target,pos,p,n,FsWriteOption_None))) return false;
        pos+=n;
        return true;
    }
    bool beginIndex(uint64_t n) {
        return n>=pos && R_SUCCEEDED(fsFileSetSize(&target,n));
    }
    bool indexRead(uint64_t at,uint8_t* p,size_t n) {
        u64 got=0;
        return at+n<=pos && R_SUCCEEDED(fsFileRead(&target,at,p,n,FsReadOption_None,&got)) && got==n;
    }
    bool indexWrite(uint64_t at,const uint8_t* p,size_t n) {
        return R_SUCCEEDED(fsFileWrite(&target,at,p,n,FsWriteOption_None));
    }
    bool patchEnd(uint64_t at,const uint8_t* p,size_t n) { return at+n<=pos && indexWrite(at,p,n); }
    omnirec::recovery::Result tick() {
        using Status=omnirec::recovery::Result;
        auto state=job.step(*this,id);
        if(state!=Status::Saved) return state;
        if(R_FAILED(fsFileFlush(&target))) return Status::Invalid;
        fsFileClose(&target);
        writing=false;
        if(R_FAILED(fsFsRenameFile(fs,temp.c_str(),dest.c_str()))) return Status::Invalid;
        owned=false;
        return Status::Saved;
    }
};
