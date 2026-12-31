// Where the plugin and its files are.
#pragma once

#include <windows.h>

#include <filesystem>

namespace abvi {

// The plugins folder, or empty. With enable_plugin_watch on, VISE runs a copy from plugins\.vise-hot: then it's one up.
inline std::filesystem::path plugins_folder()
{
    static const int here = 0;
    HMODULE self = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(&here), &self))
        return {};
    wchar_t path[2048];
    const DWORD n = GetModuleFileNameW(self, path, 2048);
    if (n == 0 || n >= 2048) return {};
    std::filesystem::path dir = std::filesystem::path(path, path + n).parent_path();
    if (_wcsicmp(dir.filename().c_str(), L".vise-hot") == 0) dir = dir.parent_path();
    return dir;
}

// Our own folder: settings, saved places, and the books unless the player keeps them elsewhere.
inline std::filesystem::path data_folder()
{
    const auto dir = plugins_folder();
    return dir.empty() ? dir : dir / L"audiobooks-vi";
}

} // namespace abvi
