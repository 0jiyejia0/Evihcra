#pragma once
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace evihcra {
using Bytes = std::vector<std::uint8_t>;
namespace fs = std::filesystem;
struct Error : std::runtime_error {
    std::string key;
    explicit Error(std::string code, std::string detail = {})
        : std::runtime_error(detail.empty() ? code : detail), key(std::move(code)) {}
};
struct Options {
    std::vector<fs::path> inputs;
    fs::path output;
    std::string format = "zip";
    std::string codec = "deflate";
    std::string encryption = "none";
    std::string password;
    double target = 300.0;
    double tolerance = -1.0; // percentage points; negative means nearest representable
    bool maximize = false;
    bool pure = false;
    // Zero means no application-imposed cap. Positive values are optional
    // caller-selected limits, not a restriction on supported file sizes.
    std::uint64_t max_blocks = 0;
    std::uint64_t max_input = 0;
    std::uint64_t max_output = 0;
    int bloatli_quality = 11; // 0..11, applies to .br and .tar.br
    // Archive entry modification time: "source" (input file mtime), "now"
    // (system time), "custom" (parse custom_mtime), or "fixed" (1980-01-01 / 0).
    std::string mtime_mode = "source";
    std::string custom_mtime;
    // Target output archive size in bytes (overrides target; mutually exclusive
    // with maximize, pure and non-negative tolerance; CLI also rejects combining
    // with --target). Set size_tolerance to -1 for the nearest representable size.
    std::optional<std::uint64_t> target_size;
    std::int64_t size_tolerance = -1;
};
struct Member {
    fs::path path;
    std::string name;
    std::uint64_t size = 0;
    bool directory = false;
    fs::file_time_type modified{};
    bool zip_source = false;
    std::uint64_t data_offset = 0, compressed_size = 0;
    std::uint32_t expected_crc = 0;
    unsigned source_method = 0;
    std::int64_t source_mtime_unix = 0;
    std::uint16_t source_dos_time = 0, source_dos_date = 33;
    bool has_source_dos = false;
    std::int64_t resolved_mtime_unix = 0;
    std::uint16_t resolved_dos_time = 0, resolved_dos_date = 33;
};
struct EncodingPlan {
    unsigned width = 15;
    std::uint64_t blocks = 1;
    std::uint64_t packed_size = 0;
    std::uint64_t lower_blocks = 0; // leading blocks use width-1, still all nonempty
    // DEFLATE: trailing blocks carry the widest dynamic header (width 15 only).
    // LZMA2: leading one-byte chunks are LZMA-coded instead of stored.
    // DEFLATE/BZip2: trailing one-byte blocks carry the widest header/tables.
    // Brotli: trailing one-byte meta-blocks carry the wide, active trees.
    std::uint64_t fat_blocks = 0;
    std::uint64_t xz_blocks = 1; // xz only; more than one switches the check to SHA-256
    // xz only; leading standalone 1-byte 4-filter (3x BCJ + LZMA2) SHA-256 Streams (112 B each).
    std::uint64_t xz_streams = 0;
    // gzip only; leading standalone 1-byte FHCRC + fat DEFLATE members (310 B each).
    std::uint64_t gzip_members = 0;
    // Brotli only: qualifying wide blocks, in source order.
    std::uint64_t bloatli_dictionary_blocks = 0;
    bool bloatli_full_trees = false;
    unsigned bloatli_window = 16; // RFC 7932 WBITS, shared by size and distance coding
    bool bloatli_end_marker = false; // standalone ISLAST/ISLASTEMPTY after the data
};
struct Plan {
    std::vector<Member> members;
    std::vector<EncodingPlan> streams;
    std::uint64_t source_size = 0;
    std::uint64_t stream_size = 0; // may include TAR framing
    std::uint64_t archive_size = 0;
    double ratio = 0;
    double error = 0;
    bool uses_tar = false;
    bool uses_zip64 = false;
    bool repacked_document = false;
    std::int64_t archive_mtime_unix = 0;
    std::int64_t size_error = 0; // signed archive_size - *target_size when targeting size
};
struct Control {
    std::atomic_bool *cancelled = nullptr;
    std::function<void(std::uint64_t, std::uint64_t)> progress;
    void check() const;
};
struct DecodeResult {
    std::uint64_t input_bytes = 0, output_bytes = 0;
};
// Empty output validates and counts one complete RFC 7932 stream without writing.
DecodeResult decode_bloatli(const fs::path &input, const fs::path &output = {},
                            const Control &control = {}, std::uint64_t max_input = 0,
                            std::uint64_t max_output = 0);
Plan plan_archive(const Options &, const Control & = {});
Plan create_archive(const Options &, const Control & = {});
// Parse an unsigned byte count with optional B, SI (KB..TB), or IEC (K/KiB..T/TiB) suffix.
std::uint64_t parse_byte_size(const std::string &text, bool allow_zero = false);
std::uint32_t crc32(const Bytes &);
std::uint32_t adler32(const Bytes &);
// wide=false keeps to the 0.1.1 templates (no fat headers, no LZMA-coded chunks).
EncodingPlan plan_deflate(std::uint64_t, double desired_bytes, std::uint64_t cap, bool maximize,
                          bool pure, bool wide = true);
EncodingPlan plan_lzma2(std::uint64_t, double desired_bytes, std::uint64_t cap, bool maximize,
                        bool pure, bool wide = true);
// desired_bytes and xz_size() cover the whole .xz file, not only LZMA2 data.
EncodingPlan plan_xz(std::uint64_t, double desired_bytes, std::uint64_t cap, bool maximize,
                     bool pure);
std::uint64_t xz_size(std::uint64_t, const EncodingPlan &);
EncodingPlan plan_bzip2(std::uint64_t, double desired_bytes, std::uint64_t cap, bool maximize,
                        bool pure);
// desired_bytes and gzip_size() cover the whole .gz file (single or concatenated members).
EncodingPlan plan_gzip(std::uint64_t, double desired_bytes, std::uint64_t cap, bool maximize,
                       bool pure);
std::uint64_t gzip_size(std::uint64_t, const EncodingPlan &);
Bytes encode_deflate(const Bytes &, const EncodingPlan &, const Control & = {});
Bytes encode_lzma2(const Bytes &, const EncodingPlan &, const Control & = {});
Bytes encode_xz(const Bytes &, const EncodingPlan &, const Control & = {});
Bytes encode_bzip2(const Bytes &, const EncodingPlan &, const Control & = {});
Bytes encode_gzip(const Bytes &, const EncodingPlan &, const Control & = {});
std::string text(const std::string &key, const std::string &language = "zh");
const std::vector<std::string> &languages();
bool supported_language(const std::string &);
// Normalize a BCP-47 / POSIX locale tag (e.g. "zh-CN", "ja_JP", "en-US") to
// one of languages(); unknown or empty tags fall back to "en".
std::string language_from_locale(const std::string &locale_tag);
std::string language_name(const std::string &);
std::string json_escape(const std::string &);
std::string plan_json(const Plan &, const Options &, bool written);
std::string current_local_time_string();
std::string utf8(const fs::path &);
} // namespace evihcra
