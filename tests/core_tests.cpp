#include "evihcra/core.hpp"
#include <cmath>
#include <iostream>
#include <limits>
#include <fstream>
#include <chrono>
using namespace evihcra;
void check(bool value, const char *message) {
    if (!value)
        throw std::runtime_error(message);
}
template <typename Action>
void check_error(Action action, const char *key, const char *message) {
    try {
        action();
    } catch (const Error &error) {
        check(error.key == key, message);
        return;
    }
    check(false, message);
}
int main() {
    try {
        const std::pair<const char *, std::uint64_t> byte_sizes[] = {
            {"42", 42}, {"42B", 42}, {"1kb", 1000}, {"2MB", 2000000},
            {"3Gb", 3000000000}, {"4TB", 4000000000000}, {"1K", 1ull << 10},
            {"1KiB", 1ull << 10}, {"1M", 1ull << 20}, {"1MiB", 1ull << 20},
            {"1G", 1ull << 30}, {"1GiB", 1ull << 30}, {"1T", 1ull << 40},
            {"1TiB", 1ull << 40}, {" \t1.5\v kIb\r\n\f", 1536}, {"0.5MiB", 524288},
            {"10.5MiB", 11010048}, {".5 kB", 500}, {"0.0005KB", 1},
            {"0.00048828125KiB", 1}, {"0.00048828124999999999999999KiB", 0},
            {"0.9999KB", 1000}, {"0", 0}, {"0.0MB", 0}, {"9223372036854775807B", INT64_MAX},
            {"9223372.036854775807TB", INT64_MAX}};
        for (const auto &[input, bytes] : byte_sizes)
            check(parse_byte_size(input, bytes == 0) == bytes, input);
        for (const char *input : {"", " \t", "0", "0.0004KB", "-1KiB", "+1KiB", "1e3",
                                  "10.5B", "10.0", "1.MB", ".MiB", "MB", "1XB", "1ki b",
                                  "1.2.3MB", "1 2MB"})
            check_error([&] { parse_byte_size(input); }, "number", input);
        for (const char *input : {"9223372036854775808", "18446744073709551616B", "9223373TB",
                                  "18446744073709551615KiB", "9223372.0368547758075TB"})
            check_error([&] { parse_byte_size(input); }, "size_overflow", input);
        Bytes sample{'1', '2', '3', '4', '5', '6', '7', '8', '9'};
        check(crc32(sample) == 0xcbf43926, "CRC32 standard check value");
        // System language detection: primary subtag wins, unknown defaults to English.
        check(language_from_locale("zh-CN") == "zh" && language_from_locale("zh_Hans_CN") == "zh" &&
                  language_from_locale("ja-JP") == "ja" && language_from_locale("ko_KR") == "ko" &&
                  language_from_locale("fr-FR.UTF-8") == "fr" && language_from_locale("ru_RU") == "ru" &&
                  language_from_locale("ar-SA") == "ar" && language_from_locale("tr-TR") == "tr" &&
                  language_from_locale("en-US") == "en" && language_from_locale("de-DE") == "en" &&
                  language_from_locale("") == "en",
              "Locale normalization with English fallback");
        check(adler32(sample) == 0x091e01de, "Adler32 independent vector");
        // Maximum: one fat block per byte, 2316 bits each (2286-bit header,
        // 15-bit literal, 15-bit end-of-block).
        auto p = plan_deflate(4096, 0, 4096, true, false);
        check(p.packed_size == 4096 * 2316 / 8 && p.fat_blocks == 4096,
              "Reference maximum stream size");
        check(encode_deflate(Bytes(4096, 42), p).size() == p.packed_size, "Maximum length");
        auto lean = plan_deflate(4096, 4096 * 1402 / 8, 4096, false, false);
        check(lean.packed_size == 717824 && !lean.fat_blocks,
              "Lean books still reach 1402 bits/byte");
        auto beyond = plan_deflate(4096, 1000000, 4096, false, false);
        check(beyond.fat_blocks && beyond.packed_size == 1000000 &&
                  encode_deflate(Bytes(4096, 7), beyond).size() == 1000000,
              "Fat blocks land exactly past the lean reach");
        auto l = plan_lzma2(4096, 0, 4096, true, false);
        check(l.packed_size == 12 * 4096 + 1 && l.fat_blocks == 4096, "LZMA2 maximum length");
        check(encode_lzma2(Bytes(4096, 9), l).size() == l.packed_size, "LZMA2 maximum encodes");
        auto stored = encode_lzma2({0, 1, 255}, EncodingPlan{0, 3, 13});
        check(stored == Bytes({1, 0, 0, 0, 2, 0, 0, 1, 2, 0, 0, 255, 0}),
              "Nonempty LZMA2 chunk structure");
        auto packed = encode_lzma2({0, 1, 255}, plan_lzma2(3, 0, 3, true, false));
        check(packed.size() == 37 && packed[0] == 0xe0 && packed[12] == 0xc0 &&
                  packed[24] == 0xc0 && packed[4] == 5 && packed[5] == 93 && packed[6] == 0 &&
                  packed[36] == 0,
              "One-byte LZMA chunk structure");
        for (unsigned value = 0; value < 256; ++value)
            check(encode_lzma2({static_cast<std::uint8_t>(value)}, plan_lzma2(1, 0, 1, true, false))
                          .size() == 13,
                  "LZMA chunk size is independent of the byte");
        auto x = plan_xz(4096, 0, 4096, true, false);
        check(x.xz_blocks == 4096 && x.fat_blocks == 4096 && x.xz_streams == 4096 &&
                  xz_size(4096, x) == 4096 * 112,
              "xz maximum: one 4-filter SHA-256 Stream per byte");
        auto xz = encode_xz(Bytes(4096, 3), x);
        check(xz.size() == xz_size(4096, x) && xz[7] == 0x0a, "xz maximum encodes with SHA-256");
        auto single = plan_xz(4096, 4096 * 2, 4096, false, false);
        check(single.xz_blocks == 1 && !single.fat_blocks && !single.xz_streams &&
                  encode_xz(Bytes(4096, 1), single)[7] == 1,
              "Low xz targets keep one CRC32 Block");
        auto mid_xz = plan_xz(4096, 4096 * 30, 0, false, false);
        check(!mid_xz.xz_streams && mid_xz.xz_blocks > 1,
              "Targets within 6200% keep single-stream multi-block xz");
        for (double want : {4096.0 * 9, 4096.0 * 30, 4096.0 * 90})
            check(
                std::abs(static_cast<double>(xz_size(4096, plan_xz(4096, want, 0, false, false))) -
                         want) <= 2,
                "xz targets land within two bytes");
        auto gz_max = plan_gzip(4096, 0, 4096, true, false);
        check(gz_max.gzip_members == 4096 && gzip_size(4096, gz_max) == 4096 * 310 &&
                  encode_gzip(Bytes(4096, 5), gz_max).size() == 4096 * 310,
              "gzip maximum: concatenated 1-byte FHCRC+fat members (310 B/B)");
        auto gz_in_reach = plan_gzip(4096, 4096 * 250, 0, false, false);
        check(!gz_in_reach.gzip_members &&
                  std::abs(static_cast<double>(gzip_size(4096, gz_in_reach)) - 4096.0 * 250) <= 2,
              "gzip targets within 28950% keep a single member");
        auto gz_beyond = plan_gzip(4096, 4096 * 300, 0, false, false);
        check(gz_beyond.gzip_members > 0 &&
                  std::abs(static_cast<double>(gzip_size(4096, gz_beyond)) - 4096.0 * 300) <= 2 &&
                  encode_gzip(Bytes(4096, 6), gz_beyond).size() == gzip_size(4096, gz_beyond),
              "gzip targets past 28950% land within two bytes");
        // BZip2: exact byte-value-independent domino-chain (6 tables = 5223 B/B) and flat (pure).
        check(encode_bzip2({}, plan_bzip2(0, 0, 0, true, false)).size() == 14, "Empty BZip2 stream");
        for (unsigned value = 0; value < 256; ++value)
            check(encode_bzip2({static_cast<std::uint8_t>(value)},
                               plan_bzip2(1, 0, 1, true, false))
                          .size() == 14 + 5223,
                  "BZip2 1-byte domino block size is independent of the byte");
        auto bz_max = plan_bzip2(64, 0, 64, true, false);
        check(bz_max.width == 6 && bz_max.fat_blocks == 64 &&
                  bz_max.packed_size == 14 + 64 * 5223 &&
                  encode_bzip2(Bytes(64, 11), bz_max).size() == bz_max.packed_size,
              "BZip2 maximum length (5223 B/B)");
        auto bz_pure = plan_bzip2(64, 0, 64, false, true);
        check(bz_pure.width == 2 && bz_pure.lower_blocks == 64 &&
                  bz_pure.packed_size == 14 + (64 * 1018 + 7) / 8 &&
                  encode_bzip2(Bytes(64, 12), bz_pure).size() == bz_pure.packed_size,
              "BZip2 pure flat length");
        auto bz_mid = plan_bzip2(64, 64 * 2000, 0, false, false);
        check(encode_bzip2(Bytes(64, 13), bz_mid).size() == bz_mid.packed_size,
              "BZip2 mid-range target encodes to exact planned size");
        const auto huge_bzip2_input = 1ull << 51;
        const auto bz_at_limit = plan_bzip2(huge_bzip2_input, static_cast<double>(INT64_MAX),
                                           0, false, false);
        check(bz_at_limit.packed_size <= static_cast<std::uint64_t>(INT64_MAX) &&
                  bz_at_limit.packed_size > huge_bzip2_input,
              "BZip2 plan near INT64_MAX stays within the signed size limit");
        check(encode_lzma2({}, plan_lzma2(0, 0, 1, false, false)) == Bytes{0}, "Empty LZMA2 EOS");
        const auto large = (1ull << 32) + 257;
        auto unlimited = plan_deflate(large, 0, 0, true, false);
        check(unlimited.blocks == large, "No default block cap beyond 4 GiB");
        check(unlimited.packed_size == (large * 2316 + 7) / 8, "64-bit maximum planning");
        auto large_lzma = plan_lzma2(large, 0, 0, true, false);
        check(large_lzma.blocks == large && large_lzma.packed_size == 12 * large + 1,
              "LZMA2 large-file planning has no input cap");
        auto large_xz = plan_xz(large, 0, 0, true, false);
        check(large_xz.xz_streams == large && xz_size(large, large_xz) == 112 * large,
              "xz large-file planning has no input cap");
        auto large_bz = plan_bzip2(large, 0, 0, true, false);
        check(large_bz.blocks == large && large_bz.packed_size == 14 + 5223 * large,
              "BZip2 large-file planning has no input cap");
        // Multi-stream xz bypasses the single-stream 16 GiB Index cap on maximize,
        // while an oversized single-stream Index is still refused instead of wrapping.
        auto huge = 1ull << 33;
        auto huge_xz = plan_xz(huge, 0, 0, true, false);
        check(huge_xz.xz_streams == huge && xz_size(huge, huge_xz) == 112 * huge,
              "Multi-stream xz maximize scales past 16 GiB Index limit");
        EncodingPlan wrapped{0, huge, 0, 0, huge, huge, 0, 0};
        bool refused = false;
        try {
            xz_size(huge, wrapped);
        } catch (const Error &e) {
            refused = e.key == "size_overflow";
        }
        check(refused, "Single-stream xz Index beyond 16 GiB is refused");
        auto vast = 1ull << 61;
        auto vast_size = xz_size(vast, plan_xz(vast, vast * 1.5, 0, false, false));
        check(vast_size > vast / 2 * 3 - 4096 && vast_size < vast / 2 * 3 + 4096,
              "xz planning near 2^61 bytes still works");
        auto multi = plan_xz(3000, 90000, 0, false, false);
        check(multi.xz_blocks > 1 &&
                  multi.packed_size == 12 * multi.fat_blocks +
                                           3 * (multi.blocks - multi.fat_blocks) + 3000 -
                                           multi.fat_blocks + multi.xz_blocks,
              "xz packed bytes count one end marker per Block");
        bool overflow = false;
        try {
            plan_deflate(std::numeric_limits<std::uint64_t>::max(), 0, 0, true, false);
        } catch (const Error &e) {
            overflow = e.key == "size_overflow";
        }
        check(overflow, "Unrepresentable sizes fail instead of wrapping");
        std::atomic_bool cancel{true};
        bool stopped = false;
        try {
            encode_deflate(sample, plan_deflate(9, 30, 100, false, false), {&cancel, {}});
        } catch (const Error &e) {
            stopped = e.key == "cancelled";
        }
        check(stopped, "Cancellation stops encoder");
        auto directory =
            fs::canonical(fs::temp_directory_path()) /
            fs::path("evihcra-core-" +
                     std::to_string(
                         std::chrono::high_resolution_clock::now().time_since_epoch().count()));
        fs::create_directory(directory);
        struct Cleanup {
            fs::path path;
            ~Cleanup() {
                std::error_code error;
                fs::remove_all(path, error);
            }
        } cleanup{directory};
        auto source = directory / "source.bin";
        {
            std::ofstream file(source, std::ios::binary);
            std::string data(256 * 1024, 'x');
            file.write(data.data(), data.size());
        }
        Options options;
        options.inputs = {source};
        options.output = directory / "changed.zip";
        bool mutated = false, detected = false;
        Control changing{nullptr, [&](std::uint64_t, std::uint64_t) {
                             if (!mutated) {
                                 mutated = true;
                                 std::ofstream file(source, std::ios::binary | std::ios::app);
                                 file.put('y');
                             }
                         }};
        try {
            create_archive(options, changing);
        } catch (const Error &e) {
            detected = e.key == "source_changed";
        }
        check(mutated && detected && !fs::exists(options.output),
              "Source changes reject the partial archive");
        for (const auto &item : fs::directory_iterator(directory))
            check(item.path() == source, "Source-change failure leaves no temporary output");
        options.output = directory / "cancelled.zip";
        cancel = false;
        stopped = false;
        Control cancel_later{&cancel, [&](std::uint64_t, std::uint64_t) { cancel = true; }};
        try {
            create_archive(options, cancel_later);
        } catch (const Error &e) {
            stopped = e.key == "cancelled";
        }
        check(stopped && !fs::exists(options.output),
              "Cancellation removes partially written archive");
        for (const auto &item : fs::directory_iterator(directory))
            check(item.path() == source, "Cancellation leaves no temporary output");
        Options by_size;
        by_size.inputs = {source};
        by_size.output = directory / "target.zip";
        by_size.target_size = parse_byte_size("1MiB");
        by_size.size_tolerance = 0;
        const auto preview = plan_archive(by_size);
        check(preview.archive_size == *by_size.target_size && preview.size_error == 0 &&
                  preview.ratio == static_cast<double>(preview.archive_size) * 100 / preview.source_size &&
                  !fs::exists(by_size.output),
              "Byte-size ZIP plan hits the target without writing");
        const auto written = create_archive(by_size);
        check(written.archive_size == preview.archive_size && written.size_error == 0 &&
                  fs::file_size(by_size.output) == preview.archive_size,
              "Byte-size ZIP creation matches its plan");

        by_size.output = directory / "strict-size.zip";
        by_size.target_size = 1;
        check_error([&] { create_archive(by_size); }, "tolerance", "Reject impossible byte target");
        check(!fs::exists(by_size.output), "Byte tolerance failure leaves no output");
        by_size.size_tolerance = -1;
        check(plan_archive(by_size).size_error > 0, "A low byte target yields a positive error");
        by_size.target_size = INT64_MAX;
        const auto high = plan_archive(by_size);
        check(high.size_error == static_cast<std::int64_t>(high.archive_size) - INT64_MAX,
              "An unreachable high byte target yields an exact negative error");

        auto make_sparse_inputs = [&](const std::string &prefix, int count, std::uint64_t bytes,
                                      std::error_code &ec) -> std::vector<fs::path> {
            ec.clear();
            std::vector<fs::path> inputs;
            const auto width = std::to_string(count - 1).size();
            for (int i = 0; i < count; ++i) {
                const auto index = std::to_string(i);
                const auto path = directory / (prefix + std::string(width - index.size(), '0') + index + ".bin");
                check(static_cast<bool>(std::ofstream(path, std::ios::binary)), "Create sparse source");
                fs::resize_file(path, bytes, ec);
                if (ec)
                    return {};
                inputs.push_back(path);
            }
            return inputs;
        };
        auto make_empty_inputs = [&](const std::string &prefix, int count) {
            std::vector<fs::path> inputs;
            for (int i = 0; i < count; ++i) {
                const auto path = directory / (prefix + std::to_string(i) + ".bin");
                check(static_cast<bool>(std::ofstream(path, std::ios::binary)), "Create empty source");
                inputs.push_back(path);
            }
            return inputs;
        };
        auto check_max_target = [](const Options &options, const std::error_code &ec, const char *message) {
            if (ec) {
                std::cout << "Skipped " << message << " (" << ec.message() << ")\n";
                return;
            }
            const auto plan = plan_archive(options);
            check(plan.archive_size <= static_cast<std::uint64_t>(INT64_MAX) &&
                      plan.size_error <= 0 && plan.size_error >= -1000000,
                  message);
        };

        std::error_code bz2_ec;
        Options huge_bzip2;
        huge_bzip2.output = directory / "huge.bz2";
        huge_bzip2.format = "bz2";
        huge_bzip2.target_size = INT64_MAX;
        huge_bzip2.inputs = make_sparse_inputs("bz", 1, huge_bzip2_input, bz2_ec);
        check_max_target(huge_bzip2, bz2_ec, "BZip2 archive plan for a 2 PiB source stays near INT64_MAX");

        std::error_code huge_zip_ec;
        Options huge_zip;
        huge_zip.output = directory / "huge.zip";
        huge_zip.format = "zip";
        huge_zip.target_size = INT64_MAX;
        huge_zip.inputs = make_sparse_inputs("z", 4, (1ull << 53) - 1, huge_zip_ec);
        const auto huge_zip_empty = make_empty_inputs("ze", 5);
        huge_zip.inputs.insert(huge_zip.inputs.end(), huge_zip_empty.begin(), huge_zip_empty.end());
        check_max_target(huge_zip, huge_zip_ec, "DEFLATE ZIP plan with four 8 PiB inputs stays near INT64_MAX");

        std::error_code deflate_zip_ec;
        Options max_target;
        max_target.target_size = INT64_MAX;
        max_target.format = "zip";
        max_target.codec = "deflate";
        max_target.output = directory / "max-deflate.zip";
        max_target.inputs = make_sparse_inputs("a", 2, 1ull << 54, deflate_zip_ec);
        const auto deflate_zip_empty = make_empty_inputs("ae", 7);
        max_target.inputs.insert(max_target.inputs.end(), deflate_zip_empty.begin(), deflate_zip_empty.end());
        check_max_target(max_target, deflate_zip_ec,
                         "DEFLATE ZIP plan with two 16 PiB inputs and seven empty files stays near INT64_MAX");

        std::error_code deflate_7z_ec;
        max_target.format = "7z";
        max_target.output = directory / "max-deflate.7z";
        max_target.inputs = make_sparse_inputs("a", 2, 1ull << 54, deflate_7z_ec);
        const auto deflate_7z_empty = make_empty_inputs("ae", 19);
        max_target.inputs.insert(max_target.inputs.end(), deflate_7z_empty.begin(), deflate_7z_empty.end());
        check_max_target(max_target, deflate_7z_ec,
                         "DEFLATE 7z plan with two 16 PiB inputs and 19 empty files stays near INT64_MAX");

        std::error_code bzip2_zip_ec;
        max_target.format = "zip";
        max_target.codec = "bzip2";
        max_target.output = directory / "max-bzip2.zip";
        max_target.inputs = make_sparse_inputs("p", 2, (1ull << 52) + 2, bzip2_zip_ec);
        check_max_target(max_target, bzip2_zip_ec,
                         "BZip2 ZIP plan with two 4 PiB plus 2 byte inputs stays near INT64_MAX");

        std::error_code single_bzip2_zip_ec;
        max_target.output = directory / "max-single-bzip2.zip";
        max_target.inputs = make_sparse_inputs("s", 1, (1ull << 53) + 1, single_bzip2_zip_ec);
        const auto single_bzip2_zip_empty = make_empty_inputs("se", 3);
        max_target.inputs.insert(max_target.inputs.end(), single_bzip2_zip_empty.begin(), single_bzip2_zip_empty.end());
        check_max_target(max_target, single_bzip2_zip_ec,
                         "BZip2 ZIP plan with one 8 PiB plus 1 byte input and three empty files stays near INT64_MAX");

        std::error_code many_bzip2_zip_ec;
        max_target.output = directory / "many-bzip2.zip";
        max_target.inputs = make_sparse_inputs("b", 200, 362411474925523ull, many_bzip2_zip_ec);
        check_max_target(max_target, many_bzip2_zip_ec,
                         "BZip2 ZIP plan with 200 inputs stays near INT64_MAX");

        std::error_code many_bzip2_7z_ec;
        max_target.format = "7z";
        max_target.output = directory / "many-bzip2.7z";
        max_target.inputs = make_sparse_inputs("b", 200, 362411474925523ull, many_bzip2_7z_ec);
        check_max_target(max_target, many_bzip2_7z_ec,
                         "BZip2 7z plan with 200 inputs stays near INT64_MAX");

        std::error_code many_deflate_zip_ec;
        max_target.format = "zip";
        max_target.codec = "deflate";
        max_target.output = directory / "many-deflate.zip";
        max_target.inputs = make_sparse_inputs("d", 600, 13664254869414142ull, many_deflate_zip_ec);
        check_max_target(max_target, many_deflate_zip_ec,
                         "DEFLATE ZIP plan with 600 inputs stays near INT64_MAX");

        by_size.target_size = parse_byte_size("2MiB");
        by_size.max_output = 1024 * 1024;
        check_error([&] { plan_archive(by_size); }, "output_budget", "Byte targets respect output limits");
        by_size.max_output = 0;

        by_size.target_size = 0;
        check_error([&] { plan_archive(by_size); }, "number", "Reject a zero byte target");
        by_size.target_size = static_cast<std::uint64_t>(INT64_MAX) + 1;
        check_error([&] { plan_archive(by_size); }, "size_overflow", "Reject an oversized byte target");
        by_size.target_size = parse_byte_size("1MiB");
        by_size.maximize = true;
        check_error([&] { plan_archive(by_size); }, "number", "Reject byte target with maximize");
        by_size.maximize = false;
        by_size.pure = true;
        check_error([&] { plan_archive(by_size); }, "number", "Reject byte target with pure");
        by_size.pure = false;
        by_size.tolerance = 0;
        check_error([&] { plan_archive(by_size); }, "number", "Reject byte target with ratio tolerance");
        by_size.tolerance = -1;
        by_size.size_tolerance = -2;
        check_error([&] { plan_archive(by_size); }, "number", "Reject byte tolerance below -1");
        by_size.target_size.reset();
        by_size.size_tolerance = 0;
        check_error([&] { plan_archive(by_size); }, "number", "Byte tolerance requires a byte target");

        const auto large_source = directory / "zip64.bin";
        std::ofstream(large_source, std::ios::binary).close();
        fs::resize_file(large_source, 16 * 1024 * 1024);
        by_size.inputs = {large_source};
        by_size.target_size = 4294968320ull;
        const auto zip64 = plan_archive(by_size);
        check(zip64.uses_zip64 && zip64.archive_size == *by_size.target_size && zip64.size_error == 0,
              "Byte-size plan includes the ZIP64 overhead");
        // A document's ratio denominator is the original ZIP file size, whereas
        // progress must count the decoded part bytes actually being processed.
        auto parts = directory / "parts";
        fs::create_directories(parts / "_rels");
        fs::create_directories(parts / "word");
        for (auto name : {"[Content_Types].xml", "_rels/.rels", "word/document.xml"}) {
            std::ofstream file(parts / name, std::ios::binary);
            file << std::string(16385, 'x');
        }
        Options document;
        document.inputs = {parts / "[Content_Types].xml", parts / "_rels", parts / "word"};
        document.output = directory / "source.docx";
        document.pure = true;
        create_archive(document);
        document.inputs = {document.output};
        document.output = directory / "repacked.docx";
        document.format = "docx";
        std::uint64_t last_done = 0, last_total = 0;
        unsigned callbacks = 0;
        Control progress{nullptr, [&](std::uint64_t done, std::uint64_t total) {
                             check(done <= total && done >= last_done,
                                   "Office progress is bounded and monotonic");
                             check(!callbacks || total == last_total,
                                   "Office progress has a stable denominator");
                             last_done = done;
                             last_total = total;
                             ++callbacks;
                         }};
        auto doc_plan = create_archive(document, progress);
        check(doc_plan.source_size != doc_plan.stream_size && callbacks &&
                  last_done == doc_plan.stream_size && last_total == doc_plan.stream_size,
              "Office progress finishes at decoded part bytes, not document file bytes");
        // Modification time modes: source, now, custom, fixed, plus parser validation.
        auto now_str = current_local_time_string();
        check(now_str.size() == 19 && now_str[4] == '-' && now_str[7] == '-' && now_str[10] == ' ' &&
                  now_str[13] == ':' && now_str[16] == ':',
              "current_local_time_string format");
        auto time_src = directory / "mtime.bin";
        {
            std::ofstream file(time_src, std::ios::binary);
            file << "timestamp test payload";
        }
        auto read_all = [](const fs::path &path) {
            std::ifstream f(path, std::ios::binary);
            return Bytes(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
        };
        auto u16 = [](const Bytes &b, std::size_t at) -> std::uint16_t {
            return static_cast<std::uint16_t>(b[at] | (static_cast<unsigned>(b[at + 1]) << 8));
        };
        auto u32 = [](const Bytes &b, std::size_t at) -> std::uint32_t {
            return static_cast<std::uint32_t>(b[at]) | (static_cast<std::uint32_t>(b[at + 1]) << 8) |
                   (static_cast<std::uint32_t>(b[at + 2]) << 16) |
                   (static_cast<std::uint32_t>(b[at + 3]) << 24);
        };
        {
            Options o;
            o.inputs = {time_src};
            o.output = directory / "fixed.zip";
            o.mtime_mode = "fixed";
            create_archive(o);
            auto blob = read_all(o.output);
            check(u16(blob, 10) == 0 && u16(blob, 12) == 33, "Fixed ZIP uses 1980-01-01 00:00:00");
        }
        {
            Options o;
            o.inputs = {time_src};
            o.output = directory / "custom.zip";
            o.mtime_mode = "custom";
            o.custom_mtime = "2025/06/15 14:30:40";
            auto plan = create_archive(o);
            auto blob = read_all(o.output);
            const std::uint16_t exp_time = (14u << 11) | (30u << 5) | (40u / 2);
            const std::uint16_t exp_date = ((2025u - 1980u) << 9) | (6u << 5) | 15u;
            check(u16(blob, 10) == exp_time && u16(blob, 12) == exp_date,
                  "Custom local ZIP DOS time/date");
            check(plan.members[0].resolved_dos_time == exp_time &&
                      plan.members[0].resolved_dos_date == exp_date,
                  "Plan records resolved DOS time/date");
        }
        {
            Options o;
            o.inputs = {time_src};
            o.output = directory / "now.zip";
            o.mtime_mode = "now";
            create_archive(o);
            auto blob = read_all(o.output);
            check(u16(blob, 12) > 33, "System time ZIP is newer than 1980-01-01");
        }
        {
            Options o;
            o.inputs = {time_src};
            o.output = directory / "source.zip";
            create_archive(o);
            auto blob = read_all(o.output);
            check(u16(blob, 12) > 33, "Source file time ZIP is newer than 1980-01-01");
        }
        {
            Options o;
            o.inputs = {time_src};
            o.output = directory / "utc.gz";
            o.format = "gzip";
            o.mtime_mode = "custom";
            o.custom_mtime = "2024-02-29T08:15:30Z";
            create_archive(o);
            auto blob = read_all(o.output);
            // 2024-02-29T08:15:30Z == 1709194530
            check(u32(blob, 4) == 1709194530u, "Custom UTC GZIP MTIME");
        }
        {
            Options o;
            o.inputs = {time_src};
            o.output = directory / "tz.gz";
            o.format = "gzip";
            o.mtime_mode = "custom";
            o.custom_mtime = "2024-02-29 16:15:30+08:00";
            create_archive(o);
            auto blob = read_all(o.output);
            check(u32(blob, 4) == 1709194530u, "Custom offset GZIP MTIME");
        }
        for (const char *bad : {"", "not-a-date", "1979-12-31 23:59:59", "2100-01-01 00:00:00",
                                "2025-02-29 00:00:00", "2025-13-01", "2025-04-31",
                                "2025-06-15 24:00:00", "2025-06-15 12:60:00",
                                "2025-06-15 12:00:00 extra", "2025-06-15T12:00:00+25:00"}) {
            Options o;
            o.inputs = {time_src};
            o.output = directory / "bad-time.zip";
            o.mtime_mode = "custom";
            o.custom_mtime = bad;
            bool rejected = false;
            try {
                plan_archive(o);
            } catch (const Error &e) {
                rejected = e.key == "mtime_invalid";
            }
            check(rejected, "Invalid custom modification time is rejected");
        }
        check(json_escape("a\n\"\\") == "a\\u000a\\\"\\\\", "JSON escaping");
        std::cout << "Core invariants passed\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
