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
constexpr std::uint64_t XzSoloBlockHeader = 32;
constexpr std::uint64_t XzSoloStream = 112; // 12 hdr + 32 bh + 16 lzma2 + 32 sha256 + 8 idx + 12 ftr
constexpr std::uint64_t GzipSoloDeflate = 290;
constexpr std::uint64_t GzipSoloMember = 310; // 10 hdr + 2 fhcrc + 290 deflate + 8 crc/isize
constexpr std::uint64_t Bzip2Framing = 14;    // 4-byte BZh9 + 6-byte EOS + 4-byte CRC32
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
std::uint64_t xz_single_stream_size(std::uint64_t n, const EncodingPlan &p) {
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
std::uint64_t xz_single_blocks_limit(std::uint64_t n, std::uint64_t count, std::uint64_t packed) {
    std::uint64_t lo = 1, hi = std::max<std::uint64_t>(1, count);
    while (lo < hi) {
        auto mid = lo + (hi - lo + 1) / 2;
        bool ok = false;
        try {
            xz_single_stream_size(n, EncodingPlan{0, count, 0, 0, packed, mid, 0, 0});
            ok = true;
        } catch (const Error &e) {
            if (e.key != "size_overflow")
                throw;
        }
        if (ok)
            lo = mid;
        else
            hi = mid - 1;
    }
    return lo;
}
EncodingPlan plan_xz_single(std::uint64_t n, double desired, std::uint64_t cap, bool maximize,
                            bool pure) {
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
            xz_single_stream_size(n, p);
            return true;
        } catch (const Error &e) {
            if (e.key != "size_overflow")
                throw;
            return false;
        }
    };
    if (pure)
        return make(least, 0, 1);
    if (maximize) {
        auto packed = packed_limit(n, most);
        return make(most, packed, xz_single_blocks_limit(n, most, packed));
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
        auto size = xz_single_stream_size(n, p);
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
        auto e = std::abs(static_cast<long double>(xz_single_stream_size(n, p)) - wanted);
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
                if (!fits(make(c, mid, x)) || xz_single_stream_size(n, make(c, mid, x)) >= wanted)
                    b = mid;
                else
                    a = mid + 1;
            }
            consider(make(c, a, x));
            if (a)
                consider(make(c, a - 1, x));
        };
        if (wanted > xz_single_stream_size(n, make(most, 0, 1)))
            for (std::uint64_t t = 0; t < 8 && t <= most - least; ++t)
                closest_packed(most - t, 1);
        auto full = packed_limit(n, most);
        auto top = xz_single_blocks_limit(n, most, full);
        if (wanted > xz_single_stream_size(n, make(most, full, 1))) {
            std::uint64_t lo = 1, hi = top;
            while (lo < hi) {
                auto mid = lo + (hi - lo + 1) / 2;
                if (xz_single_stream_size(n, make(most, full, mid)) <= wanted)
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
// MSB-first bit writer for BZip2 streams.
class MsbBitWriter {
  public:
    explicit MsbBitWriter(Sink &output) : output_(output) {}
    void put(std::uint32_t value, unsigned bits) {
        auto mask = bits == 32 ? 0xffffffffull : ((1ull << bits) - 1);
        buffer_ = (buffer_ << bits) | (static_cast<std::uint64_t>(value) & mask);
        count_ += bits;
        while (count_ >= 8) {
            count_ -= 8;
            emit(static_cast<std::uint8_t>(buffer_ >> count_));
            buffer_ &= count_ ? ((1ull << count_) - 1) : 0ull;
        }
    }
    void bitstring(const Bytes &bytes, unsigned bits) {
        unsigned at = 0;
        while (bits >= 8) {
            put(bytes[at++], 8);
            bits -= 8;
        }
        if (bits)
            put(bytes[at] >> (8 - bits), bits);
    }
    std::uint64_t finish() {
        if (count_) {
            emit(static_cast<std::uint8_t>(buffer_ << (8 - count_)));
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
struct Bzip2Table {
    std::vector<Code> codes;
    Bytes delta;
    unsigned delta_bits = 0;
    explicit Bzip2Table(const std::vector<unsigned> &lengths) {
        if (lengths.size() != 258 || kraft(lengths, 20) != (1ull << 20))
            throw Error("internal");
        std::array<unsigned, 21> counts{}, next{};
        for (auto l : lengths) {
            if (l < 1 || l > 20)
                throw Error("internal");
            ++counts[l];
        }
        unsigned code = 0;
        for (unsigned b = 1; b <= 20; ++b) {
            code = (code + counts[b - 1]) << 1;
            next[b] = code;
        }
        codes.reserve(258);
        for (auto l : lengths)
            codes.push_back({next[l]++, l});
        // Shortest monotone delta path (zero +1/-1 oscillation, start_len = lengths[0]).
        VectorSink sink;
        MsbBitWriter writer(sink);
        unsigned cur = lengths[0];
        writer.put(cur, 5);
        delta_bits = 5;
        for (auto l : lengths) {
            while (cur < l) {
                writer.put(2, 2);
                ++cur;
                delta_bits += 2;
            }
            while (cur > l) {
                writer.put(3, 2);
                --cur;
                delta_bits += 2;
            }
            writer.put(0, 1);
            ++delta_bits;
        }
        writer.finish();
        delta = std::move(sink.data);
    }
};
struct Bzip2Tables {
    // Provably globally optimal alternating Kraft-1 "domino-chain" multiset for 258 symbols:
    //   129 lows:  3x6, 121x7, 8, 9, 10, 11, 12  (sum = 915)
    //   129 highs: 13, 128x20                    (sum = 2573)
    //   Kraft sum = 128*2^-20 + 2^-13 + ... + 2^-8 + 121*2^-7 + 3*2^-6 = 1.
    // Pairing 3 endpoint variants with selector = g-1 / g-2 gives an exact,
    // byte-value-independent block length of (420 + 6894 * g) bits for g in 2..6.
    Bzip2Table pass, odd, even, flat;
    Bzip2Tables()
        : pass(make_domino_a(12)), odd(make_domino_a(8)), even(make_domino_b(10)),
          flat(make_flat()) {}

  private:
    static std::vector<unsigned> domino_lows(unsigned omit) {
        std::vector<unsigned> lows{6, 6, 6};
        lows.insert(lows.end(), 121, 7);
        for (unsigned v = 8; v <= 12; ++v)
            lows.push_back(v);
        auto it = std::find(lows.begin(), lows.end(), omit);
        if (it == lows.end())
            throw Error("internal");
        lows.erase(it);
        return lows;
    }
    static std::vector<unsigned> make_domino_a(unsigned low_end) {
        std::vector<unsigned> seq{low_end};
        for (auto l : domino_lows(low_end)) {
            seq.push_back(20);
            seq.push_back(l);
        }
        seq.push_back(13);
        return seq;
    }
    static std::vector<unsigned> make_domino_b(unsigned low_end) {
        std::vector<unsigned> seq{13};
        for (auto l : domino_lows(low_end)) {
            seq.push_back(l);
            seq.push_back(20);
        }
        seq.push_back(low_end);
        return seq;
    }
    static std::vector<unsigned> make_flat() {
        // 256 data symbols (0, 2..256) at length 9, RUNB (1) and EOB (257) at length 2.
        std::vector<unsigned> seq(258, 9);
        seq[1] = seq[257] = 2;
        return seq;
    }
};
const Bzip2Tables &bzip2_tables() {
    static const Bzip2Tables tables;
    return tables;
}
std::uint32_t bzip2_crc32_byte(std::uint8_t byte) {
    std::uint32_t crc = 0xffffffffu ^ (static_cast<std::uint32_t>(byte) << 24);
    for (int i = 0; i < 8; ++i)
        crc = (crc & 0x80000000u) ? ((crc << 1) ^ 0x04c11db7u) : (crc << 1);
    return crc ^ 0xffffffffu;
}
unsigned bzip2_block_bits(unsigned g, bool domino) {
    return domino ? (420u + 6894u * g) : (406u + 306u * g);
}
std::uint64_t bzip2_size(std::uint64_t n, unsigned width, std::uint64_t lower) {
    if (!n)
        return Bzip2Framing;
    if (width < 2 || width > 6 || lower > n)
        throw Error("internal");
    auto low_bits = width > 2 ? bzip2_block_bits(width - 1, true) : bzip2_block_bits(2, false);
    auto high_bits = bzip2_block_bits(width, true);
    auto fat = n - lower;
    std::uint64_t bytes = Bzip2Framing, bits = 0;
    auto add_bits = [&](std::uint64_t count, unsigned size) {
        bytes = add64(bytes, mul64(count / 8, size));
        bits += (count % 8) * size;
    };
    add_bits(lower, low_bits);
    add_bits(fat, high_bits);
    return add64(bytes, (bits + 7) / 8);
}
void encode_deflate_blocks(Reader &reader, std::uint64_t n, const EncodingPlan &plan, Sink &output,
                           const Control &control, Checksums *member_sums = nullptr) {
    if (plan.width < 9 || plan.width > 15 || !plan.blocks ||
        plan.blocks > std::max<std::uint64_t>(1, n))
        throw Error("internal");
    if (plan.lower_blocks > plan.blocks || (plan.lower_blocks && plan.width == 9) ||
        plan.fat_blocks > plan.blocks - plan.lower_blocks || (plan.fat_blocks && plan.width != 15))
        throw Error("internal");
    BitWriter writer(output);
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
            if (member_sums)
                member_sums->update(data, amount);
            for (std::size_t i = 0; i < amount; ++i)
                writer.put(book.literals[data[i]]);
            reader.consume(amount);
            left -= amount;
        }
        writer.put(book.literals[256]);
    }
    if (writer.finish() != plan.packed_size)
        throw Error("internal");
}
} // namespace
std::uint64_t xz_size(std::uint64_t n, const EncodingPlan &p) {
    if (!p.xz_streams)
        return xz_single_stream_size(n, p);
    if (!n || p.xz_streams > n || p.xz_streams > p.blocks || p.xz_streams > p.fat_blocks ||
        p.xz_streams > p.xz_blocks)
        throw Error("internal");
    auto solo = mul64(XzSoloStream, p.xz_streams);
    if (p.xz_streams == n) {
        if (p.blocks != n || p.fat_blocks != n || p.xz_blocks != n)
            throw Error("internal");
        return solo;
    }
    EncodingPlan tail{0, p.blocks - p.xz_streams, 0, 0, p.fat_blocks - p.xz_streams,
                      p.xz_blocks - p.xz_streams, 0, 0};
    if (!tail.blocks || !tail.xz_blocks || tail.xz_blocks > tail.blocks)
        throw Error("internal");
    return add64(solo, xz_single_stream_size(n - p.xz_streams, tail));
}
std::uint64_t gzip_size(std::uint64_t n, const EncodingPlan &p) {
    if (!p.gzip_members)
        return add64(p.packed_size, 18);
    if (!n || p.gzip_members > n || p.gzip_members > p.blocks || p.gzip_members > p.fat_blocks)
        throw Error("internal");
    auto solo_packed = mul64(GzipSoloDeflate, p.gzip_members);
    if (p.packed_size < solo_packed)
        throw Error("internal");
    auto solo_total = mul64(GzipSoloMember, p.gzip_members);
    if (p.gzip_members == n) {
        if (p.blocks != n || p.fat_blocks != n || p.lower_blocks != 0 || p.width != 15 ||
            p.packed_size != solo_packed)
            throw Error("internal");
        return solo_total;
    }
    return add64(solo_total, add64(18, p.packed_size - solo_packed));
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
    if (pure)
        return plan_xz_single(n, desired, cap, false, true);
    auto make_multi = [&](std::uint64_t count, std::uint64_t packed, std::uint64_t blocks,
                          std::uint64_t streams) {
        return EncodingPlan{0, count,  add64(lzma2_size(n, count, packed), blocks - 1),
                            0, packed, blocks, streams, 0};
    };
    if (maximize) {
        auto packed = packed_limit(n, most);
        if (packed == n) {
            EncodingPlan plan{0, n, mul64(LzmaChunk + 1, n), 0, n, n, n, 0};
            xz_size(n, plan);
            return plan;
        }
        auto tail_blocks = xz_single_blocks_limit(n - packed, most - packed, 0);
        auto plan = make_multi(most, packed, add64(packed, tail_blocks), packed);
        xz_size(n, plan);
        return plan;
    }
    auto best = plan_xz_single(n, desired, cap, false, false);
    auto best_size = xz_size(n, best);
    long double wanted = desired;
    long double error = std::abs(static_cast<long double>(best_size) - wanted);
    if (wanted <= static_cast<long double>(best_size))
        return best;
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
        auto max_s = packed_limit(n, most);
        if (!max_s)
            return best;
        auto max_with_streams = [&](std::uint64_t s) {
            if (s == n)
                return EncodingPlan{0, n, mul64(LzmaChunk + 1, n), 0, n, n, n, 0};
            auto tail_packed = max_s - s;
            auto tail_blocks = xz_single_blocks_limit(n - s, most - s, tail_packed);
            return make_multi(most, max_s, add64(s, tail_blocks), s);
        };
        std::uint64_t lo = 1, hi = max_s;
        while (lo < hi) {
            auto mid = lo + (hi - lo + 1) / 2;
            auto cand = max_with_streams(mid);
            if (fits(cand) && static_cast<long double>(xz_size(n, cand)) <= wanted)
                lo = mid;
            else
                hi = mid - 1;
        }
        auto start_s = lo > 2 ? lo - 2 : 1;
        auto end_s = std::min(max_s, lo + 2);
        auto try_streams = [&](std::uint64_t s) {
            if (s == n) {
                consider(EncodingPlan{0, n, mul64(LzmaChunk + 1, n), 0, n, n, n, 0});
                return;
            }
            consider(max_with_streams(s));
            auto solo_bytes = mul64(XzSoloStream, s);
            if (wanted > static_cast<long double>(solo_bytes)) {
                auto rem = static_cast<double>(wanted - static_cast<long double>(solo_bytes));
                auto tail = plan_xz_single(n - s, rem, most - s, false, false);
                consider(EncodingPlan{0, add64(s, tail.blocks),
                                      add64(mul64(LzmaChunk + 1, s), tail.packed_size), 0,
                                      add64(s, tail.fat_blocks), add64(s, tail.xz_blocks), s, 0});
            }
        };
        for (auto s = start_s; s <= end_s; ++s)
            try_streams(s);
        if (max_s > end_s)
            try_streams(max_s);
    } catch (const Error &e) {
        if (e.key != "size_overflow")
            throw;
    }
    return best;
}
EncodingPlan plan_bzip2(std::uint64_t n, double desired, std::uint64_t cap, bool maximize,
                        bool pure) {
    if (!n)
        return EncodingPlan{2, 0, Bzip2Framing, 0, 0};
    if (cap && cap < n)
        throw Error("block_limit");
    if (pure)
        return EncodingPlan{2, n, bzip2_size(n, 2, n), n, 0};
    if (maximize)
        return EncodingPlan{6, n, bzip2_size(n, 6, 0), 0, n};
    EncodingPlan best{};
    long double best_error = std::numeric_limits<long double>::infinity();
    bool found = false;
    for (unsigned width = 2; width <= 6; ++width) {
        std::uint64_t a = 0, b = n;
        while (a < b) {
            auto mid = a + (b - a) / 2;
            bool ok = false;
            std::uint64_t bytes = 0;
            try {
                bytes = bzip2_size(n, width, mid);
                ok = true;
            } catch (const Error &e) {
                if (e.key != "size_overflow")
                    throw;
            }
            if (!ok || static_cast<long double>(bytes) > desired)
                a = mid + 1;
            else
                b = mid;
        }
        for (auto low : {a, a ? a - 1 : 0}) {
            std::uint64_t bytes;
            try {
                bytes = bzip2_size(n, width, low);
            } catch (const Error &e) {
                if (e.key == "size_overflow")
                    continue;
                throw;
            }
            auto err = std::abs(static_cast<long double>(bytes) - static_cast<long double>(desired));
            if (!found || err < best_error) {
                found = true;
                best_error = err;
                best = EncodingPlan{width, n, bytes, low, n - low};
            }
        }
    }
    if (!found)
        throw Error("size_overflow");
    return best;
}
EncodingPlan plan_gzip(std::uint64_t n, double desired, std::uint64_t cap, bool maximize,
                       bool pure) {
    if (!n || pure)
        return plan_deflate(n, desired - 18.0, cap, maximize, pure, true);
    auto maxk = cap ? std::min(n, cap) : n;
    if (maximize) {
        if (maxk == n) {
            EncodingPlan plan{15, n, mul64(GzipSoloDeflate, n), 0, n, 1, 0, n};
            gzip_size(n, plan);
            return plan;
        }
        if (maxk == 1)
            return plan_deflate(n, 0, cap, true, false, true);
        auto m = maxk - 1;
        auto tail_packed = mixed_size(n - m, 15, 1, 0, 1);
        EncodingPlan plan{15, maxk, add64(mul64(GzipSoloDeflate, m), tail_packed), 0, maxk, 1, 0,
                          m};
        gzip_size(n, plan);
        return plan;
    }
    auto best = plan_deflate(n, desired - 18.0, cap, false, false, true);
    auto best_bytes = gzip_size(n, best);
    long double wanted = desired;
    long double error = std::abs(static_cast<long double>(best_bytes) - wanted);
    if (wanted <= static_cast<long double>(best_bytes))
        return best;
    auto max_m = maxk == n ? n : (maxk > 1 ? maxk - 1 : 0);
    if (!max_m)
        return best;
    auto consider = [&](const EncodingPlan &cand) {
        std::uint64_t bytes;
        try {
            bytes = gzip_size(n, cand);
        } catch (const Error &e) {
            if (e.key == "size_overflow")
                return;
            throw;
        }
        auto err = std::abs(static_cast<long double>(bytes) - wanted);
        if (err < error) {
            error = err;
            best = cand;
        }
    };
    auto guess = bounded_count((wanted - static_cast<long double>(best_bytes)) / 20.5L, 1, max_m);
    auto start_m = guess > 2 ? guess - 2 : 1;
    auto end_m = std::min(max_m, guess + 2);
    auto try_members = [&](std::uint64_t m) {
        if (m == n) {
            consider(EncodingPlan{15, n, mul64(GzipSoloDeflate, n), 0, n, 1, 0, n});
            return;
        }
        try {
            auto solo_total = mul64(GzipSoloMember, m);
            auto rem = static_cast<double>(wanted - static_cast<long double>(solo_total)) - 18.0;
            auto tail = plan_deflate(n - m, rem, maxk - m, false, false, true);
            consider(EncodingPlan{tail.width, add64(m, tail.blocks),
                                  add64(mul64(GzipSoloDeflate, m), tail.packed_size),
                                  tail.lower_blocks, add64(m, tail.fat_blocks), 1, 0, m});
        } catch (const Error &e) {
            if (e.key != "size_overflow")
                throw;
        }
    };
    for (auto m = start_m; m <= end_m; ++m)
        try_members(m);
    if (max_m > end_m)
        try_members(max_m);
    return best;
}
Checksums stream_deflate(Source &source, std::uint64_t n, const EncodingPlan &plan, Sink &output,
                         const Control &control) {
    Reader reader(source, n, control);
    encode_deflate_blocks(reader, n, plan, output, control);
    return reader.finish();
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
    auto total = xz_size(n, plan);
    BufferedSink writer(output);
    CountingSink counted(writer);
    Reader reader(source, n, control);
    if (plan.xz_streams) {
        // Standalone 1-byte SHA-256 XZ Streams with a 4-filter chain:
        // x86 BCJ + PowerPC BCJ + SPARC BCJ (4-byte start_offset each) + LZMA2,
        // plus explicit verified Compressed Size (13) and Uncompressed Size (1).
        Bytes solo_flags{0, 0x0a};
        Bytes solo_header{0xfd, '7', 'z', 'X', 'Z', 0};
        append(solo_header, solo_flags);
        le(solo_header, crc32(solo_flags), 4);
        Bytes solo_block{7, 0xc3, 13, 1,
                         0x04, 4, 4, 0, 0, 0,
                         0x05, 4, 4, 0, 0, 0,
                         0x09, 4, 4, 0, 0, 0,
                         0x21, 1, 8,
                         0, 0, 0};
        le(solo_block, crc32(solo_block), 4);
        Bytes solo_index{0, 1, static_cast<std::uint8_t>(XzSoloBlockHeader + LzmaChunk + 1 + 32), 1};
        le(solo_index, crc32(solo_index), 4);
        Bytes solo_footer_body;
        le(solo_footer_body, 1, 4); // (8 / 4) - 1
        append(solo_footer_body, solo_flags);
        Bytes solo_footer;
        le(solo_footer, crc32(solo_footer_body), 4);
        append(solo_footer, solo_footer_body);
        append(solo_footer, std::string("YZ"));
        const std::uint8_t end_and_pad[4] = {0, 0, 0, 0};
        for (std::uint64_t s = 0; s < plan.xz_streams; ++s) {
            control.check();
            if (!reader.available())
                throw Error("internal");
            std::uint8_t byte = *reader.data();
            reader.consume(1);
            counted.bytes(solo_header);
            counted.bytes(solo_block);
            std::uint8_t chunk[LzmaChunk];
            lzma_chunk(byte, true, chunk);
            counted.write(chunk, LzmaChunk);
            counted.write(end_and_pad, 4);
            Sha256 sha;
            if (mbedtls_sha256_update(&sha.ctx, &byte, 1))
                throw Error("crypto");
            Bytes digest(32);
            if (mbedtls_sha256_finish(&sha.ctx, digest.data()))
                throw Error("crypto");
            counted.bytes(digest);
            counted.bytes(solo_index);
            counted.bytes(solo_footer);
        }
    }
    if (plan.xz_streams < n || !n) {
        auto tail_n = n - plan.xz_streams;
        EncodingPlan tail_plan{0, plan.blocks - plan.xz_streams, 0, 0,
                               plan.fat_blocks - plan.xz_streams,
                               plan.xz_blocks - plan.xz_streams, 0, 0};
        Chunks chunks(tail_n, tail_plan);
        auto check = xz_check(tail_plan);
        auto runs = xz_runs(tail_n, tail_plan);
        Bytes flags{0, static_cast<std::uint8_t>(check == 32 ? 0x0a : 0x01)};
        Bytes header{0xfd, '7', 'z', 'X', 'Z', 0};
        append(header, flags);
        le(header, crc32(flags), 4);
        counted.bytes(header);
        // Every Block: one LZMA2 filter, 64 KiB dictionary, no optional size fields.
        Bytes block{2, 0, 0x21, 1, 8, 0, 0, 0};
        le(block, crc32(block), 4);
        for (std::uint64_t j = 0; j < tail_plan.xz_blocks; ++j) {
            auto start = counted.written;
            counted.bytes(block);
            Checksums sums;
            Sha256 sha;
            write_chunks(reader, chunks, j, j + 1 == tail_plan.xz_blocks ? chunks.count : j + 1,
                         counted, control, [&](const std::uint8_t *p, std::size_t k) {
                             if (check == 32) {
                                 if (mbedtls_sha256_update(&sha.ctx, p, k))
                                     throw Error("crypto");
                             } else
                                 sums.update(p, k);
                         });
            counted.bytes(
                Bytes(static_cast<std::size_t>((4 - (counted.written - start) % 4) % 4), 0));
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
        put(vli(tail_plan.xz_blocks));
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
    }
    writer.finish();
    if (counted.written != total)
        throw Error("internal");
    return reader.finish();
}
Checksums stream_bzip2(Source &source, std::uint64_t n, const EncodingPlan &plan, Sink &output,
                       const Control &control) {
    if (!n) {
        if (plan.blocks != 0 || plan.packed_size != Bzip2Framing)
            throw Error("internal");
    } else if (plan.width < 2 || plan.width > 6 || plan.blocks != n || plan.lower_blocks > n ||
               plan.fat_blocks != n - plan.lower_blocks ||
               plan.packed_size != bzip2_size(n, plan.width, plan.lower_blocks)) {
        throw Error("internal");
    }
    MsbBitWriter writer(output);
    Reader reader(source, n, control);
    writer.put(0x425a6839u, 32); // "BZh9"
    std::uint32_t combined_crc = 0;
    const auto &tables = bzip2_tables();
    for (std::uint64_t i = 0; i < n; ++i) {
        control.check();
        if (!reader.available())
            throw Error("internal");
        std::uint8_t byte = *reader.data();
        reader.consume(1);
        auto block_crc = bzip2_crc32_byte(byte);
        combined_crc = ((combined_crc << 1) | (combined_crc >> 31)) ^ block_crc;
        bool is_lower = i < plan.lower_blocks;
        bool domino = !is_lower || plan.width > 2;
        unsigned g = is_lower ? (plan.width > 2 ? plan.width - 1 : 2u) : plan.width;
        writer.put(0x314159u, 24);
        writer.put(0x265359u, 24);
        writer.put(block_crc, 32);
        writer.put(0, 1);  // blockRandomised = 0
        writer.put(0, 24); // origPtr = 0
        writer.put(0xffffu, 16);
        for (int k = 0; k < 16; ++k)
            writer.put(0xffffu, 16);
        writer.put(g, 3);
        writer.put(1, 15); // nSelectors = 1
        unsigned sym = byte ? static_cast<unsigned>(byte) + 1u : 0u;
        if (!domino) {
            writer.put((1u << g) - 2u, g);
            for (unsigned t = 0; t < g; ++t)
                writer.bitstring(tables.flat.delta, tables.flat.delta_bits);
            writer.put(tables.flat.codes[sym].value, tables.flat.codes[sym].size);
            writer.put(tables.flat.codes[257].value, tables.flat.codes[257].size);
        } else if (sym == 0) {
            writer.put((1u << g) - 2u, g);
            for (unsigned t = 0; t < g; ++t)
                writer.bitstring(tables.pass.delta, tables.pass.delta_bits);
            writer.put(tables.pass.codes[0].value, tables.pass.codes[0].size);
            writer.put(tables.pass.codes[257].value, tables.pass.codes[257].size);
        } else if (sym & 1u) {
            writer.put((1u << g) - 2u, g);
            for (unsigned t = 0; t + 1 < g; ++t)
                writer.bitstring(tables.pass.delta, tables.pass.delta_bits);
            writer.bitstring(tables.odd.delta, tables.odd.delta_bits);
            writer.put(tables.odd.codes[sym].value, tables.odd.codes[sym].size);
            writer.put(tables.odd.codes[257].value, tables.odd.codes[257].size);
        } else {
            writer.put((1u << (g - 1)) - 2u, g - 1);
            for (unsigned t = 0; t + 2 < g; ++t)
                writer.bitstring(tables.pass.delta, tables.pass.delta_bits);
            writer.bitstring(tables.even.delta, tables.even.delta_bits);
            writer.bitstring(tables.pass.delta, tables.pass.delta_bits);
            writer.put(tables.even.codes[sym].value, tables.even.codes[sym].size);
            writer.put(tables.even.codes[257].value, tables.even.codes[257].size);
        }
    }
    writer.put(0x177245u, 24);
    writer.put(0x385090u, 24);
    writer.put(combined_crc, 32);
    auto sums = reader.finish();
    if (writer.finish() != plan.packed_size)
        throw Error("internal");
    return sums;
}
Checksums stream_gzip(Source &source, std::uint64_t n, const EncodingPlan &plan, Sink &output,
                      const Control &control) {
    auto total = gzip_size(n, plan);
    Reader reader(source, n, control);
    BufferedSink writer(output);
    CountingSink counted(writer);
    if (plan.gzip_members) {
        Bytes solo_hdr{31, 139, 8, 2, 0, 0, 0, 0, 0, 255};
        le(solo_hdr, crc32(solo_hdr) & 0xffffu, 2); // verified FHCRC
        const auto &fat = fat_book();
        for (std::uint64_t m = 0; m < plan.gzip_members; ++m) {
            control.check();
            if (!reader.available())
                throw Error("internal");
            std::uint8_t byte = *reader.data();
            reader.consume(1);
            counted.bytes(solo_hdr);
            BitWriter bw(counted);
            bw.put(1, 1);
            bw.bitstring(fat.header, fat.header_bits);
            bw.put(fat.literals[byte]);
            bw.put(fat.literals[256]);
            if (bw.finish() != GzipSoloDeflate)
                throw Error("internal");
            Checksums single;
            single.update(&byte, 1);
            Bytes tail;
            le(tail, single.crc32(), 4);
            le(tail, 1, 4);
            counted.bytes(tail);
        }
    }
    if (plan.gzip_members < n || !plan.gzip_members) {
        auto tail_n = n - plan.gzip_members;
        auto tail_packed = plan.packed_size - mul64(GzipSoloDeflate, plan.gzip_members);
        EncodingPlan tail_plan{plan.width, plan.blocks - plan.gzip_members, tail_packed,
                               plan.lower_blocks, plan.fat_blocks - plan.gzip_members};
        counted.bytes({31, 139, 8, 0, 0, 0, 0, 0, 0, 255});
        Checksums tail_sums;
        encode_deflate_blocks(reader, tail_n, tail_plan, counted, control, &tail_sums);
        Bytes tail;
        le(tail, tail_sums.crc32(), 4);
        le(tail, tail_n & 0xffffffffu, 4);
        counted.bytes(tail);
    }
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
Bytes encode_bzip2(const Bytes &input, const EncodingPlan &plan, const Control &control) {
    MemorySource source(input);
    VectorSink sink;
    stream_bzip2(source, input.size(), plan, sink, control);
    return std::move(sink.data);
}
Bytes encode_gzip(const Bytes &input, const EncodingPlan &plan, const Control &control) {
    MemorySource source(input);
    VectorSink sink;
    stream_gzip(source, input.size(), plan, sink, control);
    return std::move(sink.data);
}
} // namespace evihcra
