#pragma once

// Keep verification enabled. This condition applies to this process only.
// Never change an existing setting, leave it alone if absent on a rejected launch.
inline bool require_archive_verification(std::ostream& log) {
    constexpr auto name = L"VICERPF_MODS_SIGNATURE";
    wchar_t current[16]{};
    SetLastError(ERROR_SUCCESS);
    auto n = GetEnvironmentVariableW(name,current,static_cast<DWORD>(std::size(current)));
    if (!n && GetLastError()==ERROR_ENVVAR_NOT_FOUND) {
        if (!SetEnvironmentVariableW(name,L"on")) {
            log<<"Could not require archive verification.\n";
            return false;
        }
        n = GetEnvironmentVariableW(name,current,static_cast<DWORD>(std::size(current)));
    }
    if (n!=2 || wcscmp(current,L"on")!=0) {
        log<<"The catalog requires archive verification. Existing option left untouched.\n";
        return false;
    }
    return true;
}

inline bool load_verified_catalog_provider(const std::filesystem::path& folder,std::ostream& log) {
    if (GetModuleHandleW(L"vicerpf_mods.dll") || GetModuleHandleW(L"s21carloader.dll") ||
        GetModuleHandleW(L"or_loader.dll")) {
        log<<"A different archive provider is already active. Skipping Cadillac startup.\n";
        return false;
    }
    if (!require_archive_verification(log)) return false;
    // Load the pinned, unmodified public release outside DllMain.
    auto library = LoadLibraryExW((folder/L"vicerpf_mods.dll").c_str(),nullptr,
                                 LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!library) {
        log<<"Private catalog provider failed to start, error "<<GetLastError()<<"\n";
        return false;
    }
    log<<"Catalog provider loaded. Archive verification required. VISE loose files disabled.\n"<<std::flush;
    return true;
}
