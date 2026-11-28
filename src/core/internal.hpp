#pragma once
#include "evihcra/core.hpp"
#include <algorithm>
#include <cstring>
#include <limits>

namespace evihcra {
inline void append(Bytes &out, const Bytes &value) {
    out.insert(out.end(), value.begin(), value.end());
}
inline void append(Bytes &out, const std::string &value) {
    out.insert(out.end(), value.begin(), value.end());
}
inline void le(Bytes &out, std::uint64_t v, unsigned n) {
    for (unsigned i = 0; i < n; ++i)
        out.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
}
inline std::uint64_t add64(std::uint64_t a, std::uint64_t b) {
    if (b > std::numeric_limits<std::uint64_t>::max() - a)
        throw Error("size_overflow");
    return a + b;
}
inline std::uint64_t mul64(std::uint64_t a, std::uint64_t b) {
    if (b && a > std::numeric_limits<std::uint64_t>::max() / b)
        throw Error("size_overflow");
    return a * b;
}
inline std::uint64_t align64(std::uint64_t n, std::uint64_t alignment) {
    return add64(n, (alignment - n % alignment) % alignment);
}
inline void be32(Bytes &out, std::uint32_t v) {
    for (int i = 3; i >= 0; --i)
        out.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
}
Bytes random_bytes(std::size_t n);
Bytes utf16le(const std::string &);
} // namespace evihcra
