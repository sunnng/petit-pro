#pragma once
#include <cstddef>
#include <cstdint>

// Compile-time string obfuscation. Each OBFS("...") literal is XOR-encrypted at
// compile time with a per-length key, so the plaintext never lands in the module's
// .rdata section. Decryption happens at the point of use into a static buffer
// owned by that single call site.
namespace obf {
    constexpr std::uint8_t kSalt = 0x6Du;

    template<std::size_t N>
    constexpr std::uint8_t key() {
        std::uint8_t k = static_cast<std::uint8_t>((N * 0x9Du) ^ kSalt);
        return k ? k : static_cast<std::uint8_t>(0x3Cu);
    }

    template<std::size_t N, std::uint8_t K>
    struct enc {
        char data[N];
        constexpr enc(const char (&s)[N]) : data{} {
            for (std::size_t i = 0; i < N; ++i)
                data[i] = static_cast<char>(s[i] ^ K);
        }
        const char* dec(char (&out)[N]) const {
            for (std::size_t i = 0; i < N; ++i)
                out[i] = static_cast<char>(data[i] ^ K);
            return out;
        }
    };

    template<std::size_t N>
    constexpr auto make(const char (&s)[N]) { return enc<N, key<N>()>(s); }
}

#define OBFS(str) ([]() -> const char* { \
    constexpr auto e = ::obf::make(str); \
    static char b[sizeof(str)]; \
    return e.dec(b); \
}())
