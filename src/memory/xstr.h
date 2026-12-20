// xstr.h — lang: C++17, file: xstr.h, target: Windows 10/11 x64
// compile-time XOR string encryption — zero plaintext strings in .rdata
// usage: auto s = XDEC("RobloxPlayerBeta.exe");  s.c_str() lub (std::string)s

#pragma once
#include <array>
#include <string>

namespace xstr_impl {

constexpr uint8_t kKey = 0xC7;

template<size_t N>
struct xbuf {
    std::array<char, N> data{};
    constexpr xbuf(const char (&s)[N]) noexcept {
        for (size_t i = 0; i < N; i++)
            data[i] = static_cast<char>(static_cast<uint8_t>(s[i]) ^ kKey);
    }
};

template<size_t N>
struct decoded {
    char buf[N]{};
    decoded(const xbuf<N>& x) noexcept {
        for (size_t i = 0; i < N; i++)
            buf[i] = static_cast<char>(static_cast<uint8_t>(x.data[i]) ^ kKey);
    }
    ~decoded() noexcept { for (auto& c : buf) c = 0; }
    const char* c_str() const noexcept { return buf; }
    operator std::string() const { return std::string(buf, N - 1); }
};

} // namespace xstr_impl

#define XDEC(s) ([]() noexcept -> xstr_impl::decoded<sizeof(s)> { \
    constexpr xstr_impl::xbuf<sizeof(s)> _x(s); \
    return xstr_impl::decoded<sizeof(s)>(_x); \
}())
