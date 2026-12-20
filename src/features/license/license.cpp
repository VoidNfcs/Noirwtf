#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "license.h"

#include <windows.h>
#include <winhttp.h>
#include <bcrypt.h>

#include "../../../ext/json/json.hpp"
#include <runtime_paths.hpp>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>

#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "advapi32.lib")

#ifndef NOIR_LICENSE_SERVER_URL
#define NOIR_LICENSE_SERVER_URL "https://noirwtf.vercel.app"
#endif

#ifndef NOIR_KEY_PREFIX
#define NOIR_KEY_PREFIX "NOIR"
#endif

namespace
{
    constexpr size_t kMaxResponseBytes = 64u * 1024u;
    constexpr size_t kMaxKeyFileBytes = 512u;
    constexpr int kTotalRequestTimeoutMs = 10000;
    constexpr wchar_t kUserAgent[] = L"noir-license/1.0";
    constexpr wchar_t kRequestHeaders[] = L"Content-Type: application/json\r\nAccept: application/json\r\n";

    bool IsAsciiSpace(unsigned char c)
    {
        return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f';
    }

    char AsciiUpper(unsigned char c)
    {
        if (c >= 'a' && c <= 'z')
            return static_cast<char>(c - 'a' + 'A');
        return static_cast<char>(c);
    }

    bool IsUpperAlnum(char c)
    {
        return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
    }

    std::wstring Utf8ToWide(const std::string& value)
    {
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

    license::ValidationResult MakeFailure(const std::string& code, const std::string& message,
        const std::string& normalized_key = {}, const std::string& hwid = {})
    {
        license::ValidationResult result;
        result.success = false;
        result.code = code;
        result.message = message;
        result.key = normalized_key;
        result.hwid = hwid;
        return result;
    }

    std::string ComputeHwid()
    {
        HKEY key = nullptr;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Cryptography", 0,
                KEY_READ | KEY_WOW64_64KEY, &key) != ERROR_SUCCESS)
            return {};

        wchar_t buf[256]{};
        DWORD type = 0;
        DWORD bytes = sizeof(buf);
        const LSTATUS status = RegQueryValueExW(key, L"MachineGuid", nullptr, &type,
            reinterpret_cast<LPBYTE>(buf), &bytes);
        RegCloseKey(key);
        if (status != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ))
            return {};

        size_t len = bytes / sizeof(wchar_t);
        while (len > 0 && (buf[len - 1] == L'\0' || buf[len - 1] == L' ' ||
            buf[len - 1] == L'\t' || buf[len - 1] == L'\r' || buf[len - 1] == L'\n'))
            --len;
        size_t begin = 0;
        while (begin < len && (buf[begin] == L' ' || buf[begin] == L'\t' ||
            buf[begin] == L'\r' || buf[begin] == L'\n'))
            ++begin;
        if (len <= begin)
            return {};

        const std::wstring guid(buf + begin, len - begin);
        const int narrow_size = WideCharToMultiByte(CP_UTF8, 0, guid.data(),
            static_cast<int>(guid.size()), nullptr, 0, nullptr, nullptr);
        if (narrow_size <= 0)
            return {};
        std::string guid_ascii(static_cast<size_t>(narrow_size), '\0');
        WideCharToMultiByte(CP_UTF8, 0, guid.data(), static_cast<int>(guid.size()),
            guid_ascii.data(), narrow_size, nullptr, nullptr);

        BCRYPT_ALG_HANDLE alg = nullptr;
        if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0)
            return {};

        BCRYPT_HASH_HANDLE hash = nullptr;
        unsigned char digest[32]{};
        bool hashed = false;
        if (BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) >= 0)
        {
            if (BCryptHashData(hash, reinterpret_cast<PUCHAR>(guid_ascii.data()),
                    static_cast<ULONG>(guid_ascii.size()), 0) >= 0 &&
                BCryptFinishHash(hash, digest, static_cast<ULONG>(sizeof(digest)), 0) >= 0)
            {
                hashed = true;
            }
            BCryptDestroyHash(hash);
        }
        BCryptCloseAlgorithmProvider(alg, 0);
        if (!hashed)
            return {};

        static constexpr char kHex[] = "0123456789abcdef";
        std::string out;
        out.reserve(sizeof(digest) * 2);
        for (unsigned char byte : digest)
        {
            out.push_back(kHex[byte >> 4]);
            out.push_back(kHex[byte & 0x0F]);
        }
        return out;
    }

    struct WinHttpHandle
    {
        HINTERNET handle = nullptr;
        explicit WinHttpHandle(HINTERNET h = nullptr) : handle(h) {}
        ~WinHttpHandle()
        {
            if (handle != nullptr)
                WinHttpCloseHandle(handle);
        }
        WinHttpHandle(const WinHttpHandle&) = delete;
        WinHttpHandle& operator=(const WinHttpHandle&) = delete;
        explicit operator bool() const { return handle != nullptr; }
        HINTERNET get() const { return handle; }
        HINTERNET release()
        {
            HINTERNET released = handle;
            handle = nullptr;
            return released;
        }
    };

    // WinHTTP handle that can also be closed from the deadline watchdog thread.
    // Closing the request aborts any blocking WinHTTP call on the worker thread.
    struct SharedWinHttpHandle
    {
        mutable std::mutex mutex;
        HINTERNET handle = nullptr;

        explicit SharedWinHttpHandle(HINTERNET h = nullptr) : handle(h) {}
        ~SharedWinHttpHandle() { Close(); }
        SharedWinHttpHandle(const SharedWinHttpHandle&) = delete;
        SharedWinHttpHandle& operator=(const SharedWinHttpHandle&) = delete;

        HINTERNET get() const
        {
            std::lock_guard<std::mutex> lock(mutex);
            return handle;
        }

        void Close()
        {
            HINTERNET to_close = nullptr;
            {
                std::lock_guard<std::mutex> lock(mutex);
                to_close = handle;
                handle = nullptr;
            }
            if (to_close != nullptr)
                WinHttpCloseHandle(to_close);
        }
    };

    // Enforces a single overall wall-clock deadline for the whole HTTP exchange.
    // WinHTTP's per-operation receive timeout does not bound a server that
    // accepts the request but delays sending response headers.
    class DeadlineWatchdog
    {
    public:
        DeadlineWatchdog(SharedWinHttpHandle& handle, std::chrono::milliseconds timeout)
            : handle_(handle), timeout_(timeout), thread_([this]() { Run(); })
        {
        }

        ~DeadlineWatchdog() { Stop(); }
        DeadlineWatchdog(const DeadlineWatchdog&) = delete;
        DeadlineWatchdog& operator=(const DeadlineWatchdog&) = delete;

        bool TimedOut() const { return timed_out_.load(); }

        void Stop()
        {
            {
                std::lock_guard<std::mutex> lock(mutex_);
                stopped_ = true;
            }
            cv_.notify_all();
            if (thread_.joinable())
                thread_.join();
        }

    private:
        void Run()
        {
            std::unique_lock<std::mutex> lock(mutex_);
            if (cv_.wait_for(lock, timeout_, [this]() { return stopped_; }))
                return;
            timed_out_.store(true);
            lock.unlock();
            handle_.Close();
        }

        SharedWinHttpHandle& handle_;
        std::chrono::milliseconds timeout_;
        std::mutex mutex_;
        std::condition_variable cv_;
        bool stopped_ = false;
        std::atomic<bool> timed_out_{ false };
        std::thread thread_;
    };

    std::string DescribeWinHttpFailure(DWORD error)
    {
        switch (error)
        {
        case ERROR_WINHTTP_TIMEOUT:
            return "Koneksi ke server lisensi habis waktu. Coba lagi.";
        case ERROR_WINHTTP_NAME_NOT_RESOLVED:
        case ERROR_WINHTTP_CANNOT_CONNECT:
            return "Tidak dapat terhubung ke server lisensi. Periksa koneksi internet Anda lalu coba lagi.";
        case ERROR_WINHTTP_CONNECTION_ERROR:
            return "Koneksi ke server lisensi terputus. Coba lagi.";
        case ERROR_WINHTTP_SECURE_FAILURE:
            return "Koneksi aman ke server lisensi gagal.";
        case ERROR_WINHTTP_INVALID_SERVER_RESPONSE:
            return "Respons server lisensi tidak valid.";
        default:
            return "Gagal menghubungi server lisensi. Coba lagi.";
        }
    }

    std::string MapFailureMessage(const std::string& code, const std::string& server_message, DWORD status)
    {
        (void)status;
        if (code == "invalid_key")
            return "Serial key tidak valid atau tidak terdaftar.";
        if (code == "banned")
            return "Serial key ini telah dinonaktifkan.";
        if (code == "expired")
            return "Serial key ini sudah kedaluwarsa.";
        if (code == "hwid_mismatch")
            return "Serial key ini terikat ke perangkat lain, atau perangkat ini sudah terikat ke serial key lain.";
        if (code == "rate_limited")
            return "Terlalu banyak percobaan validasi. Tunggu sebentar lalu coba lagi.";
        if (code == "bad_request")
            return "Permintaan validasi tidak valid.";
        if (code == "bad_hwid")
            return "Perangkat ini tidak dapat diverifikasi.";
        if (code == "invalid_json" || code == "body_too_large")
            return "Terjadi kesalahan saat menghubungi server lisensi.";
        if (code == "internal_error")
            return "Terjadi kesalahan pada server lisensi. Coba lagi beberapa saat.";
        if (!server_message.empty())
            return server_message;
        return "Lisensi ditolak server. Coba lagi atau hubungi dukungan.";
    }

    struct ServerEndpoint
    {
        bool valid = false;
        bool secure = false;
        std::wstring host;
        INTERNET_PORT port = 0;
        std::wstring base_path;
        std::string error;
    };

    ServerEndpoint ResolveEndpoint()
    {
        ServerEndpoint endpoint;
        const std::string base = license::ServerBaseUrl();
        if (base.empty())
        {
            endpoint.error = "URL server lisensi kosong.";
            return endpoint;
        }
        if (base.find_first_of(" \t\r\n?#@\\") != std::string::npos)
        {
            endpoint.error = "URL server lisensi tidak valid: " + base;
            return endpoint;
        }

        const size_t scheme_end = base.find("://");
        if (scheme_end == std::string::npos)
        {
            endpoint.error = "URL server lisensi harus diawali http:// atau https://: " + base;
            return endpoint;
        }

        std::string scheme = base.substr(0, scheme_end);
        for (char& c : scheme)
            c = AsciiUpper(static_cast<unsigned char>(c));
        if (scheme != "HTTP" && scheme != "HTTPS")
        {
            endpoint.error = "URL server lisensi harus http:// atau https://: " + base;
            return endpoint;
        }
        endpoint.secure = (scheme == "HTTPS");

        const size_t authority_start = scheme_end + 3;
        const size_t path_start = base.find('/', authority_start);
        const std::string authority = base.substr(authority_start,
            path_start == std::string::npos ? std::string::npos : path_start - authority_start);
        const std::string path = (path_start == std::string::npos) ? std::string() : base.substr(path_start);
        if (authority.empty())
        {
            endpoint.error = "Host server lisensi kosong: " + base;
            return endpoint;
        }

        std::string host = authority;
        std::string port_text;
        const size_t colon = authority.rfind(':');
        if (colon != std::string::npos)
        {
            if (authority.find(':') != colon)
            {
                endpoint.error = "Format host server lisensi tidak valid: " + base;
                return endpoint;
            }
            host = authority.substr(0, colon);
            port_text = authority.substr(colon + 1);
        }
        if (host.empty())
        {
            endpoint.error = "Host server lisensi kosong: " + base;
            return endpoint;
        }
        for (unsigned char c : host)
        {
            if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                (c >= '0' && c <= '9') || c == '.' || c == '-'))
            {
                endpoint.error = "Format host server lisensi tidak valid: " + base;
                return endpoint;
            }
        }

        unsigned long port = endpoint.secure ? 443ul : 80ul;
        if (!port_text.empty())
        {
            if (port_text.size() > 5)
            {
                endpoint.error = "Port server lisensi tidak valid: " + base;
                return endpoint;
            }
            unsigned long parsed = 0;
            for (unsigned char c : port_text)
            {
                if (c < '0' || c > '9')
                {
                    endpoint.error = "Port server lisensi tidak valid: " + base;
                    return endpoint;
                }
                parsed = parsed * 10ul + static_cast<unsigned long>(c - '0');
            }
            if (parsed == 0 || parsed > 65535ul)
            {
                endpoint.error = "Port server lisensi tidak valid: " + base;
                return endpoint;
            }
            port = parsed;
        }

        for (unsigned char c : path)
        {
            if (c <= 0x20 || c >= 0x7f)
            {
                endpoint.error = "Path server lisensi tidak valid: " + base;
                return endpoint;
            }
        }

        std::string trimmed_path = path;
        while (!trimmed_path.empty() && trimmed_path.back() == '/')
            trimmed_path.pop_back();

        endpoint.host = Utf8ToWide(host);
        endpoint.base_path = Utf8ToWide(trimmed_path);
        if (endpoint.host.empty() || (!trimmed_path.empty() && endpoint.base_path.empty()))
        {
            endpoint.error = "URL server lisensi tidak valid: " + base;
            return endpoint;
        }
        endpoint.port = static_cast<INTERNET_PORT>(port);
        endpoint.valid = true;
        return endpoint;
    }

    std::mutex g_session_mutex;
    license::SessionInfo g_session;
}

namespace license
{
    std::string ServerBaseUrl()
    {
        std::string url = NOIR_LICENSE_SERVER_URL;
        size_t begin = 0;
        while (begin < url.size() && IsAsciiSpace(static_cast<unsigned char>(url[begin])))
            ++begin;
        size_t end = url.size();
        while (end > begin && IsAsciiSpace(static_cast<unsigned char>(url[end - 1])))
            --end;
        url = url.substr(begin, end - begin);
        while (!url.empty() && url.back() == '/')
            url.pop_back();
        return url;
    }

    std::string KeyPrefix()
    {
        static const std::string prefix = []() -> std::string {
            std::string raw;
            char env_value[256]{};
            const DWORD env_len = GetEnvironmentVariableA(
                "KEY_PREFIX", env_value, static_cast<DWORD>(sizeof(env_value)));
            if (env_len > 0 && env_len < sizeof(env_value))
                raw.assign(env_value, env_len);
            else
                raw = NOIR_KEY_PREFIX;

            std::string out;
            for (unsigned char c : raw)
            {
                if (IsAsciiSpace(c))
                    continue;
                c = static_cast<unsigned char>(AsciiUpper(c));
                if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')))
                    return std::string(kDefaultKeyPrefix);
                out.push_back(static_cast<char>(c));
            }
            if (out.empty() || out.size() > 32)
                return std::string(kDefaultKeyPrefix);
            return out;
        }();
        return prefix;
    }

    std::string NormalizeKey(const std::string& raw)
    {
        std::string out;
        out.reserve(raw.size());
        for (unsigned char c : raw)
        {
            if (IsAsciiSpace(c))
                continue;
            out.push_back(AsciiUpper(c));
        }
        return out;
    }

    bool IsValidKeyFormat(const std::string& normalized_key)
    {
        const std::string prefix = KeyPrefix();
        const size_t expected = prefix.size() + 10; // prefix + "-XXXX-XXXX"
        if (normalized_key.size() != expected)
            return false;
        if (normalized_key.compare(0, prefix.size(), prefix) != 0)
            return false;
        if (normalized_key[prefix.size()] != '-')
            return false;
        if (normalized_key[prefix.size() + 5] != '-')
            return false;
        for (size_t i = 0; i < 4; ++i)
        {
            if (!IsUpperAlnum(normalized_key[prefix.size() + 1 + i]))
                return false;
            if (!IsUpperAlnum(normalized_key[prefix.size() + 6 + i]))
                return false;
        }
        return true;
    }

    bool IsValidHwid(const std::string& hwid)
    {
        if (hwid.size() < 8 || hwid.size() > 128)
            return false;
        for (unsigned char c : hwid)
        {
            const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                (c >= '0' && c <= '9') || c == '_' || c == '-';
            if (!ok)
                return false;
        }
        return true;
    }

    std::string GetHwid()
    {
        static const std::string hwid = ComputeHwid();
        return hwid;
    }

    std::string LoadSavedKey()
    {
        const std::filesystem::path path = runtime_paths::ConfigsDirectory() / L"key.dat";
        std::error_code ec;
        const auto size = std::filesystem::file_size(path, ec);
        if (ec || size == 0 || size > kMaxKeyFileBytes)
            return {};

        std::ifstream file(path, std::ios::binary);
        if (!file.is_open())
            return {};

        std::string content(static_cast<size_t>(size), '\0');
        file.read(content.data(), static_cast<std::streamsize>(content.size()));
        if (file.gcount() != static_cast<std::streamsize>(content.size()))
            return {};
        content.resize(static_cast<size_t>(file.gcount()));

        // key.dat is only an auto-fill convenience; reject anything that is not
        // a clean, normalized serial key.
        const size_t first_line_end = content.find_first_of("\r\n");
        if (first_line_end != std::string::npos)
        {
            const std::string rest = content.substr(first_line_end);
            for (unsigned char c : rest)
            {
                if (!IsAsciiSpace(c))
                    return {};
            }
            content.resize(first_line_end);
        }
        const std::string normalized = NormalizeKey(content);
        if (!IsValidKeyFormat(normalized))
            return {};
        return normalized;
    }

    bool SaveSavedKey(const std::string& key)
    {
        const std::string normalized = NormalizeKey(key);
        if (!IsValidKeyFormat(normalized))
            return false;

        const std::filesystem::path dir = runtime_paths::ConfigsDirectory();
        if (!runtime_paths::EnsureDirectory(dir))
            return false;

        const std::filesystem::path path = dir / L"key.dat";
        const std::filesystem::path temp = dir / L"key.dat.tmp";
        const std::string content = normalized + "\n";

        {
            std::ofstream file(temp, std::ios::binary | std::ios::trunc);
            if (!file.is_open())
                return false;
            file.write(content.data(), static_cast<std::streamsize>(content.size()));
            file.flush();
            const bool ok = file.good();
            file.close();
            if (!ok)
            {
                std::error_code ec;
                std::filesystem::remove(temp, ec);
                return false;
            }
        }

        if (MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            return true;

        // Fallback for filesystems that reject the atomic replace.
        std::ofstream direct(path, std::ios::binary | std::ios::trunc);
        bool ok = false;
        if (direct.is_open())
        {
            direct.write(content.data(), static_cast<std::streamsize>(content.size()));
            direct.flush();
            ok = direct.good();
            direct.close();
        }
        std::error_code ec;
        std::filesystem::remove(temp, ec);
        return ok;
    }

    bool ClearSavedKey()
    {
        std::error_code ec;
        const std::filesystem::path path = runtime_paths::ConfigsDirectory() / L"key.dat";
        std::filesystem::remove(path, ec);
        return !ec || !std::filesystem::exists(path, ec);
    }

    ValidationResult ValidateKey(const std::string& raw_key, const std::string& hwid)
    {
        const std::string normalized = NormalizeKey(raw_key);
        if (!IsValidKeyFormat(normalized))
        {
            return MakeFailure("invalid_key",
                "Format serial key tidak valid. Gunakan format " + KeyPrefix() + "-XXXX-XXXX.",
                normalized, hwid);
        }
        if (!IsValidHwid(hwid))
            return MakeFailure("bad_hwid", "HWID perangkat tidak valid.", normalized, hwid);

        const ServerEndpoint endpoint = ResolveEndpoint();
        if (!endpoint.valid)
            return MakeFailure("invalid_url", endpoint.error, normalized, hwid);

        nlohmann::json request_json;
        request_json["key"] = normalized;
        request_json["hwid"] = hwid;
        const std::string payload = request_json.dump();

        const std::wstring request_path = endpoint.base_path + Utf8ToWide(kValidatePath);

        WinHttpHandle session(WinHttpOpen(kUserAgent, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
            WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
        if (!session)
        {
            return MakeFailure("network_error",
                DescribeWinHttpFailure(GetLastError()), normalized, hwid);
        }
        WinHttpSetTimeouts(session.get(), 3000, 3000, 5000, 8000);

        WinHttpHandle connection(WinHttpConnect(session.get(), endpoint.host.c_str(), endpoint.port, 0));
        if (!connection)
        {
            return MakeFailure("network_error",
                DescribeWinHttpFailure(GetLastError()), normalized, hwid);
        }

        const DWORD request_flags = endpoint.secure ? WINHTTP_FLAG_SECURE : 0;
        WinHttpHandle request(WinHttpOpenRequest(connection.get(), L"POST", request_path.c_str(),
            nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, request_flags));
        if (!request)
        {
            return MakeFailure("network_error",
                DescribeWinHttpFailure(GetLastError()), normalized, hwid);
        }

        // The API endpoint must answer directly; never follow redirects.
        DWORD redirect_policy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
        if (!WinHttpSetOption(request.get(), WINHTTP_OPTION_REDIRECT_POLICY,
                &redirect_policy, sizeof(redirect_policy)))
        {
            return MakeFailure("network_error",
                DescribeWinHttpFailure(GetLastError()), normalized, hwid);
        }

        SharedWinHttpHandle request_handle(request.release());
        DeadlineWatchdog deadline(request_handle, std::chrono::milliseconds(kTotalRequestTimeoutMs));

        auto make_network_failure = [&](DWORD error) -> ValidationResult {
            const bool timed_out = deadline.TimedOut() || error == ERROR_WINHTTP_TIMEOUT;
            if (timed_out)
            {
                return MakeFailure("timeout",
                    DescribeWinHttpFailure(ERROR_WINHTTP_TIMEOUT), normalized, hwid);
            }
            return MakeFailure("network_error",
                DescribeWinHttpFailure(error), normalized, hwid);
        };

        const BOOL sent = WinHttpSendRequest(request_handle.get(), kRequestHeaders,
            static_cast<DWORD>(-1), const_cast<char*>(payload.data()),
            static_cast<DWORD>(payload.size()), static_cast<DWORD>(payload.size()), 0);
        if (!sent || !WinHttpReceiveResponse(request_handle.get(), nullptr))
            return make_network_failure(GetLastError());

        DWORD status = 0;
        DWORD status_size = sizeof(status);
        if (!WinHttpQueryHeaders(request_handle.get(),
                WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                WINHTTP_HEADER_NAME_BY_INDEX, &status, &status_size, WINHTTP_NO_HEADER_INDEX))
        {
            const DWORD error = GetLastError();
            if (deadline.TimedOut() || error == ERROR_WINHTTP_TIMEOUT)
                return make_network_failure(error);
            return MakeFailure("bad_response",
                "Terjadi kesalahan saat menghubungi server lisensi.", normalized, hwid);
        }

        std::string response_body;
        for (;;)
        {
            DWORD available = 0;
            if (!WinHttpQueryDataAvailable(request_handle.get(), &available))
                return make_network_failure(GetLastError());
            if (available == 0)
                break;
            if (response_body.size() + static_cast<size_t>(available) > kMaxResponseBytes)
            {
                return MakeFailure("bad_response",
                    "Respons server lisensi tidak valid.", normalized, hwid);
            }
            std::string chunk(static_cast<size_t>(available), '\0');
            DWORD read = 0;
            if (!WinHttpReadData(request_handle.get(), chunk.data(), available, &read))
                return make_network_failure(GetLastError());
            if (read == 0)
                break;
            response_body.append(chunk.data(), static_cast<size_t>(read));
        }

        deadline.Stop();
        if (deadline.TimedOut())
            return make_network_failure(ERROR_WINHTTP_TIMEOUT);

        if (response_body.empty())
        {
            if (status != 200)
            {
                return MakeFailure("http_error",
                    "Terjadi kesalahan pada server lisensi.", normalized, hwid);
            }
            return MakeFailure("bad_response",
                "Respons server lisensi tidak valid.", normalized, hwid);
        }

        nlohmann::json root;
        try
        {
            root = nlohmann::json::parse(response_body);
        }
        catch (...)
        {
            if (status != 200)
            {
                return MakeFailure("http_error",
                    "Terjadi kesalahan pada server lisensi.", normalized, hwid);
            }
            return MakeFailure("bad_response",
                "Respons server lisensi tidak valid.", normalized, hwid);
        }

        if (!root.is_object() || !root.contains("success") || !root["success"].is_boolean())
        {
            return MakeFailure(status == 200 ? "bad_response" : "http_error",
                "Respons server lisensi tidak valid.", normalized, hwid);
        }

        if (!root["success"].get<bool>())
        {
            if (!root.contains("code") || !root["code"].is_string() ||
                root["code"].get<std::string>().empty())
            {
                return MakeFailure("bad_response",
                    "Respons server lisensi tidak valid.", normalized, hwid);
            }
            const std::string code = root["code"].get<std::string>();
            std::string server_message;
            if (root.contains("message") && root["message"].is_string())
                server_message = root["message"].get<std::string>();
            ValidationResult result = MakeFailure(code,
                MapFailureMessage(code, server_message, status), normalized, hwid);
            result.server_message = server_message;
            return result;
        }

        if (status != 200)
        {
            return MakeFailure("http_error",
                "Terjadi kesalahan pada server lisensi.", normalized, hwid);
        }

        if (!root.contains("data") || !root["data"].is_object())
        {
            return MakeFailure("bad_response",
                "Respons server lisensi tidak valid.", normalized, hwid);
        }
        const nlohmann::json& data = root["data"];
        if (!data.contains("key") || !data["key"].is_string() ||
            !data.contains("hwid") || !data["hwid"].is_string())
        {
            return MakeFailure("bad_response",
                "Respons server lisensi tidak valid.", normalized, hwid);
        }

        const std::string response_key = NormalizeKey(data["key"].get<std::string>());
        const std::string response_hwid = data["hwid"].get<std::string>();
        if (response_key != normalized || response_hwid != hwid)
        {
            return MakeFailure("bad_response",
                "Data lisensi tidak valid.", normalized, hwid);
        }

        ValidationResult result;
        result.success = true;
        result.code = "ok";
        result.message = "Lisensi valid.";
        result.key = normalized;
        result.hwid = hwid;
        if (root.contains("message") && root["message"].is_string())
            result.server_message = root["message"].get<std::string>();

        auto read_optional_timestamp = [&data](const char* name, std::string& out) -> bool {
            if (!data.contains(name) || data[name].is_null())
                return true;
            if (!data[name].is_string())
                return false;
            out = data[name].get<std::string>();
            return true;
        };
        if (!read_optional_timestamp("expires_at", result.expires_at) ||
            !read_optional_timestamp("first_used_at", result.first_used_at) ||
            !read_optional_timestamp("last_seen_at", result.last_seen_at))
        {
            return MakeFailure("bad_response",
                "Respons server lisensi tidak valid.", normalized, hwid);
        }
        return result;
    }

    void SetSession(const ValidationResult& result)
    {
        if (!result.success)
            return;
        std::lock_guard<std::mutex> lock(g_session_mutex);
        g_session.validated = true;
        g_session.key = result.key;
        g_session.hwid = result.hwid;
        g_session.expires_at = result.expires_at;
        g_session.last_seen_at = result.last_seen_at;
        g_session.message = result.message;
    }

    void ClearSession()
    {
        std::lock_guard<std::mutex> lock(g_session_mutex);
        g_session = SessionInfo{};
    }

    SessionInfo GetSession()
    {
        std::lock_guard<std::mutex> lock(g_session_mutex);
        return g_session;
    }
}
