// A mod's own package files, read-only (wwhd_asset_read): assets/<flat name> of the calling mod's installed package,
// of the asset types below, read in parts as the game streams its music from disc. A few files stay open per mod
// (a stream read every few frames does not reopen its file); they close with the mod.
#pragma once
#include "guest_files.h"
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>
#ifndef _WIN32
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
namespace guestmods {
// the asset types a mod may read (the ones the mods guard lets into a package's assets/): the one list
inline constexpr std::string_view kReadableAssetTypes[]={".rmc"};
inline constexpr uint32_t kAssetReadMax=1024*1024;  // bytes per call

inline bool readable_asset_name(const std::string& name) {
    if(!flat_name_ok(name))return false;
    const auto dot=name.rfind('.');
    if(dot==std::string::npos)return false;
    std::string type=name.substr(dot);
    for(char& c:type)if(c>='A'&&c<='Z')c+='a'-'A';
    for(auto allowed:kReadableAssetTypes)if(type==allowed)return true;
    return false;
}

class Assets {
#ifdef _WIN32
    using Handle=HANDLE;
#else
    using Handle=int;
#endif
    struct Open { std::string name; Handle handle; uint64_t size=0, used=0; };
    static constexpr size_t kOpenMax=4;
    std::filesystem::path root_;  // <package>/assets
    std::mutex mutex_;
    std::vector<Open> open_;
    uint64_t clock_=0;

    static bool link(const std::filesystem::path& p) {
#ifdef _WIN32
        auto attributes=GetFileAttributesW(p.c_str());
        return attributes!=INVALID_FILE_ATTRIBUTES&&(attributes&FILE_ATTRIBUTE_REPARSE_POINT);
#else
        return std::filesystem::is_symlink(p);
#endif
    }
    static void close_handle(Handle h) {
#ifdef _WIN32
        CloseHandle(h);
#else
        ::close(h);
#endif
    }
    // the package's assets/ folder (no link on the way from the package folder) and the file in it: a regular file
    // with one name, not a link, whose resolved path stays inside the resolved assets/
    bool open_file(const std::string& name,Open& out) {
        std::error_code ec;
        if(root_.empty()||link(root_.parent_path())||link(root_)||!std::filesystem::is_directory(root_,ec))return false;
        const auto inside=std::filesystem::canonical(root_,ec);if(ec)return false;
        const auto file=std::filesystem::weakly_canonical(root_/name,ec);if(ec||file.parent_path()!=inside)return false;
#ifdef _WIN32
        // (shared for reading and deletion, as POSIX: the package folder can be replaced or removed while a stream is open)
        HANDLE f=CreateFileW((root_/name).c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        if(f==INVALID_HANDLE_VALUE)return false;
        BY_HANDLE_FILE_INFORMATION info{};
        if(!GetFileInformationByHandle(f,&info)||(info.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY))||info.nNumberOfLinks!=1){CloseHandle(f);return false;}
        out.size=(uint64_t(info.nFileSizeHigh)<<32)|info.nFileSizeLow;
#else
        int directory=open(root_.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
        if(directory<0)return false;
        int f=openat(directory,name.c_str(),O_RDONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK);
        close(directory);if(f<0)return false;
        struct stat status{};
        if(fstat(f,&status)||!S_ISREG(status.st_mode)||status.st_nlink!=1){close(f);return false;}
        out.size=uint64_t(status.st_size);
#endif
        out.name=name;out.handle=f;
        return true;
    }
    Open* find_or_open(const std::string& name) {
        for(auto& o:open_)if(o.name==name){o.used=++clock_;return &o;}
        Open o;
        if(!open_file(name,o))return nullptr;
        if(open_.size()>=kOpenMax) {  // the least recently read goes
            auto oldest=open_.begin();
            for(auto it=open_.begin();it!=open_.end();++it)if(it->used<oldest->used)oldest=it;
            close_handle(oldest->handle);open_.erase(oldest);
        }
        o.used=++clock_;open_.push_back(std::move(o));
        return &open_.back();
    }
public:
    explicit Assets(std::filesystem::path package):root_(package.empty()?std::filesystem::path():std::move(package)/"assets") {}
    Assets(const Assets&)=delete;
    Assets& operator=(const Assets&)=delete;
    ~Assets() {for(auto& o:open_)close_handle(o.handle);}
    // "assets/<flat name>": bytes read from `offset`, 0 at the end (or past it), -1 on failure
    int32_t read(const std::string& path,uint32_t offset,void* buffer,uint32_t size) {
        std::lock_guard lock(mutex_);
        constexpr std::string_view kFolder="assets/";
        if(!path.starts_with(kFolder))return -1;
        const std::string name=path.substr(kFolder.size());
        if(!readable_asset_name(name)||size>kAssetReadMax||(!buffer&&size))return -1;
        Open* o=nullptr;
        try {o=find_or_open(name);}catch(const std::exception&){return -1;}
        if(!o)return -1;
        if(offset>=o->size||!size)return 0;
        const uint32_t want=uint32_t(std::min<uint64_t>(size,o->size-offset));
        uint32_t done=0;
        while(done<want) {
#ifdef _WIN32
            OVERLAPPED at{};const uint64_t pos=uint64_t(offset)+done;at.Offset=DWORD(pos);at.OffsetHigh=DWORD(pos>>32);
            DWORD n=0;
            if(!ReadFile(o->handle,static_cast<char*>(buffer)+done,want-done,&n,&at))return -1;
#else
            ssize_t n=pread(o->handle,static_cast<char*>(buffer)+done,want-done,off_t(uint64_t(offset)+done));
            if(n<0&&errno==EINTR)continue;
            if(n<0)return -1;
#endif
            if(!n)break;
            done+=uint32_t(n);
        }
        return int32_t(done);
    }
    size_t open_files() {std::lock_guard lock(mutex_);return open_.size();}
};
} // namespace guestmods
