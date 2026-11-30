// Evihcra's deliberately inefficient, standards-compatible encoding core.
#include "stream.hpp"
#include <mbedtls/sha256.h>
#include <cmath>
#include <tuple>

namespace evihcra {
void Control::check() const {
    if (cancelled && cancelled->load())
        throw Error("cancelled");
}
std::string utf8(const fs::path &p) {
    return p.generic_u8string();
}
std::uint32_t crc32(const Bytes &data) {
    Checksums s;
    s.update(data.data(), data.size());
    return s.crc32();
}
std::uint32_t adler32(const Bytes &data) {
    Checksums s;
    s.update(data.data(), data.size());
    return s.adler32();
}
namespace {
struct Code {
    unsigned value = 0, size = 0;
};
std::vector<Code> codes(const std::vector<unsigned> &lengths) {
    std::array<unsigned, 16> counts{}, next{};
    for (auto n : lengths)
        if (n)
            ++counts.at(n);
    unsigned code = 0;
    for (unsigned n = 1; n <= 15; ++n) {
        code = (code + counts[n - 1]) << 1;
        next[n] = code;
    }
    std::vector<Code> result;
    for (auto n : lengths) {
        unsigned value = n ? next[n]++ : 0, reversed = 0;
        for (unsigned j = 0; j < n; ++j) {
            reversed = (reversed << 1) | (value & 1);
            value >>= 1;
        }
        result.push_back({reversed, n});
    }
    return result;
}
class VectorSink final : public Sink {
  public:
    Bytes data;
    void write(const std::uint8_t *p, std::size_t n) override {
        data.insert(data.end(), p, p + n);
    }
};
class MemorySource final : public Source {
  public:
    explicit MemorySource(const Bytes &bytes) : data_(bytes) {}
    std::size_t read(std::uint8_t *destination, std::size_t capacity) override {
        auto n = std::min(capacity, data_.size() - offset_);
        if (n)
            std::memcpy(destination, data_.data() + offset_, n);
        offset_ += n;
        return n;
    }

  private:
    const Bytes &data_;
    std::size_t offset_ = 0;
};
class BitWriter {
  public:
    explicit BitWriter(Sink &output) : output_(output) {}
    void put(std::uint32_t value, unsigned bits) {
        buffer_ |= static_cast<std::uint64_t>(value) << count_;
        count_ += bits;
        while (count_ >= 8) {
            emit(static_cast<std::uint8_t>(buffer_));
            buffer_ >>= 8;
            count_ -= 8;
        }
    }
    void put(Code code) {
        put(code.value, code.size);
    }
    void bitstring(const Bytes &bytes, unsigned bits) {
        unsigned at = 0;
        while (bits >= 32) {
            std::uint32_t value = 0;
            // DEFLATE transports little-endian bit fields, including on big-endian hosts.
            value = static_cast<std::uint32_t>(bytes[at]) |
                    (static_cast<std::uint32_t>(bytes[at + 1]) << 8) |
                    (static_cast<std::uint32_t>(bytes[at + 2]) << 16) |
                    (static_cast<std::uint32_t>(bytes[at + 3]) << 24);
            put(value, 32);
            at += 4;
            bits -= 32;
        }
        while (bits >= 8) {
            put(bytes[at++], 8);
            bits -= 8;
        }
        if (bits)
            put(bytes[at] & ((1u << bits) - 1), bits);
    }
    std::uint64_t finish() {
        if (count_) {
            emit(static_cast<std::uint8_t>(buffer_));
            count_ = 0;
            buffer_ = 0;
        }
        flush();
        return bytes_;
    }

  private:
    void emit(std::uint8_t byte) {
        data_[used_++] = byte;
        if (used_ == data_.size())
            flush();
    }
    void flush() {
        if (used_) {
            output_.write(data_.data(), used_);
            bytes_ = add64(bytes_, used_);
            used_ = 0;
        }
    }
    Sink &output_;
    std::array<std::uint8_t, StreamBufferSize> data_{};
    std::size_t used_ = 0;
    std::uint64_t buffer_ = 0, bytes_ = 0;
    unsigned count_ = 0;
};
std::uint64_t kraft(const std::vector<unsigned> &lengths, unsigned depth) {
    std::uint64_t sum = 0;
    for (auto n : lengths)
        if (n)
            sum += 1ull << (depth - n);
    return sum;
}
struct Book {
    std::vector<unsigned> lengths, distances{1}, cl;
    std::vector<Code> literals, meta;
    unsigned overhead = 0, header_bits = 0;
    Bytes header;
    Book(unsigned width, bool fat) : lengths(256, width), cl(19, 5) {
        if (fat) {
            // The widest RFC 1951 dynamic header around one literal: all 286
            // literal/length and 30 distance code lengths use the 7-bit maximum
            // code-length code (only unused repeat symbols 16-18 are short), and
            // end-of-block also gets a 15-bit code. Every code stays complete.
            lengths.push_back(15);
            const unsigned room = 32768 - 257;
            for (unsigned n = 1; n <= 15; ++n)
                if (room & (1u << (15 - n)))
                    lengths.push_back(n);
            lengths.resize(286, 0);
            distances.assign(30, 5);
            distances[0] = distances[1] = 4;
            std::fill(cl.begin(), cl.begin() + 16, 7);
            cl[16] = 1;
            cl[17] = 2;
            cl[18] = 3;
            if (width != 15 || kraft(distances, 15) != 32768)
                throw Error("internal");
        } else {
            lengths.push_back(1);
            for (unsigned i = 2; i < width - 7; ++i)
                lengths.push_back(i);
            std::fill(cl.begin(), cl.begin() + 13, 4);
        }
        if (kraft(lengths, 15) != 32768 || kraft(cl, 7) != 128)
            throw Error("internal");
        literals = codes(lengths);
        meta = codes(cl);
        overhead = 3 + 5 + 5 + 4 + 19 * 3 + lengths[256];
        for (auto n : lengths)
            overhead += meta[n].size;
        for (auto n : distances)
            overhead += meta[n].size;
        // BFINAL is emitted separately; the remaining header is identical for
        // every real block and can be copied without re-encoding the table.
        VectorSink sink;
        BitWriter writer(sink);
        writer.put(2, 2);
        writer.put(static_cast<unsigned>(lengths.size() - 257), 5);
        writer.put(static_cast<unsigned>(distances.size() - 1), 5);
        writer.put(15, 4);
        constexpr unsigned order[] = {16, 17, 18, 0, 8,  7, 9,  6, 10, 5,
                                      11, 4,  12, 3, 13, 2, 14, 1, 15};
        for (auto symbol : order)
            writer.put(cl[symbol], 3);
        for (auto length : lengths)
            writer.put(meta[length]);
        for (auto length : distances)
            writer.put(meta[length]);
        writer.finish();
        header_bits = overhead - 1 - lengths[256];
        header = std::move(sink.data);
    }
};
const Book &book_for(unsigned width) {
    static const std::array<Book, 7> books{Book(9, false),  Book(10, false), Book(11, false),
                                           Book(12, false), Book(13, false), Book(14, false),
                                           Book(15, false)};
    return books.at(width - 9);
}
const Book &fat_book() {
    static const Book book(15, true);
    return book;
}
std::uint64_t encoded_size(std::uint64_t n, unsigned width, std::uint64_t blocks,
                           unsigned overhead) {
    // Compute ceil((n*width + blocks*overhead)/8) without overflowing a
    // temporary bit count when the final byte count remains representable.
    auto bytes = add64(mul64(n / 8, width), mul64(blocks / 8, overhead));
    auto remainder = (n % 8) * width + (blocks % 8) * overhead;
    return add64(bytes, (remainder + 7) / 8);
}
std::uint64_t mixed_size(std::uint64_t n, unsigned width, std::uint64_t blocks, std::uint64_t lower,
                         std::uint64_t fat = 0) {
    if (!lower && !fat)
        return encoded_size(n, width, blocks, book_for(width).overhead);
    auto low_bytes = lower ? mul64(n / blocks, lower) + std::min(n % blocks, lower) : 0;
    std::uint64_t bytes = 0, bits = 0;
    auto add_bits = [&](std::uint64_t count, unsigned size) {
        bytes = add64(bytes, mul64(count / 8, size));
        bits += (count % 8) * size;
    };
    add_bits(n - low_bytes, width);
    add_bits(blocks - lower - fat, book_for(width).overhead);
    add_bits(fat, fat_book().overhead);
    if (lower) {
        add_bits(low_bytes, width - 1);
        add_bits(lower, book_for(width - 1).overhead);
    }
    return add64(bytes, (bits + 7) / 8);
}
std::uint64_t bounded_count(long double wanted, std::uint64_t least, std::uint64_t most) {
    if (wanted <= static_cast<long double>(least))
        return least;
    if (wanted >= static_cast<long double>(most))
        return most;
    return static_cast<std::uint64_t>(std::round(wanted));
}
class Reader {
  public:
    Reader(Source &source, std::uint64_t size, const Control &control)
        : source_(source), size_(size), control_(control) {}
    const std::uint8_t *data() const {
        return buffer_.data() + at_;
    }
    std::size_t available() {
        if (at_ == used_) {
            control_.check();
            auto request = static_cast<std::size_t>(
                std::min<std::uint64_t>(buffer_.size(), size_ - sums_.bytes));
            if (!request)
                return 0;
            used_ = source_.read(buffer_.data(), request);
            at_ = 0;
            if (!used_ || used_ > request)
                throw Error("source_changed");
            sums_.update(buffer_.data(), used_);
            if (control_.progress)
                control_.progress(sums_.bytes, size_);
        }
        return used_ - at_;
    }
    void consume(std::size_t n) {
        at_ += n;
    }
    Checksums finish() {
        if (sums_.bytes != size_ || at_ != used_)
            throw Error("internal");
        std::uint8_t extra;
        if (source_.read(&extra, 1))
            throw Error("source_changed");
        control_.check();
        return sums_;
    }

  private:
    Source &source_;
    std::uint64_t size_;
    Control control_;
    Checksums sums_;
    std::array<std::uint8_t, StreamBufferSize> buffer_{};
    std::size_t at_ = 0, used_ = 0;
};
} // namespace
EncodingPlan plan_deflate(std::uint64_t n, double desired, std::uint64_t cap, bool maximize,
                          bool pure, bool wide) {
    auto maxk = n ? (cap ? std::min(n, cap) : n) : 1;
    if (pure)
        maxk = 1;
    if (maximize)
        return {15, maxk, mixed_size(n, 15, maxk, 0, wide ? maxk : 0), 0, wide ? maxk : 0};
    EncodingPlan best{};
    auto score = std::make_tuple(std::numeric_limits<long double>::infinity(), UINT64_MAX, 0);
    bool found = false;
    for (unsigned width = 9; width <= 15; ++width) {
        const auto &book = book_for(width);
        long double guess =
            (static_cast<long double>(desired) * 8 - static_cast<long double>(n) * width) /
            book.overhead;
        auto k = bounded_count(guess, 1, maxk);
        std::array<std::uint64_t, 5> choices{1, maxk, k, k > 1 ? k - 1 : 1,
                                             k < maxk ? k + 1 : maxk};
        for (auto count : choices) {
            std::uint64_t bytes;
            try {
                bytes = encoded_size(n, width, count, book.overhead);
            } catch (const Error &error) {
                if (error.key == "size_overflow")
                    continue;
                throw;
            }
            auto candidate = std::make_tuple(std::abs(static_cast<long double>(bytes) - desired),
                                             count, -static_cast<int>(width));
            if (!found || candidate < score) {
                found = true;
                score = candidate;
                best = {width, count, bytes};
            }
        }
    }
    // Mix adjacent valid Huffman books across real blocks. This fills the large
    // gaps between uniform-book plans without empty blocks or extra payload.
    if (!pure && n) {
        for (unsigned width = 10; width <= 15; ++width) {
            auto upper = bounded_count((static_cast<long double>(desired) * 8 -
                                        static_cast<long double>(n) * width) /
                                           book_for(width).overhead, 1, maxk);
            auto lower = bounded_count((static_cast<long double>(desired) * 8 -
                                        static_cast<long double>(n) * (width - 1)) /
                                           book_for(width - 1).overhead, 1, maxk);
            for (auto count : {upper, std::min(maxk, upper + (upper < maxk)), lower,
                               lower > 1 ? lower - 1 : 1}) {
                std::uint64_t a = 0, b = count;
                while (a < b) {
                    auto mid = a + (b - a) / 2;
                    if (static_cast<long double>(mixed_size(n, width, count, mid)) > desired)
                        a = mid + 1;
                    else
                        b = mid;
                }
                for (auto low : {a, a ? a - 1 : 0}) {
                    auto bytes = mixed_size(n, width, count, low);
                    auto candidate = std::make_tuple(
                        std::abs(static_cast<long double>(bytes) - desired), count,
                        -static_cast<int>(width));
                    if (candidate < score) {
                        score = candidate;
                        best = {width, count, bytes, low};
                    }
                }
            }
        }
    }
    // Past the lean books' reach, trade blocks (-1387 bits each) for fat headers
    // (+914 each) over a window of block counts, e.g. (-2, +3) is -32 bits, then
    // trim with width-14 leading blocks (about 5 bits each) to land close.
    if (wide && !pure && n && found) {
        try {
            if (desired > static_cast<long double>(mixed_size(n, 15, maxk, 0))) {
                auto step = fat_book().overhead - book_for(15).overhead;
                for (std::uint64_t t = 0; t <= 32 && t < maxk; ++t) {
                    auto k = maxk - t;
                    auto fat = bounded_count(
                        (static_cast<long double>(desired) - mixed_size(n, 15, k, 0)) * 8 / step, 0,
                        k);
                    for (auto f : {fat, std::min(k, fat + 1)}) {
                        std::uint64_t a = 0, b = k - f;
                        while (a < b) {
                            auto mid = a + (b - a) / 2;
                            if (static_cast<long double>(mixed_size(n, 15, k, mid, f)) > desired)
                                a = mid + 1;
                            else
                                b = mid;
                        }
                        for (auto low : {a, a ? a - 1 : 0}) {
                            auto bytes = mixed_size(n, 15, k, low, f);
                            auto candidate = std::make_tuple(
                                std::abs(static_cast<long double>(bytes) - desired), k, -15);
                            if (candidate < score) {
                                score = candidate;
                                best = {15, k, bytes, low, f};
                            }
                        }
                    }
                }
            }
        } catch (const Error &error) {
            if (error.key != "size_overflow")
                throw;
        }
    }
    if (!found)
        throw Error("size_overflow");
    return best;
}
namespace {
constexpr std::uint64_t StoredChunkMax = 65536;
// One literal after a full LZMA state reset is nine range-coded bits, each in a
// fresh probability-1/2 context, so the flushed range coder always takes 6 bytes
// whatever the byte value. With the 6-byte chunk header a coded byte costs 12.
constexpr std::uint64_t LzmaChunk = 12;
constexpr std::uint8_t LzmaProperties = (2 * 5 + 0) * 9 + 3; // pb=2, lp=0, lc=3
constexpr std::uint64_t XzBlockHeader = 12;
std::uint64_t vli_size(std::uint64_t n) {
    std::uint64_t size = 1;
    while (n >>= 7)
        ++size;
    return size;
}
Bytes vli(std::uint64_t n) {
    if (n > INT64_MAX)
        throw Error("size_overflow");
    Bytes out;
    do {
        auto c = static_cast<std::uint8_t>(n & 127);
        n >>= 7;
        out.push_back(c | (n ? 128 : 0));
    } while (n);
    return out;
}
// LZMA2 chunk layout: `fat_blocks` leading one-byte LZMA chunks, then the
// remaining bytes spread evenly over stored chunks of at most 64 KiB.
struct Chunks {
    std::uint64_t count, packed, q = 0, r = 0;
    Chunks(std::uint64_t n, const EncodingPlan &p) : count(p.blocks), packed(p.fat_blocks) {
        if (packed > count || packed > n)
            throw Error("internal");
        auto stored = count - packed, rest = n - packed;
        if (stored) {
            q = rest / stored;
            r = rest % stored;
        }
        if (stored ? !q || q + (r ? 1 : 0) > StoredChunkMax : rest != 0)
            throw Error("internal");
    }
    std::uint64_t input(std::uint64_t c) const {
        return c < packed ? 1 : q + (c - packed < r ? 1 : 0);
    }
};
std::uint64_t lzma2_size(std::uint64_t n, std::uint64_t count, std::uint64_t packed) {
    return add64(add64(mul64(LzmaChunk, packed), mul64(3, count - packed)), n - packed + 1);
}
// Most one-byte LZMA chunks `count` chunks can hold while the stored rest fits.
std::uint64_t packed_limit(std::uint64_t n, std::uint64_t count) {
    if (count == n)
        return n;
    auto spill = n - count;
    return count - (spill / (StoredChunkMax - 1) + (spill % (StoredChunkMax - 1) != 0));
}
void lzma_chunk(std::uint8_t byte, bool reset_dictionary, std::uint8_t (&out)[LzmaChunk]) {
    out[0] = reset_dictionary ? 0xe0 : 0xc0; // state reset and new properties
    out[1] = out[2] = out[3] = 0;            // unpacked size - 1
    out[4] = LzmaChunk - 7;                  // packed size - 1
    out[5] = LzmaProperties;
    std::uint64_t low = 0;
    std::uint32_t range = 0xffffffffu;
    std::uint8_t cache = 0;
    std::size_t pending = 1, at = 6;
    auto shift = [&] {
        if (low < 0xff000000u || low > 0xffffffffu) {
            auto carry = static_cast<std::uint8_t>(low >> 32);
            auto value = cache;
            do {
                if (at == LzmaChunk)
                    throw Error("internal");
                out[at++] = static_cast<std::uint8_t>(value + carry);
                value = 0xff;
            } while (--pending);
            cache = static_cast<std::uint8_t>(low >> 24);
        }
        ++pending;
        low = (low & 0x00ffffffu) << 8;
    };
    auto bit = [&](unsigned value) {
        auto bound = (range >> 11) * 1024;
        if (value) {
            low += bound;
            range -= bound;
        } else
            range = bound;
        while (range < (1u << 24)) {
            range <<= 8;
            shift();
        }
    };
    bit(0); // is_match = 0: a literal
    for (int i = 7; i >= 0; --i)
        bit((byte >> i) & 1);
    for (int i = 0; i < 5; ++i)
        shift();
    if (at != LzmaChunk)
        throw Error("internal");
}
class CountingSink final : public Sink {
  public:
    explicit CountingSink(Sink &sink) : sink_(sink) {}
    void write(const std::uint8_t *p, std::size_t n) override {
        sink_.write(p, n);
        written = add64(written, n);
    }
    std::uint64_t written = 0;

  private:
    Sink &sink_;
};
// Writes chunks [first, end) as one LZMA2 stream with its end marker.
template <class Seen>
void write_chunks(Reader &reader, const Chunks &chunks, std::uint64_t first, std::uint64_t end,
                  Sink &writer, const Control &control, Seen &&seen) {
    for (auto c = first; c < end; ++c) {
        control.check();
        auto count = chunks.input(c);
        if (c < chunks.packed) {
            if (!reader.available())
                throw Error("internal");
            std::uint8_t chunk[LzmaChunk];
            lzma_chunk(*reader.data(), c == first, chunk);
            seen(reader.data(), 1);
            reader.consume(1);
            writer.write(chunk, LzmaChunk);
            continue;
        }
        std::uint8_t header[] = {static_cast<std::uint8_t>(c == first ? 1 : 2),
                                 static_cast<std::uint8_t>((count - 1) >> 8),
                                 static_cast<std::uint8_t>(count - 1)};
        writer.write(header, 3);
        while (count) {
            auto amount =
                static_cast<std::size_t>(std::min<std::uint64_t>(count, reader.available()));
            if (!amount)
                throw Error("internal");
            seen(reader.data(), amount);
            writer.write(reader.data(), amount);
            reader.consume(amount);
            count -= amount;
        }
    }
    std::uint8_t end_marker = 0;
    writer.write(&end_marker, 1);
}
// xz Blocks 0..x-2 each hold one chunk; the last holds the rest. Leading LZMA
// chunks come first, then stored ones whose first r carry q+1 bytes, so the
// blocks fall into four runs of identical size.
struct XzRun {
    std::uint64_t count, input, data; // data includes the LZMA2 end marker
};
std::array<XzRun, 4> xz_runs(std::uint64_t n, const EncodingPlan &p) {
    Chunks chunks(n, p);
    if (!p.xz_blocks || p.xz_blocks > std::max<std::uint64_t>(1, chunks.count))
        throw Error("internal");
    auto singles = p.xz_blocks - 1;
    auto coded = std::min(singles, chunks.packed), stored = singles - coded;
    auto longer = std::min(stored, chunks.r), shorter = stored - longer;
    auto single_input = add64(coded, add64(mul64(longer, chunks.q + 1), mul64(shorter, chunks.q)));
    auto last_coded = chunks.packed - coded, last_input = n - single_input;
    auto last_stored = chunks.count - chunks.packed - stored;
    auto last_data = add64(add64(mul64(LzmaChunk, last_coded), mul64(3, last_stored)),
                           last_input - last_coded + 1);
    return {{{coded, 1, LzmaChunk + 1},
             {longer, chunks.q + 1, chunks.q + 5},
             {shorter, chunks.q, chunks.q + 4},
             {1, last_input, last_data}}};
}
std::uint64_t xz_check(const EncodingPlan &p) {
    return p.xz_blocks > 1 ? 32 : 4; // SHA-256 or CRC32
}
struct Sha256 {
    mbedtls_sha256_context ctx;
    Sha256() {
        mbedtls_sha256_init(&ctx);
        if (mbedtls_sha256_starts(&ctx, 0))
            throw Error("crypto");
    }
    ~Sha256() {
        mbedtls_sha256_free(&ctx);
    }
};
} // namespace
std::uint64_t xz_size(std::uint64_t n, const EncodingPlan &p) {
    auto check = xz_check(p);
    std::uint64_t blocks = 0, index = 1 + vli_size(p.xz_blocks);
    for (const auto &run : xz_runs(n, p)) {
        if (!run.count)
            continue;
        auto unpadded = add64(XzBlockHeader + check, run.data);
        blocks =
            add64(blocks, mul64(run.count, add64(XzBlockHeader + check, align64(run.data, 4))));
        index = add64(index, mul64(run.count, vli_size(unpadded) + vli_size(run.input)));
    }
    // Backward Size stores (Index size / 4 - 1) in 32 bits: at most 16 GiB.
    if (align64(index, 4) / 4 > 0xffffffffu)
        throw Error("size_overflow");
    // Stream header and footer are 12 bytes each; the Index ends with CRC32.
    return add64(add64(24, blocks), add64(align64(index, 4), 4));
}
EncodingPlan plan_lzma2(std::uint64_t n, double desired, std::uint64_t cap, bool maximize,
                        bool pure, bool wide) {
    if (!n)
        return {0, 0, 1};
    auto least = n / 65536 + (n % 65536 != 0), most = cap ? std::min(n, cap) : n;
    if (most < least)
        throw Error("block_limit");
    auto make = [&](std::uint64_t count, std::uint64_t packed) {
        return EncodingPlan{0, count, lzma2_size(n, count, packed), 0, packed};
    };
    if (pure)
        return make(least, 0);
    if (maximize)
        return make(most, wide ? packed_limit(n, most) : 0);
    auto count = bounded_count((static_cast<long double>(desired) - n - 1) / 3, least, most);
    auto best = make(count, 0);
    auto error = [&](const EncodingPlan &p) {
        return std::abs(static_cast<long double>(p.packed_size) - desired);
    };
    // Past the reach of stored chunks, LZMA-code leading bytes (+8 bytes each)
    // and drop up to seven chunks (-3 each) to land on the exact size.
    if (wide && count == most && desired > static_cast<long double>(best.packed_size)) {
        try {
            for (std::uint64_t t = 0; t < 8 && t <= most - least; ++t) {
                auto c = most - t, limit = packed_limit(n, c);
                auto want = bounded_count(
                    (static_cast<long double>(desired) - lzma2_size(n, c, 0)) / 8, 0, limit);
                for (auto z : {want, std::min(limit, want + 1)}) {
                    auto candidate = make(c, z);
                    if (error(candidate) < error(best))
                        best = candidate;
                }
            }
        } catch (const Error &e) {
            if (e.key != "size_overflow")
                throw;
        }
    }
    return best;
}
EncodingPlan plan_xz(std::uint64_t n, double desired, std::uint64_t cap, bool maximize, bool pure) {
    if (!n)
        return {0, 0, 1};
    auto least = n / 65536 + (n % 65536 != 0), most = cap ? std::min(n, cap) : n;
    if (most < least)
        throw Error("block_limit");
    // packed_bytes counts each Block's own LZMA2 end marker.
    auto make = [&](std::uint64_t count, std::uint64_t packed, std::uint64_t blocks) {
        return EncodingPlan{0, count,  add64(lzma2_size(n, count, packed), blocks - 1),
                            0, packed, blocks};
    };
    auto fits = [&](const EncodingPlan &p) {
        try {
            xz_size(n, p);
            return true;
        } catch (const Error &e) {
            if (e.key != "size_overflow")
                throw;
            return false;
        }
    };
    // The Index must stay within 16 GiB (32-bit Backward Size), which caps the
    // Block count near 8.6e9; the Index only grows with more Blocks.
    auto blocks_limit = [&](std::uint64_t count, std::uint64_t packed) {
        std::uint64_t lo = 1, hi = count;
        while (lo < hi) {
            auto mid = lo + (hi - lo + 1) / 2;
            if (fits(make(count, packed, mid)))
                lo = mid;
            else
                hi = mid - 1;
        }
        return lo;
    };
    if (pure)
        return make(least, 0, 1);
    if (maximize) {
        auto packed = packed_limit(n, most);
        return make(most, packed, blocks_limit(most, packed));
    }
    long double wanted = desired;
    // Stored chunks in one CRC32 Block: replay 0.1.1's fixed point, whose first
    // pass saw an empty stream, so in-reach targets keep its exact layout.
    auto overhead = add64(44, align64(3 + vli_size(n), 4));
    EncodingPlan best{};
    long double error = 0;
    std::uint64_t last = UINT64_MAX;
    for (int pass = 0; pass < 8; ++pass) {
        auto available = desired - static_cast<double>(overhead);
        auto p = make(bounded_count((static_cast<long double>(available) - n - 1) / 3, least, most),
                      0, 1);
        auto size = xz_size(n, p);
        auto e = std::abs(static_cast<long double>(size) - wanted);
        if (!pass || e < error) {
            best = p;
            error = e;
        }
        if (size == last || e == 0)
            break;
        last = size;
        overhead = size - p.packed_size;
    }
    auto consider = [&](const EncodingPlan &p) {
        if (!fits(p))
            return;
        auto e = std::abs(static_cast<long double>(xz_size(n, p)) - wanted);
        if (e < error) {
            error = e;
            best = p;
        }
    };
    try {
        // Then LZMA-coded leading bytes, then one Block per chunk with SHA-256
        // checks, each only past the reach of the previous step. Size grows
        // monotonically with the LZMA-coded count and with the Block count.
        auto closest_packed = [&](std::uint64_t c, std::uint64_t x) {
            std::uint64_t a = 0, b = packed_limit(n, c);
            while (a < b) {
                auto mid = a + (b - a) / 2;
                if (!fits(make(c, mid, x)) || xz_size(n, make(c, mid, x)) >= wanted)
                    b = mid;
                else
                    a = mid + 1;
            }
            consider(make(c, a, x));
            if (a)
                consider(make(c, a - 1, x));
        };
        if (wanted > xz_size(n, make(most, 0, 1)))
            for (std::uint64_t t = 0; t < 8 && t <= most - least; ++t)
                closest_packed(most - t, 1);
        auto full = packed_limit(n, most);
        auto top = blocks_limit(most, full);
        if (wanted > xz_size(n, make(most, full, 1))) {
            std::uint64_t lo = 1, hi = top;
            while (lo < hi) {
                auto mid = lo + (hi - lo + 1) / 2;
                if (xz_size(n, make(most, full, mid)) <= wanted)
                    lo = mid;
                else
                    hi = mid - 1;
            }
            for (auto x = lo; x <= std::min(top, lo + 3); ++x)
                for (std::uint64_t t = 0; t < 8 && t <= most - least && most - t >= x; ++t)
                    closest_packed(most - t, x);
        }
    } catch (const Error &e) {
        if (e.key != "size_overflow")
            throw;
    }
    return best;
}
Checksums stream_deflate(Source &source, std::uint64_t n, const EncodingPlan &plan, Sink &output,
                         const Control &control) {
    if (plan.width < 9 || plan.width > 15 || !plan.blocks ||
        plan.blocks > std::max<std::uint64_t>(1, n))
        throw Error("internal");
    if (plan.lower_blocks > plan.blocks || (plan.lower_blocks && plan.width == 9) ||
        plan.fat_blocks > plan.blocks - plan.lower_blocks || (plan.fat_blocks && plan.width != 15))
        throw Error("internal");
    BitWriter writer(output);
    Reader reader(source, n, control);
    auto q = n / plan.blocks, r = n % plan.blocks;
    auto fat_from = plan.blocks - plan.fat_blocks;
    for (std::uint64_t block = 0; block < plan.blocks; ++block) {
        control.check();
        const auto &book = block >= fat_from
                               ? fat_book()
                               : book_for(plan.width - (block < plan.lower_blocks ? 1 : 0));
        writer.put(block + 1 == plan.blocks, 1);
        writer.bitstring(book.header, book.header_bits);
        auto left = q + (block < r ? 1 : 0);
        while (left) {
            auto amount =
                static_cast<std::size_t>(std::min<std::uint64_t>(left, reader.available()));
            if (!amount)
                throw Error("internal");
            const auto *data = reader.data();
            for (std::size_t i = 0; i < amount; ++i)
                writer.put(book.literals[data[i]]);
            reader.consume(amount);
            left -= amount;
        }
        writer.put(book.literals[256]);
    }
    auto sums = reader.finish();
    if (writer.finish() != plan.packed_size)
        throw Error("internal");
    return sums;
}
Checksums stream_lzma2(Source &source, std::uint64_t n, const EncodingPlan &plan, Sink &output,
                       const Control &control) {
    Chunks chunks(n, plan);
    Reader reader(source, n, control);
    BufferedSink writer(output);
    CountingSink counted(writer);
    write_chunks(reader, chunks, 0, chunks.count, counted, control,
                 [](const std::uint8_t *, std::size_t) {});
    writer.finish();
    if (counted.written != plan.packed_size)
        throw Error("internal");
    return reader.finish();
}
Checksums stream_xz(Source &source, std::uint64_t n, const EncodingPlan &plan, Sink &output,
                    const Control &control) {
    Chunks chunks(n, plan);
    auto total = xz_size(n, plan);
    auto check = xz_check(plan);
    auto runs = xz_runs(n, plan);
    BufferedSink writer(output);
    CountingSink counted(writer);
    Bytes flags{0, static_cast<std::uint8_t>(check == 32 ? 0x0a : 0x01)};
    Bytes header{0xfd, '7', 'z', 'X', 'Z', 0};
    append(header, flags);
    le(header, crc32(flags), 4);
    counted.bytes(header);
    // Every Block: one LZMA2 filter, 64 KiB dictionary, no optional size fields.
    Bytes block{2, 0, 0x21, 1, 8, 0, 0, 0};
    le(block, crc32(block), 4);
    Reader reader(source, n, control);
    for (std::uint64_t j = 0; j < plan.xz_blocks; ++j) {
        auto start = counted.written;
        counted.bytes(block);
        Checksums sums;
        Sha256 sha;
        write_chunks(reader, chunks, j, j + 1 == plan.xz_blocks ? chunks.count : j + 1, counted,
                     control, [&](const std::uint8_t *p, std::size_t k) {
                         if (check == 32) {
                             if (mbedtls_sha256_update(&sha.ctx, p, k))
                                 throw Error("crypto");
                         } else
                             sums.update(p, k);
                     });
        counted.bytes(Bytes(static_cast<std::size_t>((4 - (counted.written - start) % 4) % 4), 0));
        Bytes digest(check);
        if (check == 32) {
            if (mbedtls_sha256_finish(&sha.ctx, digest.data()))
                throw Error("crypto");
        } else {
            digest.clear();
            le(digest, sums.crc32(), 4);
        }
        counted.bytes(digest);
    }
    // The Index lists every Block in order; streamed, since there may be billions.
    Checksums index_sums;
    std::uint64_t index_size = 0;
    auto put = [&](const Bytes &value) {
        index_sums.update(value.data(), value.size());
        counted.bytes(value);
        index_size += value.size();
    };
    put({0});
    put(vli(plan.xz_blocks));
    for (const auto &run : runs) {
        if (!run.count)
            continue;
        auto record = vli(add64(XzBlockHeader + check, run.data));
        append(record, vli(run.input));
        for (std::uint64_t k = 0; k < run.count; ++k) {
            if (!(k & 0xffff))
                control.check();
            put(record);
        }
    }
    put(Bytes(static_cast<std::size_t>((4 - index_size % 4) % 4), 0));
    Bytes tail;
    le(tail, index_sums.crc32(), 4);
    Bytes footer;
    le(footer, index_size / 4, 4);
    append(footer, flags);
    le(tail, crc32(footer), 4);
    append(tail, footer);
    append(tail, std::string("YZ"));
    counted.bytes(tail);
    writer.finish();
    if (counted.written != total)
        throw Error("internal");
    return reader.finish();
}
Bytes encode_deflate(const Bytes &input, const EncodingPlan &plan, const Control &control) {
    MemorySource source(input);
    VectorSink sink;
    stream_deflate(source, input.size(), plan, sink, control);
    return std::move(sink.data);
}
Bytes encode_lzma2(const Bytes &input, const EncodingPlan &plan, const Control &control) {
    MemorySource source(input);
    VectorSink sink;
    stream_lzma2(source, input.size(), plan, sink, control);
    return std::move(sink.data);
}
Bytes encode_xz(const Bytes &input, const EncodingPlan &plan, const Control &control) {
    MemorySource source(input);
    VectorSink sink;
    stream_xz(source, input.size(), plan, sink, control);
    return std::move(sink.data);
}
} // namespace evihcra
