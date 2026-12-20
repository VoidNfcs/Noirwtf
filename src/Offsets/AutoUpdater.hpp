// Auto-update client implementing https://servyy.pages.dev/auto
//
// Flow (run once on startup, before OffsetLoader::LoadOffsets()):
//   1. GET https://heliynn.github.io/assets/dumps/manifest.json?t=<now>
//      and read live.version / live.files (the timestamp skips the CDN cache).
//   2. Compare live.version with the version cached in the runtime offsets folder
//      (%LOCALAPPDATA%\noir\offsets\offsets.version). If it matches and
//      offsets.json is valid, use the cache.
//   3. If the version changed, GET https://heliynn.github.io/<live.files.offsets>?v=<version>
//      and, only after validating the payload, atomically save offsets.json
//      and offsets.version.
//   4. Any failure leaves the last good cache untouched so the caller can keep
//      loading it. HTTPS only; no API key.
//
// Optional pin: create "offsets.pin" in the runtime offsets folder
// (%LOCALAPPDATA%\noir\offsets by default, or <exe folder>\offsets in
// portable mode) containing an archived version (for example
// "version-43c2aca1168645f1") to freeze that version folder instead of
// following live. A legacy pin next to the exe is also honored.

#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <winhttp.h>
#pragma comment(lib, "winhttp.lib")

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <ios>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "OffsetLoader.hpp"
#include "../../ext/json/json.hpp"

namespace AutoUpdater {

    enum class Outcome {
        UpToDate,   // cached offsets.version already matches the target version
        Updated,    // new offsets downloaded, validated and saved
        KeptCache,  // check/download failed; last good cache was left untouched
    };

    struct UpdateResult {
        Outcome outcome = Outcome::KeptCache;
        bool manifest_ok = false;
        bool downloaded = false;
        bool pinned = false;
        std::string version;   // target version (live, or pinned when active)
        std::string message;   // human-readable status for console / UI
    };

    // Last status message, kept for compatibility with UI/status callers.
    inline std::string g_status;

    namespace detail {

        inline constexpr wchar_t kHost[] = L"heliynn.github.io";
        inline constexpr wchar_t kManifestPath[] = L"/assets/dumps/manifest.json";
        inline constexpr size_t kMaxResponseBytes = 64u * 1024u * 1024u;
        inline constexpr size_t kMaxFileBytes = 64u * 1024u * 1024u;

        struct HttpResponse {
            bool ok = false;
            DWORD status = 0;
            std::string body;
            std::string error;
        };

        struct LiveInfo {
            std::string version;
            std::string offsets_file = "offsets.json";
        };

        struct ManifestInfo {
            bool valid = false;
            LiveInfo live;
            // (build version, offsets filename) from manifest["builds"].
            std::vector<std::pair<std::string, std::string>> builds;
        };

        class WinHttpHandle {
        public:
            explicit WinHttpHandle(HINTERNET handle = nullptr) : handle_(handle) {}
            ~WinHttpHandle() {
                if (handle_ != nullptr)
                    WinHttpCloseHandle(handle_);
            }
            WinHttpHandle(const WinHttpHandle&) = delete;
            WinHttpHandle& operator=(const WinHttpHandle&) = delete;

            HINTERNET get() const { return handle_; }
            explicit operator bool() const { return handle_ != nullptr; }

        private:
            HINTERNET handle_ = nullptr;
        };

        inline std::string Trim(const std::string& value) {
            size_t begin = 0;
            size_t end = value.size();
            while (begin < end) {
                const unsigned char c = static_cast<unsigned char>(value[begin]);
                if (c != ' ' && c != '\t' && c != '\r' && c != '\n' && c != '\0')
                    break;
                ++begin;
            }
            while (end > begin) {
                const unsigned char c = static_cast<unsigned char>(value[end - 1]);
                if (c != ' ' && c != '\t' && c != '\r' && c != '\n' && c != '\0')
                    break;
                --end;
            }
            return value.substr(begin, end - begin);
        }

        // Single URL path segment / version token: printable ASCII without
        // path separators or URL delimiters.
        inline bool IsSafeToken(const std::string& token) {
            if (token.empty() || token.size() > 128 || token == "." || token == "..")
                return false;
            for (const unsigned char c : token) {
                if (c <= 0x20 || c >= 0x7f)
                    return false;
                if (c == '/' || c == '\\' || c == '?' || c == '#' || c == '%' || c == ':')
                    return false;
            }
            return true;
        }

        inline std::string UrlEncode(const std::string& value) {
            static constexpr char kHex[] = "0123456789ABCDEF";
            std::string out;
            out.reserve(value.size() * 3);
            for (const unsigned char c : value) {
                const bool unreserved =
                    (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                    (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~';
                if (unreserved) {
                    out.push_back(static_cast<char>(c));
                } else {
                    out.push_back('%');
                    out.push_back(kHex[c >> 4]);
                    out.push_back(kHex[c & 0x0F]);
                }
            }
            return out;
        }

        inline std::wstring Utf8ToWide(const std::string& value) {
            if (value.empty())
                return {};
            const int size = MultiByteToWideChar(CP_UTF8, 0, value.data(),
                static_cast<int>(value.size()), nullptr, 0);
            if (size <= 0)
                return {};
            std::wstring out(static_cast<size_t>(size), L'\0');
            MultiByteToWideChar(CP_UTF8, 0, value.data(), static_cast<int>(value.size()),
                out.data(), size);
            return out;
        }

        inline std::wstring NowQueryValue() {
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::system_clock::now().time_since_epoch()).count();
            return std::to_wstring(ms);
        }

        inline std::string WinHttpError(const char* call) {
            return std::string(call) + " failed (error " + std::to_string(GetLastError()) + ")";
        }

        // HTTPS GET against heliynn.github.io. Only a 200 response is accepted.
        inline HttpResponse HttpGet(const std::wstring& host, const std::wstring& path) {
            HttpResponse response;

            WinHttpHandle session(WinHttpOpen(
                L"noir.wtf-auto-update/1.0",
                WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
            if (!session) {
                response.error = WinHttpError("WinHttpOpen");
                return response;
            }

            WinHttpSetTimeouts(session.get(), 5000, 5000, 10000, 15000);

            WinHttpHandle connect(WinHttpConnect(
                session.get(), host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0));
            if (!connect) {
                response.error = WinHttpError("WinHttpConnect");
                return response;
            }

            // WINHTTP_FLAG_SECURE: HTTPS only (never plain HTTP). WinHTTP's
            // default redirect policy also refuses HTTPS -> HTTP redirects.
            WinHttpHandle request(WinHttpOpenRequest(
                connect.get(), L"GET", path.c_str(), nullptr,
                WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE));
            if (!request) {
                response.error = WinHttpError("WinHttpOpenRequest");
                return response;
            }

            if (!WinHttpSendRequest(request.get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                    WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
                !WinHttpReceiveResponse(request.get(), nullptr)) {
                response.error = WinHttpError("WinHttpSendRequest/ReceiveResponse");
                return response;
            }

            DWORD status = 0;
            DWORD statusSize = sizeof(status);
            if (!WinHttpQueryHeaders(request.get(),
                    WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                    WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize,
                    WINHTTP_NO_HEADER_INDEX)) {
                response.error = WinHttpError("WinHttpQueryHeaders");
                return response;
            }
            response.status = status;
            if (status != 200) {
                response.error = "HTTP " + std::to_string(status);
                return response;
            }

            for (;;) {
                DWORD available = 0;
                if (!WinHttpQueryDataAvailable(request.get(), &available)) {
                    response.error = WinHttpError("WinHttpQueryDataAvailable");
                    return response;
                }
                if (available == 0)
                    break;
                if (response.body.size() + static_cast<size_t>(available) > kMaxResponseBytes) {
                    response.error = "response too large";
                    return response;
                }

                std::string chunk(static_cast<size_t>(available), '\0');
                DWORD read = 0;
                if (!WinHttpReadData(request.get(), chunk.data(), available, &read)) {
                    response.error = WinHttpError("WinHttpReadData");
                    return response;
                }
                if (read == 0)
                    break;
                response.body.append(chunk.data(), static_cast<size_t>(read));
            }

            response.ok = true;
            return response;
        }

        inline bool ReadFileBytes(const std::filesystem::path& path, std::string& out) {
            out.clear();
            std::ifstream file(path, std::ios::binary);
            if (!file.is_open())
                return false;

            file.seekg(0, std::ios::end);
            const std::streamoff size = file.tellg();
            if (size < 0 || static_cast<uint64_t>(size) > kMaxFileBytes)
                return false;

            file.seekg(0, std::ios::beg);
            out.resize(static_cast<size_t>(size));
            if (size > 0 && !file.read(out.data(), size)) {
                out.clear();
                return false;
            }
            return true;
        }

        // Replace target only after the temp file was fully written, so a
        // failed write never destroys the previous good cache file.
        inline bool WriteFileAtomic(const std::filesystem::path& target,
            const std::string& data, std::string& error) {
            namespace fs = std::filesystem;

            const fs::path temp = fs::path(target.wstring() + L"." +
                std::to_wstring(GetCurrentProcessId()) + L".tmp");

            {
                std::ofstream file(temp, std::ios::binary | std::ios::trunc);
                if (!file.is_open()) {
                    error = "cannot create temp file";
                    return false;
                }
                file.write(data.data(), static_cast<std::streamsize>(data.size()));
                file.flush();
                if (!file.good()) {
                    error = "temp file write failed";
                    file.close();
                    std::error_code ec;
                    fs::remove(temp, ec);
                    return false;
                }
                file.close();
            }

            if (!MoveFileExW(temp.c_str(), target.c_str(),
                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
                error = "MoveFileEx failed (error " + std::to_string(GetLastError()) + ")";
                std::error_code ec;
                fs::remove(temp, ec);
                return false;
            }
            return true;
        }

        inline std::string ExtractOffsetsVersion(const nlohmann::json& root) {
            if (root.contains("Roblox Version") && root["Roblox Version"].is_string())
                return root["Roblox Version"].get<std::string>();
            if (root.contains("ClientVersion") && root["ClientVersion"].is_string())
                return root["ClientVersion"].get<std::string>();
            return {};
        }

        // Validate an offsets.json payload before it can replace the cache:
        // decimal offset numbers inside a non-empty "Offsets" object.
        inline bool IsValidOffsetsJson(const std::string& text, std::string* out_version = nullptr) {
            nlohmann::json root;
            try {
                root = nlohmann::json::parse(text);
            } catch (...) {
                return false;
            }

            if (!root.is_object())
                return false;
            const auto offsetsIt = root.find("Offsets");
            if (offsetsIt == root.end() || !offsetsIt->is_object() || offsetsIt->empty())
                return false;

            for (auto ns = offsetsIt->begin(); ns != offsetsIt->end(); ++ns) {
                if (!ns.value().is_object())
                    return false;
                for (auto field = ns.value().begin(); field != ns.value().end(); ++field) {
                    const auto& value = field.value();
                    if (value.is_number_unsigned())
                        continue;
                    if (value.is_number_integer()) {
                        if (value.get<long long>() < 0)
                            return false;
                        continue;
                    }
                    return false;
                }
            }

            if (out_version != nullptr)
                *out_version = ExtractOffsetsVersion(root);
            return true;
        }

        inline bool ParseManifest(const std::string& text, ManifestInfo& out, std::string& error) {
            out = {};
            try {
                const nlohmann::json root = nlohmann::json::parse(text);
                if (!root.is_object()) {
                    error = "manifest is not an object";
                    return false;
                }

                const auto liveIt = root.find("live");
                if (liveIt == root.end() || !liveIt->is_object()) {
                    error = "manifest missing live";
                    return false;
                }
                const auto& live = *liveIt;

                const auto versionIt = live.find("version");
                if (versionIt == live.end() || !versionIt->is_string()) {
                    error = "manifest missing live.version";
                    return false;
                }
                out.live.version = Trim(versionIt->get<std::string>());
                if (!IsSafeToken(out.live.version)) {
                    error = "manifest live.version is invalid";
                    return false;
                }

                const auto filesIt = live.find("files");
                if (filesIt == live.end() || !filesIt->is_object()) {
                    error = "manifest missing live.files";
                    return false;
                }
                const auto offsetsIt = filesIt->find("offsets");
                if (offsetsIt != filesIt->end() && offsetsIt->is_string()) {
                    const std::string file = Trim(offsetsIt->get<std::string>());
                    if (!IsSafeToken(file)) {
                        error = "manifest live.files.offsets is invalid";
                        return false;
                    }
                    out.live.offsets_file = file;
                }

                const auto buildsIt = root.find("builds");
                if (buildsIt != root.end() && buildsIt->is_array()) {
                    for (const auto& build : *buildsIt) {
                        if (!build.is_object())
                            continue;
                        const auto buildVersionIt = build.find("version");
                        if (buildVersionIt == build.end() || !buildVersionIt->is_string())
                            continue;
                        const std::string buildVersion = Trim(buildVersionIt->get<std::string>());
                        if (!IsSafeToken(buildVersion))
                            continue;

                        std::string buildOffsetsFile = "offsets.json";
                        const auto buildFilesIt = build.find("files");
                        if (buildFilesIt != build.end() && buildFilesIt->is_object()) {
                            const auto it = buildFilesIt->find("offsets");
                            if (it != buildFilesIt->end() && it->is_string()) {
                                const std::string candidate = Trim(it->get<std::string>());
                                if (IsSafeToken(candidate))
                                    buildOffsetsFile = candidate;
                            }
                        }
                        out.builds.emplace_back(buildVersion, buildOffsetsFile);
                    }
                }

                out.valid = true;
                return true;
            } catch (const std::exception& e) {
                error = std::string("manifest parse error: ") + e.what();
                return false;
            }
        }

        inline std::string ReadPinnedVersion(const std::filesystem::path& pinPath) {
            std::string raw;
            if (!ReadFileBytes(pinPath, raw))
                return {};
            std::string token = Trim(raw);
            while (!token.empty() && token.back() == '/')
                token.pop_back();
            if (!IsSafeToken(token))
                return {};
            return token;
        }

        inline std::string FindBuildOffsetsFile(const ManifestInfo& manifest,
            const std::string& version, const std::string& fallback) {
            if (manifest.valid) {
                for (const auto& build : manifest.builds) {
                    if (build.first == version)
                        return build.second;
                }
            }
            return fallback;
        }

    } // namespace detail

    // Performs the single startup check. Never throws; on any failure the
    // existing offsets.json / offsets.version cache is left untouched.
    // Call this before OffsetLoader::LoadOffsets().
    inline UpdateResult CheckForUpdates() {
        namespace fs = std::filesystem;

        UpdateResult result;
        const fs::path baseDir = runtime_paths::OffsetsDirectory();
        const fs::path offsetsPath = baseDir / L"offsets.json";
        const fs::path versionPath = baseDir / L"offsets.version";
        const fs::path pinPath = baseDir / L"offsets.pin";
        const fs::path legacyPinPath = runtime_paths::ExeDirectory() / L"offsets.pin";

        auto finish = [&result](Outcome outcome, std::string message) -> UpdateResult {
            result.outcome = outcome;
            result.message = std::move(message);
            g_status = result.message;
            return result;
        };

        // Optional pin: "offsets.pin" freezes an archived version folder.
        // Also honor a legacy pin placed next to the exe.
        std::string pinVersion = detail::ReadPinnedVersion(pinPath);
        if (pinVersion.empty() && legacyPinPath != pinPath)
            pinVersion = detail::ReadPinnedVersion(legacyPinPath);
        result.pinned = !pinVersion.empty();

        // Cached state kept in the runtime offsets folder.
        std::string cachedVersionRaw;
        const std::string cachedVersion = detail::ReadFileBytes(versionPath, cachedVersionRaw)
            ? detail::Trim(cachedVersionRaw) : std::string();

        std::string cachedJson;
        std::string cachedJsonVersion;
        const bool cacheValid = detail::ReadFileBytes(offsetsPath, cachedJson) &&
            detail::IsValidOffsetsJson(cachedJson, &cachedJsonVersion);

        // A pinned build is frozen, so a matching cache needs no network check.
        if (result.pinned && cacheValid && cachedVersion == pinVersion &&
            (cachedJsonVersion.empty() || cachedJsonVersion == pinVersion)) {
            result.version = pinVersion;
            return finish(Outcome::UpToDate,
                "offsets up to date (pinned " + pinVersion + ")");
        }

        // 1) Read manifest.json?t=<now>. The timestamp bypasses the 10-minute cache.
        detail::ManifestInfo manifest;
        std::string manifestError;
        const std::wstring manifestPath = std::wstring(detail::kManifestPath) +
            L"?t=" + detail::NowQueryValue();
        const detail::HttpResponse manifestResponse =
            detail::HttpGet(detail::kHost, manifestPath);

        if (manifestResponse.ok) {
            if (detail::ParseManifest(manifestResponse.body, manifest, manifestError))
                result.manifest_ok = true;
            else
                manifestError = manifestError.empty() ? "invalid manifest" : manifestError;
        } else {
            manifestError = manifestResponse.error.empty() ? "request failed" : manifestResponse.error;
        }

        // Live mode cannot know the latest version without the manifest.
        // Pinned mode can still try its archived version folder directly.
        if (!result.manifest_ok && !result.pinned) {
            result.version = cachedVersion;
            return finish(Outcome::KeptCache,
                "auto-update skipped: manifest failed (" + manifestError + "); using cached offsets");
        }

        // 2) Compare target version with the cached version.
        std::string targetVersion;
        std::string offsetsFile = "offsets.json";
        if (result.pinned) {
            targetVersion = pinVersion;
            offsetsFile = detail::FindBuildOffsetsFile(manifest, pinVersion, offsetsFile);
        } else {
            targetVersion = manifest.live.version;
            offsetsFile = manifest.live.offsets_file;
        }
        result.version = targetVersion;

        if (cacheValid && cachedVersion == targetVersion &&
            (cachedJsonVersion.empty() || cachedJsonVersion == targetVersion)) {
            return finish(Outcome::UpToDate,
                "offsets up to date: " + targetVersion);
        }

        // 3) Download the new payload from the live root or the pinned folder:
        //    live:   https://heliynn.github.io/<live.files.offsets>?v=<version>
        //    pinned: https://heliynn.github.io/<version>/<file>?v=<version>
        std::string urlPath = result.pinned
            ? "/" + detail::UrlEncode(targetVersion) + "/"
            : "/";
        urlPath += detail::UrlEncode(offsetsFile);
        urlPath += "?v=" + detail::UrlEncode(targetVersion);

        const std::wstring urlPathWide = detail::Utf8ToWide(urlPath);
        if (urlPathWide.empty()) {
            return finish(Outcome::KeptCache,
                "auto-update skipped: could not encode request path; using cached offsets");
        }

        const detail::HttpResponse offsetsResponse = detail::HttpGet(detail::kHost, urlPathWide);
        if (!offsetsResponse.ok) {
            return finish(Outcome::KeptCache,
                "offsets download failed (" + offsetsResponse.error + "); using cached offsets");
        }

        std::string payloadVersion;
        if (!detail::IsValidOffsetsJson(offsetsResponse.body, &payloadVersion)) {
            return finish(Outcome::KeptCache,
                "downloaded offsets.json is invalid; using cached offsets");
        }
        if (!payloadVersion.empty() && payloadVersion != targetVersion) {
            return finish(Outcome::KeptCache,
                "downloaded offsets are for " + payloadVersion + " but expected " +
                targetVersion + "; using cached offsets");
        }

        // 4) Save only after validation. Make sure the runtime folder exists,
        //    then replace offsets.json atomically and write offsets.version;
        //    on failure the old cache survives.
        std::error_code dirError;
        fs::create_directories(baseDir, dirError);
        if (dirError) {
            return finish(Outcome::KeptCache,
                "could not create offsets folder (" + dirError.message() + "); using cached offsets");
        }

        std::string saveError;
        if (!detail::WriteFileAtomic(offsetsPath, offsetsResponse.body, saveError)) {
            return finish(Outcome::KeptCache,
                "could not save offsets.json (" + saveError + "); using cached offsets");
        }
        result.downloaded = true;

        if (!detail::WriteFileAtomic(versionPath, targetVersion, saveError)) {
            return finish(Outcome::Updated,
                "offsets updated to " + targetVersion +
                " (warning: could not save offsets.version: " + saveError + ")");
        }

        return finish(Outcome::Updated, "offsets updated: " + targetVersion);
    }

    // Last status message from CheckForUpdates().
    inline const std::string& Status() {
        return g_status;
    }

} // namespace AutoUpdater
