// Internal stream primitives shared by the DEFLATE and Bloatli encoders.
#pragma once
#include "stream.hpp"

namespace evihcra {
struct Code {
    unsigned value = 0, size = 0;
};
inline std::vector<Code> codes(const std::vector<unsigned> &lengths) {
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
            // Both formats transport little-endian bit fields, including on big-endian hosts.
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
} // namespace evihcra
