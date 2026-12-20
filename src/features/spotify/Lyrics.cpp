#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winhttp.h>
#pragma comment(lib, "winhttp.lib")

#include "Lyrics.h"
#include <json.hpp>

#include <algorithm>
#include <sstream>
#include <regex>
#include <iomanip>
#include <cwctype>

// ─── HTTP helper (inline, mirrors gelato's http.cxx) ─────────────────────────
static std::vector<uint8_t> http_get(const std::wstring& host, const std::wstring& path)
{
	std::vector<uint8_t> result;
	auto session = WinHttpOpen(L"forsaken/1.0",
		WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
		WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
	if (!session) return result;
	auto conn = WinHttpConnect(session, host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
	if (conn) {
		auto req = WinHttpOpenRequest(conn, L"GET", path.c_str(),
			nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
		if (req) {
			if (WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
				WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
				WinHttpReceiveResponse(req, nullptr))
			{
				DWORD status = 0, ssz = sizeof(status);
				WinHttpQueryHeaders(req,
					WINHTTP_QUERY_FLAG_NUMBER | WINHTTP_QUERY_STATUS_CODE,
					WINHTTP_HEADER_NAME_BY_INDEX, &status, &ssz, WINHTTP_NO_HEADER_INDEX);
				if (status == 200) {
					DWORD avail = 0;
					do {
						avail = 0;
						if (!WinHttpQueryDataAvailable(req, &avail) || !avail) break;
						std::vector<uint8_t> chunk(avail);
						DWORD rd = 0;
						if (!WinHttpReadData(req, chunk.data(), avail, &rd)) break;
						result.insert(result.end(), chunk.begin(), chunk.begin() + rd);
					} while (avail > 0);
				}
			}
			WinHttpCloseHandle(req);
		}
		WinHttpCloseHandle(conn);
	}
	WinHttpCloseHandle(session);
	return result;
}

static std::wstring url_encode_w(const std::wstring& value)
{
	std::wostringstream oss;
	oss << std::hex << std::uppercase;
	for (wchar_t c : value) {
		if (iswalnum(c) || c == '-' || c == '_' || c == '.' || c == '~')
			oss << c;
		else if (c == ' ')
			oss << L'+';
		else
			oss << L'%' << std::setw(2) << static_cast<int>(static_cast<unsigned char>(c));
	}
	return oss.str();
}

// ─── Lyrics impl ─────────────────────────────────────────────────────────────
auto Lyrics::parse_lrc(const std::string& lrc_data) -> void
{
	lines.clear();
	current_line = 0;

	std::istringstream stream(lrc_data);
	std::string line;
	std::regex timestamp_re(R"(\[(\d+):(\d+\.?\d*)\])");

	while (std::getline(stream, line)) {
		std::smatch match;
		std::string::const_iterator it(line.cbegin());
		while (std::regex_search(it, line.cend(), match, timestamp_re)) {
			int   minutes = std::stoi(match[1]);
			float seconds = std::stof(match[2]);
			int   ms      = static_cast<int>((minutes * 60 + seconds) * 1000);

			std::string text = match.suffix().str();
			text.erase(0, text.find_first_not_of(" "));

			lines.push_back({ ms, text });
			it = match.suffix().first;
		}
	}

	std::sort(lines.begin(), lines.end(),
		[](const LyricLine& a, const LyricLine& b) {
			return a.timestamp_ms < b.timestamp_ms;
		});
}

auto Lyrics::parse_json_response(const std::string& json_str) -> bool
{
	try {
		auto json = nlohmann::json::parse(json_str);

		if (json.contains("syncedLyrics") && !json["syncedLyrics"].is_null()) {
			std::string lrc = json["syncedLyrics"];
			if (!lrc.empty()) { parse_lrc(lrc); return true; }
		}

		if (json.contains("plainLyrics") && !json["plainLyrics"].is_null()) {
			std::string plain = json["plainLyrics"];
			if (!plain.empty()) {
				lines.clear(); current_line = 0;
				std::istringstream ss(plain); std::string l; int idx = 0;
				while (std::getline(ss, l))
					if (!l.empty()) lines.push_back({ idx++ * 3000, l });
				return true;
			}
		}
	} catch (...) {}
	return false;
}

auto Lyrics::get_current_line(int position_ms) -> std::string
{
	if (lines.empty()) return {};
	int best = -1;
	for (int i = 0; i < (int)lines.size(); i++) {
		if (lines[i].timestamp_ms <= position_ms) best = i;
		else break;
	}
	if (best >= 0) { current_line = best; return lines[best].text; }
	return lines[0].text;
}

auto Lyrics::progress_in_line(int position_ms) -> float
{
	if (lines.empty() || current_line >= (int)lines.size()) return 0.f;
	int cur  = lines[current_line].timestamp_ms;
	int next = cur + 5000;
	if (current_line + 1 < (int)lines.size())
		next = lines[current_line + 1].timestamp_ms;
	int range = next - cur;
	if (range <= 0) return 1.f;
	return std::clamp(static_cast<float>(position_ms - cur) / range, 0.f, 1.f);
}

// ─── Lyrics fetch (called from spotifyviewer) ─────────────────────────────────
bool Lyrics_fetch(Lyrics& lyr, const std::wstring& artist, const std::wstring& title, int duration_ms)
{
	std::wstring path = L"/api/get?artist_name=" + url_encode_w(artist)
		+ L"&track_name=" + url_encode_w(title)
		+ L"&duration=" + std::to_wstring(duration_ms / 1000);
	auto resp = http_get(L"lrclib.net", path);
	if (resp.empty()) return false;
	return lyr.parse_json_response(std::string(resp.begin(), resp.end()));
}
