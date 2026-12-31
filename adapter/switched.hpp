#pragma once
// Which mods are switched on, and the runtime folder made of them.
//
// Every car and the CarBox app is a mod of its own: a DLL that Vodka lists with a switch, and a
// folder of the same name beside it. All these DLLs are the same file. Only one VISE and one
// vehicle table can run in a game, so the first DLL that is loaded starts them for everyone, from
// the shared folder mods\VehicleAddons. Before that it makes this folder match the switches:
//   packages, scripts, mods\stream   hard links to the files of the mods that are on
//   catalog\rpf\packs.rpf            the vehicle table, with a record of every car of this release
//   vehicles.lang                    their names
// A mod that is off has no file in there. Its record in the table has no model behind it then:
// the game takes such a car as not valid, and nothing asks for it. There used to be one table for
// every choice of cars. That is twice as many with each new car, and nine megabytes each.

struct Place { fs::path mods, base; };

struct Switched {
    std::array<bool,std::size(kMods)+1> on{};  // by owner, 0 is the shared folder itself
    int cars=0;                                 // how many of them are cars
    int table=0;                                // 0: no car is on, the game keeps its own
    std::wstring names;
    std::string missing;                        // on, but without its folder
    bool any() const { return std::any_of(on.begin()+1,on.end(),[](bool b) {return b;}); }
    bool has(const FileSpec& file) const { return on[file.owner]; }
};

bool plain(const fs::path& folder) {
    const auto attributes=GetFileAttributesW(folder.c_str());
    return attributes!=INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) &&
        !(attributes & FILE_ATTRIBUTE_REPARSE_POINT);
}

// Vodka switches a mod off by giving its DLL another ending.
Switched switches(const Place& place) {
    Switched set;
    set.on[0]=true;
    for (size_t i=0;i<std::size(kMods);++i) {
        const std::wstring name=kMods[i].name;
        if (!regular(place.mods/(name+L".dll"))) continue;
        if (!plain(place.mods/name)) {
            set.missing+=(set.missing.empty() ? "" : ", ")+fs::path(name).string();
            continue;
        }
        set.on[i+1]=true;
        set.cars+=kMods[i].table;
        if (set.cars) set.table=kShippedTable;
        set.names+=(set.names.empty() ? L"" : L", ")+name;
    }
    return set;
}

struct Identity { DWORD volume=0,high=0,low=0,links=0; uint64_t size=0,written=0; bool ok=false; };
Identity known(const fs::path& path) {
    Identity id;
    HANDLE file=CreateFileW(path.c_str(),FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if (file==INVALID_HANDLE_VALUE) return id;
    BY_HANDLE_FILE_INFORMATION info{};
    id.ok=GetFileInformationByHandle(file,&info)!=0 &&
        !(info.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY));
    CloseHandle(file);
    id.volume=info.dwVolumeSerialNumber;
    id.high=info.nFileIndexHigh;
    id.low=info.nFileIndexLow;
    id.links=info.nNumberOfLinks;
    id.size=(static_cast<uint64_t>(info.nFileSizeHigh)<<32) | info.nFileSizeLow;
    id.written=(static_cast<uint64_t>(info.ftLastWriteTime.dwHighDateTime)<<32) | info.ftLastWriteTime.dwLowDateTime;
    return id;
}

// The same file, or a copy of it where links are not possible. What is in it is checked later.
bool stands(const Identity& own,const Identity& there) {
    if (!own.ok || !there.ok || own.size!=there.size) return false;
    return (own.volume==there.volume && own.high==there.high && own.low==there.low) ||
        (there.links==1 && own.written==there.written);
}

// The same small work on every row, by a few workers that have all ended when it returns.
template<class Row,class Work> void together(std::vector<Row>& rows,Work work) {
    std::atomic<size_t> next{0};
    std::atomic<bool> failed{false};
    auto worker=[&]() noexcept {
        for (size_t i;(i=next.fetch_add(1,std::memory_order_relaxed))<rows.size();)
            try { work(rows[i]); }
            catch (...) { failed=true; }
    };
    {
        std::vector<std::jthread> pool;
        const auto count=rows.size()<16 ? 1u : std::clamp(std::thread::hardware_concurrency(),1u,8u);
        for (unsigned i=1;i<count;++i) {
            try { pool.emplace_back(worker); }
            catch (...) { break; }
        }
        worker();
    }
    if (failed) throw std::runtime_error("a file could not be looked at");
}

// Most files of a mod lie in one folder that only it has, packages/<name>. Such a folder goes out and comes back as a
// whole: one step instead of thirty. Anything that hinders it is left to the way file by file, which follows and which
// also looks at every file that came back. Returns the number of files that went out, and that came in.
std::pair<int,int> shelve(const Place& place,const Switched& set) {
    struct House { int owner=0,files=0; bool shared=false; };
    std::map<std::wstring,House> houses;
    const std::wstring packages=L"packages/";
    for (const auto& file:kFiles) {
        const std::wstring name=file.name;
        if (name.rfind(packages,0)!=0) continue;
        auto& house=houses[name.substr(packages.size(),name.find(L'/',packages.size())-packages.size())];
        house.shared|=house.files && house.owner!=static_cast<int>(file.owner);
        house.owner=static_cast<int>(file.owner);
        ++house.files;
    }
    std::pair<int,int> moved{0,0};
    std::error_code ignored;
    for (const auto& [name,house]:houses) {
        if (!house.owner || house.shared) continue;
        const auto here=place.base/L"packages"/name,away=place.base/L"parked"/name;
        const bool in=set.on[static_cast<size_t>(house.owner)];
        const auto& from=in ? away : here;
        const auto& to=in ? here : away;
        if (!plain(from) || fs::exists(fs::symlink_status(to,ignored))) continue;
        fs::create_directory(to.parent_path(),ignored);
        if (plain(to.parent_path()) && MoveFileExW(from.c_str(),to.c_str(),0)) (in ? moved.second : moved.first)+=house.files;
    }
    return moved;
}

// Takes out what belongs to a mod that is off. A file this release does not know stays where
// it is, and the check that follows refuses it.
bool arrange(const Place& place,const Switched& set,std::ostream& log) {
    std::vector<fs::path> gone;
    std::set<fs::path> folders;
    for (const auto* name:{L"packages",L"scripts",L"mods",L"mods/stream"}) {
        const auto folder=place.base/name;
        if (!fs::exists(folder)) fs::create_directory(folder);
        if (!plain(folder)) {
            log<<"Unexpected folder: "<<fs::path(name).string()<<"\n";
            return false;
        }
    }
    const auto moved=shelve(place,set);
    // Only where a mod that is off has something: to read all folders anew after such a move takes longer than the move.
    std::map<fs::path,bool> stood;
    for (const auto& file:kFiles) {
        if (!file.owner || set.has(file)) continue;
        const auto path=place.base/file.name;
        const auto home=path.parent_path();
        const auto found=stood.try_emplace(home,false);
        if (found.second) found.first->second=plain(home);
        if (!found.first->second || GetFileAttributesW(path.c_str())==INVALID_FILE_ATTRIBUTES) continue;
        gone.push_back(path);
        for (auto up=home;up!=place.base && folders.insert(up).second;up=up.parent_path()) {}
    }
    std::error_code error;
    for (const auto& path:gone)
        if (!fs::remove(path,error)) {
            log<<"Could not take out "<<path.filename().string()<<", error "<<error.value()<<"\n";
            return false;
        }
    // The deepest ones first, and only if nothing is left in them. A path sorts before what lies in it.
    for (auto folder=folders.rbegin();folder!=folders.rend();++folder)
        if (*folder!=place.base/L"mods" && *folder!=place.base/L"mods"/L"stream" && *folder!=place.base/L"packages" && *folder!=place.base/L"scripts")
            RemoveDirectoryW(folder->c_str());
    // With every car on that is more than 800 files, and the game leaves about half a second for all of this:
    // looked at together, then put in together.
    struct Piece { const FileSpec* file; fs::path from,to; bool missing=false,wanted=false,copied=false; DWORD error=0; };
    std::vector<Piece> all;
    for (const auto& file:kFiles) {
        if (!file.owner || !set.has(file)) continue;
        const std::wstring wname(file.name);
        auto from=place.mods/kMods[file.owner-1].name/file.name;
        if (wname.ends_with(L"_handlinginfo.zmt") && !regular(from))
            from=place.base/L"handling"/fs::path(wname).filename();
        all.push_back({&file,from,place.base/file.name});
    }
    together(all,[](Piece& piece) {
        const auto own=known(piece.from);
        piece.missing=!own.ok || own.size!=piece.file->size;
        piece.wanted=!piece.missing && !stands(own,known(piece.to));
    });
    std::set<fs::path> homes;
    for (const auto& piece:all) {
        if (piece.missing) {
            const std::wstring missName(piece.file->name);
            if (missName.ends_with(L"_handlinginfo.zmt"))
                log<<"Missing generated handling file ("<<fs::path(missName).filename().string()<<"). Run CarBox-Setup.exe first.\n";
            else
                log<<"Missing or truncated file: "<<fs::path(kMods[piece.file->owner-1].name).string()<<"/"<<fs::path(piece.file->name).string()<<"\n";
            return false;
        }
        if (piece.wanted) homes.insert(piece.to.parent_path());
    }
    for (const auto& home:homes) fs::create_directories(home,error);
    together(all,[](Piece& piece) {
        if (!piece.wanted) return;
        if (CreateHardLinkW(piece.to.c_str(),piece.from.c_str(),nullptr)) return;
        std::error_code ignored;  // something else has this name
        if (fs::exists(fs::symlink_status(piece.to,ignored))) fs::remove(piece.to,ignored);
        if (CreateHardLinkW(piece.to.c_str(),piece.from.c_str(),nullptr)) return;
        if (CopyFileW(piece.from.c_str(),piece.to.c_str(),TRUE)) piece.copied=true;
        else piece.error=std::max<DWORD>(GetLastError(),1);
    });
    int linked=0,copied=0;
    for (const auto& piece:all) {
        if (piece.error) {
            log<<"Could not put in "<<fs::path(piece.file->name).string()<<", error "<<piece.error<<"\n";
            return false;
        }
        if (piece.wanted) ++(piece.copied ? copied : linked);
    }
    if (!gone.empty() || linked || copied || moved.first || moved.second)
        log<<"Switches changed: "<<gone.size()+moved.first<<" files out, "<<linked+copied+moved.second<<" in"<<(copied ? ", copied" : "")<<".\n";
    // The names of the cars that are on.
    std::string words,there;
    for (const auto& label:kLabels) if (set.on[label.owner]) words+=label.lines;
    const auto dictionary=place.base/L"vehicles.lang";
    if (regular(dictionary)) {
        std::ifstream input(dictionary,std::ios::binary);
        there.assign(std::istreambuf_iterator<char>(input),std::istreambuf_iterator<char>());
    }
    if (there!=words) {
        if (fs::exists(dictionary) && !regular(dictionary)) return false;
        std::ofstream output(dictionary,std::ios::binary | std::ios::trunc);
        output<<words<<std::flush;
        if (!output) {
            log<<"Could not write the names of the cars.\n";
            return false;
        }
    }
    return true;
}

const char* tableHash(int number) {
    for (const auto& table:kTables) if (table.number==number) return table.sha;
    return nullptr;
}

// The vehicle table of this release. `sure`: this file was seen before with it.
// `fresh` becomes true if it had to be written. Waiting until it is on the disk would take longer
// than the game does. Such a table is read again at the next start instead (see remember).
bool put_table(const Place& place,int number,bool sure,bool& fresh,std::ostream& log) {
    const auto archive=place.base/L"catalog"/L"rpf"/L"packs.rpf";
    const char* sha=tableHash(number);
    if (!sha || !regular(archive) || fs::file_size(archive)!=kOriginalArchiveSize) {
        log<<"Missing or truncated file: catalog/rpf/packs.rpf\n";
        return false;
    }
    if (sure || match(archive,sha,kTableOffset,kTableLength)) return true;
    const auto source=place.base/L"tables"/(std::to_wstring(number)+L".bin");
    std::vector<char> data(static_cast<size_t>(kTableLength));
    std::ifstream input(source,std::ios::binary);
    if (!regular(source) || fs::file_size(source)!=kTableLength || !match(source,sha,0,kTableLength) ||
        !input.read(data.data(),static_cast<std::streamsize>(data.size()))) {
        log<<"The vehicle table is missing or damaged: tables/"<<number<<".bin\n";
        return false;
    }
    // Nobody else may have it open for writing. A second Vodka that still runs keeps it as it is.
    HANDLE file=CreateFileW(archive.c_str(),GENERIC_READ | GENERIC_WRITE,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
                            FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if (file==INVALID_HANDLE_VALUE) {
        log<<"The vehicle table cannot be changed, error "<<GetLastError()<<". Is another game still running?\n";
        return false;
    }
    LARGE_INTEGER at{};
    at.QuadPart=static_cast<LONGLONG>(kTableOffset);
    DWORD done=0;
    const auto bytes=static_cast<DWORD>(data.size());
    const bool good=SetFilePointerEx(file,at,nullptr,FILE_BEGIN) && WriteFile(file,data.data(),bytes,&done,nullptr) &&
        done==bytes;
    const auto error=GetLastError();
    CloseHandle(file);
    fresh=good;
    log<<(good ? "Vehicle table " : "Could not write vehicle table ")<<number;
    if (good) log<<" put in.\n"; else log<<", error "<<error<<".\n";
    return good;
}
