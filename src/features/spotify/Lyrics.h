#pragma once
#include <string>
#include <vector>
#include <cstdint>

struct LyricLine {
	int timestamp_ms;
	std::string text;
};

class Lyrics {
public:
	std::vector<LyricLine> lines;
	int current_line = 0;

	auto parse_lrc(const std::string& lrc_data) -> void;
	auto parse_json_response(const std::string& json_str) -> bool;
	auto get_current_line(int position_ms) -> std::string;
	auto has_lyrics() const -> bool { return !lines.empty(); }
	auto progress_in_line(int position_ms) -> float;
};
