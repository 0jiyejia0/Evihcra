#include "stream.hpp"
#include <brotli/decode.h>

namespace evihcra {
DecodeResult decode_bloatli(const fs::path &input, const fs::path &output, const Control &control,
                            std::uint64_t max_input, std::uint64_t max_output) {
    control.check();
    if (!fs::is_regular_file(input) || linklike(input))
        throw Error("read", utf8(input));
    Member member;
    member.path = input;
    member.name = utf8(input.filename());
    member.size = fs::file_size(input);
    member.modified = fs::last_write_time(input);
    if (max_input && member.size > max_input)
        throw Error("input_budget");
    FileSource source(member, control);
    std::unique_ptr<AtomicOutput> file;
    if (!output.empty()) {
        if (fs::exists(fs::symlink_status(output)))
            throw Error("output_exists", utf8(output));
        file = std::make_unique<AtomicOutput>(output, control, max_output);
    }
    using Decoder = std::unique_ptr<BrotliDecoderState, decltype(&BrotliDecoderDestroyInstance)>;
    Decoder decoder(BrotliDecoderCreateInstance(nullptr, nullptr, nullptr),
                    BrotliDecoderDestroyInstance);
    if (!decoder)
        throw std::bad_alloc();

    std::array<std::uint8_t, StreamBufferSize> encoded, decoded;
    const std::uint8_t *next_in = nullptr;
    std::size_t available = 0;
    std::uint64_t read = 0, written = 0;
    BrotliDecoderResult status = BROTLI_DECODER_RESULT_NEEDS_MORE_INPUT;
    do {
        control.check();
        if (status == BROTLI_DECODER_RESULT_NEEDS_MORE_INPUT) {
            available = source.read(encoded.data(), encoded.size());
            if (!available)
                throw Error("bloatli_invalid");
            next_in = encoded.data();
            read += available;
        }
        auto *next_out = decoded.data();
        auto space = decoded.size();
        status = BrotliDecoderDecompressStream(decoder.get(), &available, &next_in, &space,
                                               &next_out, nullptr);
        if (status == BROTLI_DECODER_RESULT_ERROR)
            throw Error("bloatli_invalid",
                        BrotliDecoderErrorString(BrotliDecoderGetErrorCode(decoder.get())));
        const auto count = decoded.size() - space;
        written = add64(written, count);
        if (max_output && written > max_output)
            throw Error("output_budget");
        if (file && count)
            file->write(decoded.data(), count);
        if (control.progress)
            control.progress(read - available, member.size);
    } while (status != BROTLI_DECODER_RESULT_SUCCESS);
    if (available || source.read(encoded.data(), encoded.size()))
        throw Error("bloatli_invalid");
    control.check();
    if (file)
        file->commit();
    return {read, written};
}
} // namespace evihcra
