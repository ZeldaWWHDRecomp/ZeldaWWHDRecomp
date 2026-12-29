// wwhd_asset_read (mods/guest_assets.h): a mod's own package assets/, read-only, in parts
#include "mods/guest_assets.h"
#include <cassert>
#include <fstream>
#include <iostream>
#include <vector>
namespace fs=std::filesystem;
static void file(const fs::path& p,const std::vector<char>& data) {
    fs::create_directories(p.parent_path());
    std::ofstream(p,std::ios::binary).write(data.data(),std::streamsize(data.size()));
}
int main(int argc,char** argv) {
    fs::path work=argc>1?argv[1]:"build/sdk2-tests/guest-assets-work";
    std::error_code cleanup;  // (never throws: a leftover folder is not a failure)
    fs::remove_all(work,cleanup);fs::create_directories(work);
    std::vector<char> music(3000);
    for(size_t i=0;i<music.size();i++)music[i]=char(i*7+1);
    file(work/"first"/"assets"/"theme.rmc",music);
    file(work/"first"/"assets"/"notes.txt",{'n'});
    file(work/"first"/"assets"/"UPPER.RMC",{'u'});
    file(work/"first"/"manifest.json",{'{','}'});
    file(work/"second"/"assets"/"other.rmc",{'o','t','h'});
    std::vector<char> big(1024*1024+16,'b');
    file(work/"first"/"assets"/"big.rmc",big);
    {  // (the Assets, and the files they keep open, end before the folder is removed: Windows refuses open files)
    guestmods::Assets a(work/"first"),b(work/"second");
    std::vector<char> out(1024*1024+16);

    // reads at offsets; the end; past the end
    assert(a.read("assets/theme.rmc",0,out.data(),100)==100&&std::equal(out.begin(),out.begin()+100,music.begin()));
    assert(a.read("assets/theme.rmc",1234,out.data(),500)==500&&std::equal(out.begin(),out.begin()+500,music.begin()+1234));
    assert(a.read("assets/theme.rmc",2900,out.data(),500)==100&&std::equal(out.begin(),out.begin()+100,music.begin()+2900));
    assert(a.read("assets/theme.rmc",3000,out.data(),500)==0);
    assert(a.read("assets/theme.rmc",0xFFFFFFFFu,out.data(),500)==0);
    assert(a.read("assets/theme.rmc",0,out.data(),0)==0);
    assert(a.read("assets/UPPER.RMC",0,out.data(),8)==1);  // the type in any case

    // at most 1 MiB per call
    assert(a.read("assets/big.rmc",0,out.data(),1024*1024)==1024*1024);
    assert(a.read("assets/big.rmc",0,out.data(),1024*1024+1)==-1);
    assert(a.read("assets/big.rmc",1024*1024,out.data(),64)==16);

    // only assets/<flat name> of a readable type
    const std::string absolute=(work/"first"/"assets"/"theme.rmc").string();
    for(const char* path:{"theme.rmc","assets/../assets/theme.rmc","assets/./theme.rmc","assets//theme.rmc","/assets/theme.rmc",
                          "assets\\theme.rmc","assets/sub/x.rmc","assets/..","assets/","assets/.rmc","assets/theme.rmc.",
                          "assets/notes.txt","assets/theme","manifest.json","assets/../manifest.json","assets/CON.rmc",
                          "assets/theme.rmc:stream",absolute.c_str()})
        assert(a.read(path,0,out.data(),8)==-1);
    // another mod's asset: not in this package
    assert(a.read("assets/other.rmc",0,out.data(),8)==-1);
    assert(b.read("assets/other.rmc",0,out.data(),8)==3);
    assert(b.read("assets/theme.rmc",0,out.data(),8)==-1);
    // a bad buffer
    assert(a.read("assets/theme.rmc",0,nullptr,8)==-1);
    assert(!guestmods::guest_buffer_ok(0,8)&&guestmods::guest_buffer_ok(0,0)&&guestmods::guest_buffer_ok(0xFFFFFF00u,0x100)&&
           !guestmods::guest_buffer_ok(0xFFFFFF00u,0x101)&&guestmods::guest_buffer_ok(0x10000000u,1024*1024));

    // links: a file link, and a linked assets/ folder
    std::error_code error;
    fs::create_symlink(fs::absolute(work/"second"/"assets"/"other.rmc"),work/"first"/"assets"/"link.rmc",error);
    if(!error)assert(a.read("assets/link.rmc",0,out.data(),8)==-1);
    fs::create_directories(work/"third");
    fs::create_directory_symlink(fs::absolute(work/"second"/"assets"),work/"third"/"assets",error);
    if(!error){guestmods::Assets c(work/"third");assert(c.read("assets/other.rmc",0,out.data(),8)==-1);}
    fs::create_hard_link(work/"second"/"assets"/"other.rmc",work/"first"/"assets"/"hard.rmc",error);
    if(!error)assert(a.read("assets/hard.rmc",0,out.data(),8)==-1);
    // no package: nothing to read
    {guestmods::Assets none{fs::path()};assert(none.read("assets/theme.rmc",0,out.data(),8)==-1);}

    // a few files stay open: a stream's reads reuse its file, the least recently read closes first
    for(int i=0;i<1000;i++)assert(a.read("assets/theme.rmc",uint32_t(i),out.data(),16)==16);
    assert(a.open_files()<=4);
    for(const char* n:{"a","b","c","d","e"})file(work/"first"/"assets"/(std::string(n)+".rmc"),{'x'});
    for(const char* n:{"a","b","c","d","e"})assert(a.read(std::string("assets/")+n+".rmc",0,out.data(),8)==1);
    assert(a.open_files()==4);
    assert(a.read("assets/theme.rmc",0,out.data(),8)==8);  // (closed as the least recent: opened again)
    }

    fs::remove_all(work,cleanup);
    std::cout<<"guest assets: offsets, end, 1 MiB cap, path escapes, other packages, links, open files passed\n";
}
