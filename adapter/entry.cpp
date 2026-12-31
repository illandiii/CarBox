// Local, offline Vodka native mod. Stock runner and two pinned mod libraries.
// The runner loads this DLL from its own Mods folder before title launch. It is there once for
// every mod of the family (CarBox and each car), under the name of the mod. See switched.hpp.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#include <bcrypt.h>
#include <compressapi.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>
#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "cabinet.lib")
#pragma comment(lib, "user32.lib")

namespace fs = std::filesystem;
// `owner`: 0 for the shared folder, else the mod with that number in kMods, counted from 1.
struct FileSpec { int owner; const wchar_t* name; uint64_t size; const char* sha; };
struct ModSpec { const wchar_t* name; int table; };   // DLL and folder, how many cars it adds to the table
struct TableSpec { int number; const char* sha; };
struct LabelSpec { int owner; const char* lines; };
struct Runner { const char* sha; const char* name; };
// What a livery changes is in parts: the paint, the glass, the finish. Each has its pictures,
// all of one size. A model holds one picture of a part in a block, and fixed data in between.
struct PictureSpec { const wchar_t* file; const char* sha; };
struct PartSpec { uint64_t size; int first; int count; };
struct LookSpec { const char* name; int picture[3]; };
struct BlockSpec { const wchar_t* model; uint64_t at; int part; };
struct BetweenSpec { const wchar_t* model; uint64_t at; uint64_t length; const char* sha; };
#include "verified_assets.h"
#include "catalog_provider.hpp"
#include "pause.hpp"
#include "room.hpp"

namespace {
using Clock=std::chrono::steady_clock;
int64_t elapsed(Clock::time_point start) {
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-start).count();
}

struct Provider {
    BCRYPT_ALG_HANDLE alg{};
    BCRYPT_HASH_HANDLE hash{};
    ~Provider() {
        if (hash) BCryptDestroyHash(hash);
        if (alg) BCryptCloseAlgorithmProvider(alg,0);
    }
};

bool regular(const fs::path& path) {
    auto attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES &&
        !(attributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY));
}

bool begun(Provider& ctx) {
    return BCryptOpenAlgorithmProvider(&ctx.alg,BCRYPT_SHA256_ALGORITHM,nullptr,0)>=0 &&
        BCryptCreateHash(ctx.alg,&ctx.hash,nullptr,0,nullptr,0,0)>=0;
}
std::string finished(Provider& ctx) {
    std::array<unsigned char,32> data{};
    if (BCryptFinishHash(ctx.hash,data.data(),static_cast<ULONG>(data.size()),0)<0) return {};
    constexpr char alphabet[]="0123456789abcdef";
    std::string text;
    for (const auto byte:data) { text+=alphabet[byte>>4]; text+=alphabet[byte&15]; }
    return text;
}

// SHA-256 of a part of a file, or nothing if it cannot be read.
std::string hashed(const fs::path& path, uint64_t at, uint64_t bytes) {
    if (!regular(path)) return {};
    std::ifstream input(path,std::ios::binary);
    if (!input || !input.seekg(static_cast<std::streamoff>(at))) return {};
    Provider ctx;
    if (!begun(ctx)) return {};
    std::vector<unsigned char> chunk(static_cast<size_t>(std::min<uint64_t>(bytes,256*1024)));
    while (bytes) {
        auto n=static_cast<ULONG>(std::min<uint64_t>(chunk.size(),bytes));
        if (!input.read(reinterpret_cast<char*>(chunk.data()),n) ||
            BCryptHashData(ctx.hash,chunk.data(),n,0)<0) return {};
        bytes-=n;
    }
    return finished(ctx);
}

// A picture from its packed file (cadvsr23/liveries/pack.py), or nothing unless it is, byte
// for byte, the one this build was made with.
std::vector<char> unpacked(const fs::path& path,uint64_t size,const char* sha) {
    if (!regular(path) || fs::file_size(path)>2*size+65536) return {};
    std::vector<char> packed(static_cast<size_t>(fs::file_size(path))),out(static_cast<size_t>(size));
    if (std::ifstream input(path,std::ios::binary);!input.read(packed.data(),static_cast<std::streamsize>(packed.size()))) return {};
    DECOMPRESSOR_HANDLE tool{};
    SIZE_T done=0;
    if (!CreateDecompressor(COMPRESS_ALGORITHM_XPRESS_HUFF,nullptr,&tool)) return {};
    const bool good=Decompress(tool,packed.data(),packed.size(),out.data(),out.size(),&done) && done==out.size();
    CloseDecompressor(tool);
    Provider ctx;
    if (!good || !begun(ctx) || BCryptHashData(ctx.hash,reinterpret_cast<PUCHAR>(out.data()),static_cast<ULONG>(out.size()),0)<0 ||
        finished(ctx)!=sha) return {};
    return out;
}

bool match(const fs::path& path, const char* expected, uint64_t at, uint64_t bytes) {
    return hashed(path,at,bytes)==expected;
}

// Any of the pinned pictures of that part is fine there, and nothing else.
bool matchPart(const fs::path& path, uint64_t at, int part) {
    const auto& p=kParts[part];
    const auto found=hashed(path,at,p.size);
    return std::any_of(kPictures+p.first,kPictures+p.first+p.count,[&](const PictureSpec& own) {return found==own.sha;});
}

#include "switched.hpp"

struct FileCheck {
    fs::path path;
    const char* sha; // null: one of the pictures of `part`
    uint64_t offset;
    uint64_t length;
    int part=-1;
    bool passed=false;
};
bool matchJob(const FileCheck& job) {
    return job.sha ? match(job.path,job.sha,job.offset,job.length) : matchPart(job.path,job.offset,job.part);
}

// A model that can wear a livery, piece by piece. Nothing for any other file.
std::vector<FileCheck> pieces(const wchar_t* name,const fs::path& path) {
    std::vector<FileCheck> all;
    for (const auto& b:kBlocks) if (wcscmp(b.model,name)==0) all.push_back({path,nullptr,b.at,kParts[b.part].size,b.part});
    for (const auto& b:kBetween) if (wcscmp(b.model,name)==0) all.push_back({path,b.sha,b.at,b.length});
    return all;
}

// Each worker checks one independent file at a time using its original SHA-256.
// The provider cannot start until every worker has joined and every hash matches.
bool checkFiles(std::vector<FileCheck>& jobs, std::ostream& log) {
    std::stable_sort(jobs.begin(),jobs.end(),[](const FileCheck& a,const FileCheck& b) {
        return a.length>b.length;
    });
    std::atomic<size_t> next{0};
    auto work=[&]() noexcept {
        while (true) {
            const auto idx=next.fetch_add(1,std::memory_order_relaxed);
            if (idx>=jobs.size()) break;
            auto& job=jobs[idx];
            try { job.passed=matchJob(job); }
            catch (...) { job.passed=false; }
        }
    };
    {
        std::vector<std::jthread> pool;
        const auto count=std::clamp(std::thread::hardware_concurrency(),1u,6u);
        for (unsigned i=1;i<count;++i) {
            try { pool.emplace_back(work); }
            catch (...) { break; }
        }
        work();
    }
    for (const auto& job:jobs) {
        if (!job.passed) {
            log<<"Startup hash mismatch: "<<job.path.filename().string()<<"\n";
            return false;
        }
    }
    return true;
}

bool contents(const fs::path& folder, std::set<std::wstring> expected) {
    if (!fs::is_directory(folder) || (GetFileAttributesW(folder.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT))
        return false;
    for (const auto& entry : fs::directory_iterator(folder)) {
        if (!regular(entry.path()) || expected.erase(entry.path().filename().wstring())!=1) return false;
    }
    return expected.empty();
}

// Every file below the folder is one of the pinned ones, and nothing leads out of it.
bool listed(const fs::path& folder,const std::set<fs::path>& expected) {
    if (!fs::is_directory(folder) || (GetFileAttributesW(folder.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT))
        return false;
    for (const auto& item:fs::recursive_directory_iterator(folder))
        if ((GetFileAttributesW(item.path().c_str()) & FILE_ATTRIBUTE_REPARSE_POINT) ||
            (!item.is_directory() && !expected.count(item.path().lexically_normal()))) return false;
    return true;
}

// The game image is mapped about half a second after the mods. The catalog has to be in
// place before that, so 150 MB of unchanged data must not be read again at every start.
// Libraries, scripts and profiles are always hashed. The large pieces are skipped only
// while size, write time, file number and expected hash all equal the last full check.
// The livery inside a model is read every time, the liveries it can be replaced with are not.
constexpr uint64_t kLarge=8*1024*1024;
bool heavy(const FileCheck& job) {
    return job.sha && (job.length>=kLarge || job.path.extension()==L".pack");
}
constexpr wchar_t kSeen[]=L"verified.log";
const std::string kFromTable=" "+std::to_string(kTableOffset)+" "+std::to_string(kTableLength)+" ";

std::string identity(const FileCheck& job) {
    HANDLE file=CreateFileW(job.path.c_str(),FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if (file==INVALID_HANDLE_VALUE) return {};
    BY_HANDLE_FILE_INFORMATION info{};
    const bool ok=GetFileInformationByHandle(file,&info)!=0;
    CloseHandle(file);
    if (!ok) return {};
    std::ostringstream row;
    row<<job.sha<<' '<<job.offset<<' '<<job.length<<' '<<info.dwVolumeSerialNumber<<' '
       <<info.nFileIndexHigh<<' '<<info.nFileIndexLow<<' '<<info.nFileSizeHigh<<' '<<info.nFileSizeLow<<' '
       <<info.ftLastWriteTime.dwHighDateTime<<' '<<info.ftLastWriteTime.dwLowDateTime<<'\n';
    return row.str();
}

// One line per large piece, or nothing if any of them cannot be identified.
std::vector<std::string> identities(const std::vector<FileCheck>& jobs) {
    std::vector<std::string> rows;
    for (const auto& job:jobs) {
        if (!heavy(job)) continue;
        rows.push_back(identity(job));
        if (rows.back().empty()) return {};
    }
    return rows;
}

// The record of all full checks so far, also those of mods that are off now. What a line is
// about, hash and place, comes first in it, then the file it was seen in.
std::string subject(const std::string& row) {
    size_t at=0;
    for (int i=0;i<3 && at!=std::string::npos;++i) at=row.find(' ',at+(i>0));
    return row.substr(0,at);
}
std::map<std::string,std::string> remembered(const fs::path& root) {
    std::map<std::string,std::string> rows;
    const auto path=root/kSeen;
    if (!regular(path) || fs::file_size(path)>262144) return rows;
    std::ifstream input(path,std::ios::binary);
    for (std::string row;std::getline(input,row);) rows[subject(row)]=row+'\n';
    return rows;
}

// A table that was only just written is left out: it may not be on the disk yet.
bool remember(const fs::path& root,const std::vector<std::string>& now,bool fresh) {
    const auto path=root/kSeen;
    if (now.empty() || (fs::exists(path) && !regular(path))) return false;
    auto rows=remembered(root);
    for (const auto& row:now)
        if (!fresh || row.find(kFromTable)==std::string::npos) rows[subject(row)]=row;
    std::ofstream output(path,std::ios::binary | std::ios::trunc);
    for (const auto& [what,row]:rows) output<<row;
    output<<std::flush;
    return static_cast<bool>(output);
}

// Name of the tested Vodka build this file is, or null for any other version.
// The answer is only written down. A Vodka update must not switch the mod off:
// the provider and VISE recognize the game itself and never the runner.
const char* runner(const fs::path& exe) {
    for (const auto& build:kRunners)
        if (match(exe,build.sha,0,fs::file_size(exe))) return build.name;
    return nullptr;
}

void describe(const fs::path& exe,std::ostream& log) {
    if (const char* version=runner(exe)) {
        log<<"Vodka "<<version<<", tested with this release.\n";
    } else {
        log<<"New Vodka version, not tested with this release. Starting anyway.\n";
    }
}

// The game's own build stamp and image size, the pair VISE matches its profile on.
bool stamped(const unsigned char* data,size_t size) {
    IMAGE_DOS_HEADER dos{};
    IMAGE_NT_HEADERS64 nt{};
    if (size<sizeof(dos)) return false;
    std::memcpy(&dos,data,sizeof(dos));
    if (dos.e_magic!=IMAGE_DOS_SIGNATURE || dos.e_lfanew<0 ||
        static_cast<size_t>(dos.e_lfanew)+sizeof(nt)>size) return false;
    std::memcpy(&nt,data+dos.e_lfanew,sizeof(nt));
    return nt.Signature==IMAGE_NT_SIGNATURE && nt.FileHeader.TimeDateStamp==kGameStamp &&
        nt.OptionalHeader.SizeOfImage==kGameImageSize;
}

bool supportedGame(const fs::path& path) {
    if (!regular(path)) return false;
    std::array<char,4096> head{};
    std::ifstream input(path,std::ios::binary);
    return input.read(head.data(),head.size()) &&
        stamped(reinterpret_cast<const unsigned char*>(head.data()),head.size());
}

// "seen" receives the record to store when large pieces were read and matched. Only the mods
// that are on count. Nothing of a mod that is off may be left in the shared folder.
bool check(const fs::path& exe,const Place& place,const Switched& set,bool full,std::ostream& log,
           std::vector<std::string>* seen=nullptr) {
    const auto& root=place.base;
    std::vector<FileCheck> jobs;
    if (_wcsicmp(exe.filename().c_str(),L"vodka.exe")!=0 || !regular(exe)) {
        log<<"Unsupported runner. These mods only start in Vodka.\n";
        return false;
    }
    if (full) describe(exe,log);
    const auto title=exe.parent_path().parent_path().parent_path().parent_path()/L"build";
    if (!supportedGame(title/L"game_scarlett_master.exe")) {
        log<<"The game is not build 1.0.2.1 any more. The mods have to be rebuilt for the new version.\n";
        return false;
    }
    const auto original=title/L"packs.rpf";
    const auto settings=title/L"data.rpf";
    if (set.table) {
        if (!regular(original) || fs::file_size(original)!=kOriginalArchiveSize ||
            (full && !match(original,kOriginalTableHash,kTableOffset,kTableLength))) {
            log<<"The original vehicle catalog changed. Rebuild the private mod against this install.\n";
            return false;
        }
        if (!regular(settings) || fs::file_size(settings)!=kOriginalDataSize ||
            (full && !match(settings,kOriginalHandlingHash,kHandlingOffset,kHandlingLength))) {
            log<<"The original handling data changed. Rebuild the private mod against this install.\n";
            return false;
        }
        if (!full) {
            jobs.push_back({original,kOriginalTableHash,kTableOffset,kTableLength});
            jobs.push_back({settings,kOriginalHandlingHash,kHandlingOffset,kHandlingLength});
        }
    }
    const auto catalog=root/L"catalog";
    const auto providerLog=catalog/L"vicerpf_mods.log";
    if (!plain(catalog) || fs::exists(catalog/L"loose") || fs::exists(root/L"mods"/L"g") ||
        (fs::exists(providerLog) && !regular(providerLog))) {
        log<<"Unexpected catalog directory or old VISE archive override.\n";
        return false;
    }
    for (const auto& p:fs::directory_iterator(catalog)) {
        const auto name=p.path().filename().wstring();
        if (name!=L"vicerpf_mods.dll" && name!=L"rpf" && name!=L"vicerpf_mods.log") {
            log<<"Unexpected catalog provider entry.\n";
            return false;
        }
    }
    std::set<fs::path> expected;
    for (const auto& file:kFiles) if (set.has(file)) expected.insert((root/file.name).lexically_normal());
    if (!fs::is_directory(root/"tables") || !regular(root/"tables"/L"23.bin") ||
        !regular(catalog/L"rpf"/L"packs.rpf") || !regular(catalog/L"rpf"/L"data.rpf")) {
        log<<"Local game files not generated yet. Run CarBox-Setup.exe first.\n";
        return false;
    }
    if (!contents(root/"plugins",{L"vise-luau.asi",L"vise-vfs.asi",L"cadillac-engine.asi",L"cadillac-engine.txt"}) ||
        !listed(root/"scripts",expected) || !listed(root/"packages",expected) || !listed(root/"tables",expected) ||
        !contents(root/"profiles",{L"1.0.2.1.json",L"natives.1.0.2.1.json"})) {
        log<<"Unexpected VISE plugin, profile, script or package set.\n";
        return false;
    }
    for (const auto& file:kFiles) {
        if (!set.has(file)) continue;
        const auto path=root/file.name;
        const std::wstring name=file.name;
        if (!regular(path) || fs::file_size(path)!=file.size) {
            if (name==L"catalog/rpf/packs.rpf" || name==L"catalog/rpf/data.rpf" || name.starts_with(L"tables/"))
                log<<"Local game files not generated yet ("<<fs::path(file.name).string()<<"). Run CarBox-Setup.exe first.\n";
            else
                log<<"Missing or truncated file: "<<fs::path(file.name).string()<<"\n";
            return false;
        }
        const bool table=name==L"catalog/rpf/packs.rpf",handling=name==L"catalog/rpf/data.rpf";
        // The other tables were never opened, and without a car nothing of the catalogue is.
        if (!full && (name.starts_with(L"tables/") || (!set.table && name.starts_with(L"catalog/")))) continue;
        const char* part=table ? tableHash(set.table ? set.table : kShippedTable) : handling ? kHandlingHash : file.sha;
        const uint64_t from=table ? kTableOffset : handling ? kHandlingOffset : 0;
        const uint64_t length=table ? kTableLength : handling ? kHandlingLength : file.size;
        bool good=true;
        if (const auto model=pieces(file.name,path);!model.empty()) {
            if (!full) jobs.insert(jobs.end(),model.begin(),model.end());
            else good=std::all_of(model.begin(),model.end(),matchJob);
        } else if (!full) {
            jobs.push_back({path,part,from,length});
        } else if (table) {
            // The large archive around the table, and any of the tables in it if no car is on.
            const auto rest=kTableOffset+kTableLength;
            good=(set.table ? match(path,part,from,length) :
                    std::any_of(std::begin(kTables),std::end(kTables),[&](const TableSpec& t) {return match(path,t.sha,from,length);})) &&
                match(path,kCatalogBefore,0,kTableOffset) && match(path,kCatalogAfter,rest,file.size-rest);
        } else {
            good=(!handling || match(path,part,from,length)) && match(path,file.sha,0,file.size);
        }
        if (!good) {
            log<<"Hash mismatch: "<<fs::path(file.name).string()<<"\n";
            return false;
        }
    }
    if (set.table && (!contents(catalog/L"rpf",{L"packs.rpf",L"data.rpf"}) ||
        fs::equivalent(catalog/L"rpf"/L"packs.rpf",original) ||
        fs::equivalent(catalog/L"rpf"/L"data.rpf",settings) ||
        fs::hard_link_count(catalog/L"rpf"/L"packs.rpf")!=1 ||
        fs::hard_link_count(catalog/L"rpf"/L"data.rpf")!=1)) {
        log<<"Only the two independent private archives and the streams of the cars are allowed.\n";
        return false;
    }
    if (!listed(root/"mods",expected)) {
        log<<"An unlisted override is present.\n";
        return false;
    }
    if (!full) {
        if (jobs.size()<expected.size()-std::size(kTables)-(set.table ? 0 : 3)) return false;
        // Taken before reading: a file replaced meanwhile will not match next time.
        const auto now=identities(jobs);
        const auto before=remembered(root);
        const auto all=jobs.size();
        std::erase_if(jobs,[&](const FileCheck& job) {
            if (!heavy(job)) return false;
            const auto row=identity(job);
            const auto old=before.find(subject(row));
            return !row.empty() && old!=before.end() && old->second==row;
        });
        const bool same=std::none_of(jobs.begin(),jobs.end(),heavy);
        if (!checkFiles(jobs,log)) return false;
        log<<(same ? "Large files unchanged since their last full check.\n" : "Large files read in full.\n");
        if (seen && !same) *seen=now;
        log<<"Checked "<<all<<" pieces.\n";
    }
    int cars=0;
    if (set.table) for (const auto& mod:kMods) cars+=mod.table!=0;
    log<<"Verified game build 1.0.2.1, vicerpf 0.2.4, VISE and "<<fs::path(set.names).string()<<": ";
    if (cars) log<<(full ? "both full private archives" : "the "+std::to_string(327+cars)+"-model vehicle table")<<".\n";
    else log<<"no car, so the game keeps its own vehicle table.\n";
    return true;
}

// Makes the shared folder match the switches. False: say why and do not start.
bool prepare(const Place& place,const Switched& set,bool& fresh,std::ostream& log) {
    const auto start=Clock::now();
    if (!arrange(place,set,log)) return false;
    log<<"Files in place after "<<elapsed(start)<<" ms.\n";
    if (!set.table) return true;
    const char* sha=tableHash(set.table);
    bool sure=false;
    if (sha) {
        const auto row=identity({place.base/L"catalog"/L"rpf"/L"packs.rpf",sha,kTableOffset,kTableLength});
        const auto before=remembered(place.base);
        const auto old=before.find(subject(row));
        sure=!row.empty() && old!=before.end() && old->second==row;
    }
    return put_table(place,set.table,sure,fresh,log);
}

// CarBox writes the last livery of each car into livery-swap.txt, one line "model look".
// Before the game reads the models, that livery goes into them, so that the car is never
// seen in another one. Without a line it is the first livery. A part that was only half
// written, by a power cut for instance, is put right here as well.
const LookSpec& chosen(const fs::path& root) {
    const auto path=root/L"livery-swap.txt";
    if (regular(path) && fs::file_size(path)<65536) {
        std::ifstream input(path);
        for (std::string model,look;input>>model>>look;)
            if (model==kDressedModel)
                for (const auto& known:kLooks) if (look==known.name) return known;
    }
    return kLooks[0];
}

int dress(const fs::path& root,std::ostream& log) {
    const auto& look=chosen(root);
    // All parts first. A livery is worn as a whole or not at all.
    std::array<std::vector<char>,kPartCount> wanted;
    for (int i=0;i<kPartCount;++i) {
        const auto& picture=kPictures[look.picture[i]];
        wanted[i]=unpacked(root/picture.file,kParts[i].size,picture.sha);
        if (wanted[i].empty()) {
            log<<"Livery: "<<fs::path(picture.file).string()<<" is missing or damaged.\n";
            return 0;
        }
    }
    int changed=0;
    std::vector<char> now;
    for (size_t first=0,next=0;first<std::size(kBlocks);first=next) {
        // The blocks of one model follow each other.
        while (next<std::size(kBlocks) && wcscmp(kBlocks[next].model,kBlocks[first].model)==0) ++next;
        const auto path=root/kBlocks[first].model;
        const auto& last=kBlocks[next-1];
        if (!regular(path) || fs::file_size(path)<last.at+kParts[last.part].size) continue;
        HANDLE file=CreateFileW(path.c_str(),GENERIC_READ | GENERIC_WRITE,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
                                FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        if (file==INVALID_HANDLE_VALUE) {
            log<<"Livery: "<<path.filename().string()<<" cannot be opened, error "<<GetLastError()<<".\n";
            continue;
        }
        FILETIME written{};
        bool touched=false,good=GetFileTime(file,nullptr,nullptr,&written)!=0;
        for (size_t i=first;i<next && good;++i) {
            const auto& own=wanted[kBlocks[i].part];
            LARGE_INTEGER at{};
            at.QuadPart=static_cast<LONGLONG>(kBlocks[i].at);
            const auto bytes=static_cast<DWORD>(own.size());
            DWORD done=0;
            now.resize(own.size());
            good=SetFilePointerEx(file,at,nullptr,FILE_BEGIN) && ReadFile(file,now.data(),bytes,&done,nullptr) && done==bytes;
            if (!good || std::memcmp(now.data(),own.data(),bytes)==0) continue;
            touched=true;
            good=SetFilePointerEx(file,at,nullptr,FILE_BEGIN) && WriteFile(file,own.data(),bytes,&done,nullptr) && done==bytes;
        }
        if (!good) log<<"Livery: "<<path.filename().string()<<" not written, error "<<GetLastError()<<".\n";
        // The rest of the file is as it was, and so is its record of the last full check.
        if (touched) SetFileTime(file,nullptr,nullptr,&written);
        changed+=touched && good;
        CloseHandle(file);
    }
    log<<"Livery "<<look.name<<(changed ? " put into " : ", nothing to change in ")<<(changed ? changed : kModelCount)<<" models.\n";
    return changed;
}

#ifndef CADILLAC_CHECK
// No C++ objects here: another thread may unload a module while it is being read.
bool stampedModule(HMODULE module) noexcept {
    MODULEINFO info{};
    if (!GetModuleInformation(GetCurrentProcess(),module,&info,sizeof(info)) ||
        info.SizeOfImage!=kGameImageSize) return false;
    __try { return stamped(static_cast<const unsigned char*>(info.lpBaseOfDll),4096); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// Vodka chooses the file name of the loaded game, so look at the image instead.
HMODULE gameModule() {
    std::vector<HMODULE> modules(1024);
    DWORD bytes=0;
    if (!EnumProcessModules(GetCurrentProcess(),modules.data(),
                            static_cast<DWORD>(modules.size()*sizeof(HMODULE)),&bytes)) return nullptr;
    modules.resize(std::min(modules.size(),static_cast<size_t>(bytes/sizeof(HMODULE))));
    const auto found=std::find_if(modules.begin(),modules.end(),stampedModule);
    return found==modules.end() ? nullptr : *found;
}
bool gameLoaded() { return gameModule()!=nullptr; }

// Places for the models of our cars, in a thread of its own (room.hpp). What it has to say is for the log.
constexpr uint32_t kOwnModels=327,kPlacesWanted=448;
static_assert(kOwnModels+kShippedTable<=kPlacesWanted,"more cars than the game is given places for");
std::string places() {
    const auto start=Clock::now();
    HMODULE module=nullptr;
    while (!(module=gameModule())) {
        if (elapsed(start)>180000) return "The game did not start. No places made for more cars.\n";
        Sleep(20);
    }
    int times=0;
    const auto is=room::raise(reinterpret_cast<const uint8_t*>(module),kPlacesWanted,180000,times);
    const auto after=" after "+std::to_string(elapsed(start))+" ms.\n";
    if (is==room::Is::made) return "Places for "+std::to_string(kPlacesWanted)+" vehicle models"+(times ? "" : ", by another mod")+after;
    if (is==room::Is::small) return "The game made its store for vehicle models before there were more places in it"+after;
    if (is==room::Is::other) return "The game's list of sizes looks different. Its number of vehicle models stays"+after;
    return "The game made no store for vehicle models"+after;
}

// The mods are off for this session. Say so, they would otherwise just not be there.
void refuse(std::ostream& log,const std::string& names,const std::string& reason) {
    log<<std::flush;
    const auto text="Not loaded this time: "+names+".\nThe game still runs normally.\n\n"+
        reason+"\n\nDetails: mods\\VehicleAddons\\startup.log";
    MessageBoxA(nullptr,text.c_str(),"CarBox",
                MB_OK | MB_ICONWARNING | MB_TOPMOST | MB_SETFOREGROUND);
}

// True for the first of our DLLs in this process. The others have nothing left to do.
bool first() {
    static HANDLE mine=nullptr;  // kept until the process ends
    mine=CreateMutexW(nullptr,FALSE,(L"Local\\VehicleAddons-"+std::to_wstring(GetCurrentProcessId())).c_str());
    return mine && GetLastError()!=ERROR_ALREADY_EXISTS;
}

DWORD WINAPI begin(void*) {
    try {
        const auto start=Clock::now();
        wchar_t buf[4096]{};
        auto n=GetModuleFileNameW(nullptr,buf,static_cast<DWORD>(std::size(buf)));
        if (!n || n>=std::size(buf)) return 0;
        const fs::path exe(std::wstring(buf,n));
        if (_wcsicmp(exe.filename().c_str(),L"vodka.exe")!=0 || !first()) return 0;
        const Place place{exe.parent_path()/L"mods",exe.parent_path()/L"mods"/L"VehicleAddons"};
        const auto& root=place.base;
        const auto set=switches(place);
        const auto names=fs::path(set.names).string();
        if (!plain(root)) {
            std::ostringstream nowhere;
            refuse(nowhere,names,"The shared folder mods\\VehicleAddons is missing.");
            return 0;
        }
        auto path=root/L"startup.log";
        if (fs::exists(path) && !regular(path)) return 0;
        std::ofstream log(path,std::ios::trunc);
        if (!log) return 0;
        log<<"CarBox and its cars | story mode | 1.0.2.1 | release "<<kRelease<<" | adapter 6\n"
           <<"PID "<<GetCurrentProcessId()<<"\n"
           <<"On: "<<(names.empty() ? "nothing" : names)<<"\n"<<std::flush;
        if (!set.missing.empty()) log<<"On, but without its folder: "<<set.missing<<"\n"<<std::flush;
        if (!set.any()) {
            if (!set.missing.empty()) refuse(log,set.missing,"The folder of the same name is missing in mods.");
            return 0;
        }
        if (fs::exists(place.mods/L"CadillacVSR.dll")) {
            log<<"The Cadillac of 2.6.0 or older is still installed. Two copies cannot run.\n";
            refuse(log,names,"The old CadillacVSR.dll is still in the mods folder.");
            return 0;
        }
        std::ostringstream notes;
        std::vector<std::string> seen;
        bool fresh=false,ready=prepare(place,set,fresh,notes);
        if (ready) {
            notes<<"Folder ready after "<<elapsed(start)<<" ms.\n";
            if (set.on[kDressedOwner]) dress(root,notes);
            ready=check(exe,place,set,false,notes,&seen);
        }
        auto said=notes.str();
        log<<said<<std::flush;
        if (!ready) {
            while (!said.empty() && said.back()=='\n') said.pop_back();
            refuse(log,names,said.substr(said.rfind('\n')+1));
            return 0;
        }
        if (GetModuleHandleW(L"vise_core.dll") || fs::exists(exe.parent_path()/L"vise_core.dll")) {
            log<<"Another VISE installation is present. Refusing to start two cores.\n";
            refuse(log,names,"Another copy of VISE is installed next to Vodka. Only one can run.");
            return 0;
        }
        if (set.table) for (const auto* name:{L"vicerpf_mods.dll",L"s21carloader.dll",L"or_loader.dll"}) {
            if (fs::exists(place.mods/name) || fs::exists(exe.parent_path()/name)) {
                log<<"Conflicting archive provider installed. Skipping startup.\n";
                refuse(log,names,"Another mod that replaces the game archives is installed.");
                return 0;
            }
        }
        log<<"Preflight elapsed "<<elapsed(start)<<" ms.\n"<<std::flush;
        // Also after a late start, so that the next one is quick.
        if (!seen.empty() && gameLoaded()) remember(root,seen,fresh);
        if (gameLoaded()) {
            log<<"Startup window already closed. No catalog or script loaded.\n";
            refuse(log,names,"The game started before the mods were ready. Restarting the game usually helps.");
            return 0;
        }
        if (set.table) {
            if (!load_verified_catalog_provider(root/L"catalog",log)) {
                refuse(log,names,"The private vehicle catalog could not start.");
                return 0;
            }
            log<<"Catalog provider ready after "<<elapsed(start)<<" ms.\n"<<std::flush;
        }
        // Optional per-process VISE label dictionary. Do not replace another mod's labels.
        if (!GetEnvironmentVariableW(L"VISE_VEHICLE_LABELS",nullptr,0) &&
            GetLastError()==ERROR_ENVVAR_NOT_FOUND && regular(root/L"vehicles.lang")) {
            if (!SetEnvironmentVariableW(L"VISE_VEHICLE_LABELS",(root/L"vehicles.lang").c_str()))
                log<<"Label dictionary unavailable.\n";
        }
        std::string made;
        std::thread maker;
        if (set.table) maker=std::thread([&made] { try { made=places(); } catch (...) {} });
        // Whatever ends this function, the thread is waited for: it writes into a word of ours.
        struct Wait { std::thread& thread; ~Wait() { if (thread.joinable()) thread.join(); } } wait{maker};
        log<<"Starting the local VISE runtime.\n"<<std::flush;
        HMODULE library=LoadLibraryExW((root/L"vise_core.dll").c_str(),nullptr,
                          LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!library) {
            log<<"VISE load error "<<GetLastError()<<"\n";
            refuse(log,names,"The VISE script runtime could not be loaded.");
            return 0;
        }
        // A thread that ends while VISE puts in its hooks must not cost one of them.
        const int led=pause::guard(library);
        const bool told=pause::watch();
        log<<"Hooks guarded, core "<<led<<" of 2 calls, streaming "<<(told?"watched":"not watched")<<".\n";
        // VISE owns its runtime worker and remains resident until the runner closes.
        using Bootstrap=int(__cdecl*)(const wchar_t*);
        auto bootstrap=reinterpret_cast<Bootstrap>(GetProcAddress(library,"vise_core_bootstrap"));
        if (bootstrap && bootstrap(root.c_str())==1)
            log<<"VISE accepted bootstrap. Check vise.log for vehicle registration.\n"<<std::flush;
        else {
            log<<"VISE bootstrap unavailable or declined.\n";
            refuse(log,names,"The VISE script runtime did not start.");
        }
        // Not needed for the start itself, so it must not delay it.
        if (!seen.empty() && !remember(root,seen,fresh)) log<<"Could not store the file record.\n";
        describe(exe,log);
        log<<std::flush;
        if (maker.joinable()) maker.join();
        log<<made<<std::flush;
        if (!set.missing.empty()) refuse(log,set.missing,"The folder of the same name is missing in mods.");
    } catch (...) {
        // No exception may propagate into Vodka.
    }
    return 0;
}
#endif
}

#ifdef CADILLAC_CHECK
#include <iostream>
// verify.exe <vodka.exe> <mods folder> [--startup | --prepare]
int wmain(int argc,wchar_t** argv) {
    // Alone it reads everything and changes nothing. --startup does what is done with the game,
    // switches included, --prepare also stores the file record.
    const bool keep=argc==4 && wcscmp(argv[3],L"--prepare")==0;
    const bool fast=keep || (argc==4 && wcscmp(argv[3],L"--startup")==0);
    if (argc!=3 && !fast) return 2;
    const auto start=Clock::now();
    try {
        const Place place{argv[2],fs::path(argv[2])/L"VehicleAddons"};
        const auto set=switches(place);
        std::cout<<"On: "<<fs::path(set.names).string()<<"\n";
        if (!set.missing.empty()) std::cout<<"On, but without its folder: "<<set.missing<<"\n";
        std::vector<std::string> seen;
        bool fresh=false;
        if (fast) {
            if (!prepare(place,set,fresh,std::cout)) return 1;
            std::cout<<"Folder ready after "<<elapsed(start)<<" ms.\n";
            if (set.on[kDressedOwner]) dress(place.base,std::cout);
            std::cout<<"Dressed after "<<elapsed(start)<<" ms.\n";
        }
        if (!check(argv[1],place,set,!fast,std::cout,&seen)) return 1;
        if (keep && !seen.empty() && !remember(place.base,seen,fresh)) return 1;
        std::cout<<"Preflight elapsed "<<elapsed(start)<<" ms.\n";
        return 0;
    }
    catch (const std::exception& e) {std::cerr<<e.what()<<"\n";return 1;}
}
#else
BOOL WINAPI DllMain(HINSTANCE,DWORD reason,LPVOID) {
    if (reason==DLL_PROCESS_ATTACH) {
        // The SDK must initialize outside the loader lock. Never wait here.
        HANDLE worker=CreateThread(nullptr,0,begin,nullptr,0,nullptr);
        if (worker) CloseHandle(worker);
    }
    return TRUE;
}
#endif
