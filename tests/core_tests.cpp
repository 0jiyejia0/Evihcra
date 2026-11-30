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
int main() {
    try {
        Bytes sample{'1', '2', '3', '4', '5', '6', '7', '8', '9'};
        check(crc32(sample) == 0xcbf43926, "CRC32 standard check value");
        check(adler32(sample) == 0x091e01de, "Adler32 independent vector");
        auto p = plan_deflate(4096, 0, 4096, true, false);
        check(p.packed_size == 717824, "Reference maximum stream size");
        check(encode_deflate(Bytes(4096, 42), p).size() == 717824, "Maximum length");
        auto l = plan_lzma2(4096, 0, 4096, true, false);
        check(l.packed_size == 16385, "LZMA2 maximum length");
        auto packed = encode_lzma2({0, 1, 255}, plan_lzma2(3, 0, 3, true, false));
        check(packed == Bytes({1, 0, 0, 0, 2, 0, 0, 1, 2, 0, 0, 255, 0}),
              "Nonempty LZMA2 chunk structure");
        check(encode_lzma2({}, plan_lzma2(0, 0, 1, false, false)) == Bytes{0}, "Empty LZMA2 EOS");
        const auto large = (1ull << 32) + 257;
        auto unlimited = plan_deflate(large, 0, 0, true, false);
        check(unlimited.blocks == large, "No default block cap beyond 4 GiB");
        check(unlimited.packed_size == (large * 1402 + 7) / 8, "64-bit maximum planning");
        auto large_lzma = plan_lzma2(large, 0, 0, true, false);
        check(large_lzma.blocks == large && large_lzma.packed_size == 4 * large + 1,
              "LZMA2 large-file planning has no input cap");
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
        check(json_escape("a\n\"\\") == "a\\u000a\\\"\\\\", "JSON escaping");
        std::cout << "Core invariants passed\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
