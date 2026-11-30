// Evihcra's deliberately inefficient, standards-compatible encoding core.
#include "stream.hpp"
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
struct Book {
    std::vector<unsigned> lengths, cl;
    std::vector<Code> literals, meta;
    unsigned overhead = 0, header_bits = 0;
    Bytes header;
    explicit Book(unsigned width) : lengths(256, width), cl(19, 5) {
        lengths.push_back(1);
        for (unsigned i = 2; i < width - 7; ++i)
            lengths.push_back(i);
        std::fill(cl.begin(), cl.begin() + 13, 4);
        literals = codes(lengths);
        meta = codes(cl);
        overhead = 3 + 5 + 5 + 4 + 19 * 3 + 1;
        for (auto n : lengths)
            overhead += meta[n].size;
        overhead += meta[1].size;
        // BFINAL is emitted separately; the remaining header is identical for
        // every real block and can be copied without re-encoding the table.
        VectorSink sink;
        BitWriter writer(sink);
        writer.put(2, 2);
        writer.put(static_cast<unsigned>(lengths.size() - 257), 5);
        writer.put(0, 5);
        writer.put(15, 4);
        constexpr unsigned order[] = {16, 17, 18, 0, 8,  7, 9,  6, 10, 5,
                                      11, 4,  12, 3, 13, 2, 14, 1, 15};
        for (auto symbol : order)
            writer.put(cl[symbol], 3);
        for (auto length : lengths)
            writer.put(meta[length]);
        writer.put(meta[1]);
        writer.finish();
        header_bits = overhead - 2;
        header = std::move(sink.data);
    }
};
const Book &book_for(unsigned width) {
    static const std::array<Book, 7> books{Book(9), Book(10), Book(11), Book(12),
                                          Book(13), Book(14), Book(15)};
    return books.at(width - 9);
}
std::uint64_t encoded_size(std::uint64_t n, unsigned width, std::uint64_t blocks,
                           unsigned overhead) {
    // Compute ceil((n*width + blocks*overhead)/8) without overflowing a
    // temporary bit count when the final byte count remains representable.
    auto bytes = add64(mul64(n / 8, width), mul64(blocks / 8, overhead));
    auto remainder = (n % 8) * width + (blocks % 8) * overhead;
    return add64(bytes, (remainder + 7) / 8);
}
std::uint64_t mixed_size(std::uint64_t n, unsigned width, std::uint64_t blocks,
                         std::uint64_t lower) {
    if (!lower)
        return encoded_size(n, width, blocks, book_for(width).overhead);
    auto low_bytes = mul64(n / blocks, lower) + std::min(n % blocks, lower);
    std::uint64_t bytes = 0, bits = 0;
    auto add_bits = [&](std::uint64_t count, unsigned size) {
        bytes = add64(bytes, mul64(count / 8, size));
        bits += (count % 8) * size;
    };
    add_bits(n - low_bytes, width);
    add_bits(low_bytes, width - 1);
    add_bits(blocks - lower, book_for(width).overhead);
    add_bits(lower, book_for(width - 1).overhead);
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
                          bool pure) {
    auto maxk = n ? (cap ? std::min(n, cap) : n) : 1;
    if (pure)
        maxk = 1;
    if (maximize) {
        const auto &book = book_for(15);
        return {15, maxk, encoded_size(n, 15, maxk, book.overhead)};
    }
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
    if (!found)
        throw Error("size_overflow");
    return best;
}
EncodingPlan plan_lzma2(std::uint64_t n, double desired, std::uint64_t cap, bool maximize,
                        bool pure) {
    if (!n)
        return {0, 0, 1};
    auto least = n / 65536 + (n % 65536 != 0), most = cap ? std::min(n, cap) : n;
    if (most < least)
        throw Error("block_limit");
    auto count = bounded_count((static_cast<long double>(desired) - n - 1) / 3, least, most);
    if (pure)
        count = least;
    else if (maximize)
        count = most;
    return {0, count, add64(add64(n, mul64(3, count)), 1)};
}
Checksums stream_deflate(Source &source, std::uint64_t n, const EncodingPlan &plan, Sink &output,
                         const Control &control) {
    if (plan.width < 9 || plan.width > 15 || !plan.blocks ||
        plan.blocks > std::max<std::uint64_t>(1, n))
        throw Error("internal");
    if (plan.lower_blocks > plan.blocks || (plan.lower_blocks && plan.width == 9))
        throw Error("internal");
    BitWriter writer(output);
    Reader reader(source, n, control);
    auto q = n / plan.blocks, r = n % plan.blocks;
    for (std::uint64_t block = 0; block < plan.blocks; ++block) {
        control.check();
        const auto &book = book_for(plan.width - (block < plan.lower_blocks ? 1 : 0));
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
    Reader reader(source, n, control);
    BufferedSink writer(output);
    std::uint64_t written = 0;
    if (n) {
        if (!plan.blocks || plan.blocks > n)
            throw Error("internal");
        auto q = n / plan.blocks, r = n % plan.blocks;
        if (q + (r ? 1 : 0) > 65536)
            throw Error("internal");
        for (std::uint64_t block = 0; block < plan.blocks; ++block) {
            control.check();
            auto count = q + (block < r ? 1 : 0);
            std::uint8_t header[] = {static_cast<std::uint8_t>(block ? 2 : 1),
                                     static_cast<std::uint8_t>((count - 1) >> 8),
                                     static_cast<std::uint8_t>(count - 1)};
            writer.write(header, 3);
            written = add64(written, 3 + count);
            while (count) {
                auto amount =
                    static_cast<std::size_t>(std::min<std::uint64_t>(count, reader.available()));
                if (!amount)
                    throw Error("internal");
                writer.write(reader.data(), amount);
                reader.consume(amount);
                count -= amount;
            }
        }
    }
    std::uint8_t end = 0;
    writer.write(&end, 1);
    writer.finish();
    if (add64(written, 1) != plan.packed_size)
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
} // namespace evihcra
