#pragma once
#include "heap_buffer.hpp"

// Keep Switch FS paths bounded and allocation-free during scan and unlink.
static bool fixedRecordPath(std::string_view name,char (&path)[FS_MAX_PATH]) {
    const std::string_view dir(recordDir);
    if(!hist::safeName(name) || dir.size()+1+name.size()>=sizeof path) return false;
    std::memcpy(path,dir.data(),dir.size());
    path[dir.size()]='/';
    std::memcpy(path+dir.size()+1,name.data(),name.size());
    path[dir.size()+1+name.size()]=0;
    return true;
}

// Share the history file filter with the idle hint. A single row can be
// consumed at a time so the home page never blocks on a directory walk.
template<unsigned Count>
class RecordingFiles {
    FsFileSystem *fs=fsdevGetDeviceFileSystem("sdmc");
    FsDir dir{};
    omnirec::Buffer<FsDirectoryEntry> batch=omnirec::tryBuffer<FsDirectoryEntry>(Count);
    s64 count=0,at=0;
    bool opened=false,allowWriterLock;
    template<class Destination> void fileError(Destination& out,unsigned rc) {
        // FS TargetLocked. Only the history view with a confirmed live writer
        // may omit one locked part. An SD error or a second lock is unexpected.
        if(allowWriterLock && R_VALUE(rc)==MAKERESULT(2,7)) allowWriterLock=false;
        else out.incomplete=true;
    }
public:
    explicit RecordingFiles(bool writing=false) noexcept:allowWriterLock(writing) {}
    bool failed=false;
    ~RecordingFiles() { if(opened) fsDirClose(&dir); }
    bool lowMemory() const { return !batch; }
    template<class Destination> bool step(Destination& out) {
        if(!batch) { failed=true; return false; }
        if(!opened) {
            if(!fs || R_FAILED(fsFsOpenDirectory(fs,recordDir,FsDirOpenMode_ReadFiles,&dir))) {
                failed=true;
                return false;
            }
            opened=true;
        }
        if(at==count) {
            if(R_FAILED(fsDirRead(&dir,&count,Count,batch.get()))) { failed=true; return false; }
            if(!count) return false;
            at=0;
        }
        const auto& item=batch[at++];
        const std::string_view name(item.name);
        char path[FS_MAX_PATH];
        if((name.starts_with(".OmniRec_Recovered_") && name.ends_with(".tmp")) ||
           item.file_size<s64(omnirec::dates::Total) || !fixedRecordPath(name,path)) return true;
        FsFile f{};
        const auto openResult=fsFsOpenFile(fs,path,FsOpenMode_Read,&f);
        if(R_FAILED(openResult)) { fileError(out,openResult); return true; }
        unsigned char header[1536];
        u64 read=0;
        const auto result=fsFileRead(&f,0,header,sizeof header,FsReadOption_None,&read);
        fsFileClose(&f);
        if(R_SUCCEEDED(result) && read==std::min<u64>(item.file_size,sizeof header))
            out.add(item.name,item.file_size,header,read);
        else fileError(out,result);
        return true;
    }
};

// Shared incremental metadata reader for details and the last-recording card.
struct MediaScan {
    struct Input {
        FsFile handle{};
        bool opened=false;
        void close() { if(opened) fsFileClose(&handle); opened=false; }
        ~Input() { close(); }
        bool read(uint64_t at,uint8_t *buf,size_t n) {
            u64 got=0;
            return R_SUCCEEDED(fsFileRead(&handle,at,buf,n,FsReadOption_None,&got)) && got==n;
        }
    } file;
    omnirec::Object<omnirec::media::Reader> reader;
    omnirec::media::Summary summary{};
    bool failed=false;
    bool complete(const hist::Recording& entry) const { return summary.parts==entry.parts.size(); }
    void inspectPart(const hist::Recording& entry) {
        if(failed || complete(entry)) return;
        const auto& part=entry.parts[summary.parts];
        if(!reader) reader=omnirec::tryObject<omnirec::media::Reader>();
        if(!reader) { failed=true; return; }
        if(!file.opened) {
            auto fs=fsdevGetDeviceFileSystem("sdmc");
            if(!fs || R_FAILED(fsFsOpenFile(fs,recordPath(part.name).c_str(),FsOpenMode_Read,&file.handle))) {
                failed=true;
                reader.reset();
                return;
            }
            file.opened=true;
            reader->reset();
        }
        // Limit legacy reads to a small slice of each UI frame, even on slow cards.
        const auto until=armGetSystemTick()+armNsToTicks(2000000);
        for(unsigned i=0;i<32;++i) {
            if(!reader->step(file,part)) failed=true;
            if(failed || reader->done()) {
                if(!failed) summary.add(reader->info,reader->isMp4);
                file.close();
                if(failed || complete(entry)) reader.reset();
                break;
            }
            if(armGetSystemTick()>=until) break;
        }
    }
};
