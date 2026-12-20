#pragma once

#include <string>

// Client-side serial-key licensing.
//
// Security model:
//   - Every startup validates the key online against POST /api/v1/validate.
//   - Nothing is cached as proof of authorization; failure, timeout, malformed
//     response, or any non-success response denies startup.
//   - key.dat only stores the last validated key for auto-fill in the UI.
namespace license
{
    inline constexpr const char* kDefaultServerUrl = "https://noirwtf.vercel.app";
    inline constexpr const char* kDefaultKeyPrefix = "NOIR";
    inline constexpr const char* kValidatePath = "/api/v1/validate";

    struct ValidationResult
    {
        bool success = false;
        std::string code;            // "ok" or server/local error code
        std::string message;         // user-facing (Indonesian) message
        std::string server_message;  // raw message from server when available
        std::string key;             // normalized key
        std::string hwid;
        std::string expires_at;
        std::string first_used_at;
        std::string last_seen_at;
    };

    struct SessionInfo
    {
        bool validated = false;
        std::string key;
        std::string hwid;
        std::string expires_at;
        std::string last_seen_at;
        std::string message;
    };

    // Compile-time server base URL (NOIR_LICENSE_SERVER_URL), default
    // https://noirwtf.vercel.app. No runtime override is read.
    std::string ServerBaseUrl();

    // Key prefix mirrors the server's KEY_PREFIX env (default NOIR).
    std::string KeyPrefix();

    // Uppercase + strip whitespace, matching normalizeKey() on the server.
    std::string NormalizeKey(const std::string& raw);

    // ^<prefix>-[A-Z0-9]{4}-[A-Z0-9]{4}$
    bool IsValidKeyFormat(const std::string& normalized_key);

    // ^[A-Za-z0-9_-]{8,128}$
    bool IsValidHwid(const std::string& hwid);

    // Lowercase hex SHA-256 of Windows MachineGuid (64 chars), cached.
    // Returns empty when MachineGuid cannot be read or hashed.
    std::string GetHwid();

    // Local key storage used ONLY for auto-fill.
    std::string LoadSavedKey();                     // returns normalized key or empty
    bool SaveSavedKey(const std::string& key);      // accepts only valid-format keys
    bool ClearSavedKey();

    // POST {"key": normalized, "hwid": hwid} to <base>/api/v1/validate.
    // Fail-closed: returns success=false for any transport, protocol, parse,
    // or server rejection.
    ValidationResult ValidateKey(const std::string& raw_key, const std::string& hwid);

    // In-memory validated session for the current run (Settings status only).
    void SetSession(const ValidationResult& result);
    void ClearSession();
    SessionInfo GetSession();
}
