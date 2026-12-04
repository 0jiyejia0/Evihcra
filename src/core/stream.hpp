#pragma once
#include "internal.hpp"
#include <array>
#include <fstream>
#include <memory>

namespace evihcra {
constexpr std::size_t StreamBufferSize = 64 * 1024;
class Source {
  public:
    virtual ~Source() = default;
    virtual std::size_t read(std::uint8_t *data, std::size_t capacity) = 0;
};
class Sink {
  public:
    virtual ~Sink() = default;
    virtual void write(const std::uint8_t *data, std::size_t size) = 0;
    virtual void finish() {}
    void bytes(const Bytes &data) {
        write(data.data(), data.size());
    }
};
struct Checksums {
    std::uint64_t bytes = 0;
    std::uint32_t crc = 0xffffffffu;
    std::uint32_t adler_a = 1, adler_b = 0;
    void update(const std::uint8_t *, std::size_t);
    std::uint32_t crc32() const {
        return crc ^ 0xffffffffu;
    }
    std::uint32_t adler32() const {
        return (adler_b << 16) | adler_a;
    }
};
class FileSource final : public Source {
  public:
    FileSource(const Member &, const Control &);
    std::size_t read(std::uint8_t *, std::size_t) override;

  private:
    const Member &member_;
    Control control_;
    std::ifstream file_;
    std::uint64_t read_ = 0;
    bool verified_ = false;
};
class AtomicOutput final : public Sink {
  public:
    AtomicOutput(const fs::path &, const Control &, std::uint64_t max_output = 0);
    ~AtomicOutput();
    AtomicOutput(const AtomicOutput &) = delete;
    AtomicOutput &operator=(const AtomicOutput &) = delete;
    void write(const std::uint8_t *, std::size_t) override;
    void patch(std::uint64_t offset, const Bytes &data);
    std::uint64_t position() const {
        return size_;
    }
    void commit();

  private:
    void close() noexcept;
    void write_all(const std::uint8_t *, std::size_t);
    fs::path output_, temporary_;
    Control control_;
    std::uint64_t limit_, size_ = 0;
    std::intptr_t handle_ = -1;
    bool owned_ = false;
};
class BufferedSink final : public Sink {
  public:
    explicit BufferedSink(Sink &sink) : sink_(sink) {}
    void write(const std::uint8_t *, std::size_t) override;
    void finish() override;

  private:
    Sink &sink_;
    std::array<std::uint8_t, StreamBufferSize> buffer_{};
    std::size_t used_ = 0;
};
Checksums stream_copy(Source &, std::uint64_t size, Sink &, const Control &);
EncodingPlan plan_bloatli(std::uint64_t size, double desired, std::uint64_t max_blocks,
                          bool maximize, bool pure, bool full_trees);
EncodingPlan plan_bloatli_dictionary(Source &, std::uint64_t, EncodingPlan base, double desired,
                                     bool maximize, bool allow_marker, const Control &);
Checksums stream_bloatli(Source &, std::uint64_t size, const EncodingPlan &, Sink &,
                         const Control &);
Checksums stream_deflate(Source &, std::uint64_t size, const EncodingPlan &, Sink &,
                         const Control &);
Checksums stream_lzma2(Source &, std::uint64_t size, const EncodingPlan &, Sink &, const Control &);
// A complete .xz file: stream header, Blocks, Index and footer (one or more concatenated Streams).
Checksums stream_xz(Source &, std::uint64_t size, const EncodingPlan &, Sink &, const Control &);
Checksums stream_bzip2(Source &, std::uint64_t size, const EncodingPlan &, Sink &, const Control &);
// A complete .gz file (single or concatenated RFC 1952 members).
Checksums stream_gzip(Source &, std::uint64_t size, const EncodingPlan &, Sink &, const Control &,
                      std::uint32_t mtime = 0);
std::unique_ptr<Sink> zip_encrypt_sink(Sink &, const std::string &password,
                                       const std::string &method, std::uint32_t crc,
                                       const Control &);
std::unique_ptr<Sink> seven_encrypt_sink(Sink &, const std::string &password, Bytes &properties,
                                         const Control &);
bool linklike(const fs::path &);
std::int64_t file_mtime_unix(const fs::path &);
std::vector<Member> read_document(const Options &, const Control &);
std::unique_ptr<Source> member_source(const Member &, const Control &);
} // namespace evihcra
