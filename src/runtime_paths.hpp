#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <shlobj.h>
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")

#include <filesystem>
#include <string>
#include <system_error>

// Centralized location for all runtime data (offsets cache, configs, logs).
//   Production default: %LOCALAPPDATA%\noir\
//   Portable mode:      <exe folder>\   (when a "portable" or "portable.txt" file sits next to the exe)
namespace runtime_paths
{
    inline std::filesystem::path ExeDirectory()
    {
        wchar_t buf[MAX_PATH]{};
        const DWORD len = GetModuleFileNameW(nullptr, buf, MAX_PATH);
        if (len == 0 || len >= MAX_PATH)
            return {};
        return std::filesystem::path(buf).parent_path();
    }

    inline bool IsPortable()
    {
        static const bool portable = []() -> bool {
            const auto dir = ExeDirectory();
            if (dir.empty())
                return false;
            std::error_code ec;
            return std::filesystem::exists(dir / L"portable", ec) ||
                   std::filesystem::exists(dir / L"portable.txt", ec);
        }();
        return portable;
    }

    inline std::filesystem::path LocalAppDataDirectory()
    {
        wchar_t* raw = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &raw)) && raw != nullptr)
        {
            std::filesystem::path result(raw);
            CoTaskMemFree(raw);
            return result;
        }
        wchar_t buf[MAX_PATH]{};
        const DWORD len = GetEnvironmentVariableW(L"LOCALAPPDATA", buf, MAX_PATH);
        if (len > 0 && len < MAX_PATH)
            return std::filesystem::path(buf);
        return {};
    }

    inline const std::filesystem::path& RootDirectory()
    {
        static const std::filesystem::path root = []() -> std::filesystem::path {
            if (IsPortable())
                return ExeDirectory();
            const auto base = LocalAppDataDirectory();
            if (!base.empty())
                return base / L"noir";
            return ExeDirectory();
        }();
        return root;
    }

    inline std::filesystem::path OffsetsDirectory() { return RootDirectory() / L"offsets"; }
    inline std::filesystem::path ConfigsDirectory() { return RootDirectory() / L"configs"; }
    inline std::filesystem::path LogsDirectory() { return RootDirectory() / L"logs"; }

    inline std::string PathToNarrow(const std::filesystem::path& path, bool trailing_sep = false)
    {
        try
        {
            std::string text = path.string();
            if (trailing_sep && !text.empty() && text.back() != '\\' && text.back() != '/')
                text.push_back('\\');
            return text;
        }
        catch (...)
        {
            return {};
        }
    }

    inline std::string OffsetsDir() { return PathToNarrow(OffsetsDirectory(), true); }
    inline std::string ConfigsDir() { return PathToNarrow(ConfigsDirectory(), true); }
    inline std::string LogsDir() { return PathToNarrow(LogsDirectory(), true); }

    inline bool EnsureDirectory(const std::filesystem::path& dir)
    {
        if (dir.empty())
            return false;
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        return !ec || std::filesystem::is_directory(dir, ec);
    }

    // One-time best-effort migration of data written next to the exe by older builds.
    // Only runs while the new runtime root does not exist yet.
    inline void MigrateLegacyLayout()
    {
        if (IsPortable())
            return;

        const auto exe = ExeDirectory();
        const auto root = RootDirectory();
        if (exe.empty() || root.empty() || exe == root)
            return;

        std::error_code ec;
        if (std::filesystem::exists(root, ec))
            return;

        const auto srcOffsets = exe / L"offsets.json";
        if (std::filesystem::exists(srcOffsets, ec))
        {
            const auto dstOffsets = OffsetsDirectory();
            EnsureDirectory(dstOffsets);
            std::filesystem::copy_file(srcOffsets, dstOffsets / L"offsets.json",
                std::filesystem::copy_options::skip_existing, ec);
            const auto srcVersion = exe / L"offsets.version";
            if (std::filesystem::exists(srcVersion, ec))
                std::filesystem::copy_file(srcVersion, dstOffsets / L"offsets.version",
                    std::filesystem::copy_options::skip_existing, ec);
        }

        const auto srcConfigs = exe / L"configs";
        if (std::filesystem::is_directory(srcConfigs, ec))
        {
            const auto dstConfigs = ConfigsDirectory();
            EnsureDirectory(dstConfigs);
            std::filesystem::recursive_directory_iterator it(srcConfigs,
                std::filesystem::directory_options::skip_permission_denied, ec), end;
            for (; !ec && it != end; it.increment(ec))
            {
                const auto& entry = *it;
                const auto rel = entry.path().lexically_relative(srcConfigs);
                if (rel.empty())
                    continue;
                const auto target = dstConfigs / rel;
                std::error_code entryEc;
                if (entry.is_directory(entryEc))
                {
                    std::filesystem::create_directories(target, entryEc);
                }
                else if (entry.is_regular_file(entryEc))
                {
                    std::filesystem::create_directories(target.parent_path(), entryEc);
                    std::filesystem::copy_file(entry.path(), target,
                        std::filesystem::copy_options::skip_existing, entryEc);
                }
            }
        }
    }

    // Verbose diagnostic logs are enabled in Debug builds, and in Release only
    // when explicitly requested with NOIR_ENABLE_LOGS=1.
    inline bool LogsEnabled()
    {
#ifdef _DEBUG
        return true;
#else
        static const bool enabled = []() -> bool {
            char value[8]{};
            const DWORD len = GetEnvironmentVariableA("NOIR_ENABLE_LOGS", value, sizeof(value));
            return len > 0 && len < sizeof(value) && value[0] != '0';
        }();
        return enabled;
#endif
    }

    // Full path for a log file inside LogsDirectory(); returns empty when logging
    // is disabled or the logs folder cannot be created.
    inline std::string LogFilePath(const char* filename)
    {
        if (!LogsEnabled() || filename == nullptr || *filename == '\0')
            return {};
        const auto dir = LogsDirectory();
        if (!EnsureDirectory(dir))
            return {};
        return PathToNarrow(dir / filename);
    }
}
