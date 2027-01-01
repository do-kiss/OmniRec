#pragma once
// Share the history file filter with the idle hint. A single row can be
// consumed at a time so the home page never blocks on a directory walk.
template<unsigned Count>
class RecordingFiles {
    FsFileSystem *fs=fsdevGetDeviceFileSystem("sdmc");
    FsDir dir{};
    FsDirectoryEntry batch[Count];
    s64 count=0,at=0;
    bool opened=false;
public:
    bool failed=false;
    ~RecordingFiles() { if(opened) fsDirClose(&dir); }
    bool step(hist::Catalog& out) {
        if(!opened) {
            if(!fs || R_FAILED(fsFsOpenDirectory(fs,recordDir,FsDirOpenMode_ReadFiles,&dir))) {
                failed=true;
                return false;
            }
            opened=true;
        }
        if(at==count) {
            if(R_FAILED(fsDirRead(&dir,&count,Count,batch))) { failed=true; return false; }
            if(!count) return false;
            at=0;
        }
        const auto& item=batch[at++];
        const std::string_view name(item.name);
        if((name.starts_with(".OmniRec_Recovered_") && name.ends_with(".tmp")) ||
           item.file_size<s64(omnirec::dates::Total) || !hist::safeName(item.name)) return true;
        FsFile f{};
        const std::string path=recordPath(item.name);
        if(R_FAILED(fsFsOpenFile(fs,path.c_str(),FsOpenMode_Read,&f))) { out.incomplete=true; return true; }
        unsigned char header[1536];
        u64 read=0;
        const auto result=fsFileRead(&f,0,header,sizeof header,FsReadOption_None,&read);
        fsFileClose(&f);
        if(R_SUCCEEDED(result) && read==std::min<u64>(item.file_size,sizeof header))
            out.add(item.name,item.file_size,header,read);
        else out.incomplete=true;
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
    std::unique_ptr<omnirec::media::Reader> reader;
    omnirec::media::Summary summary{};
    bool failed=false;
    bool complete(const hist::Recording& entry) const { return summary.parts==entry.parts.size(); }
    void inspectPart(const hist::Recording& entry) {
        if(failed || complete(entry)) return;
        const auto& part=entry.parts[summary.parts];
        if(!reader) reader=std::make_unique<omnirec::media::Reader>();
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
