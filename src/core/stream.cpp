#include "stream.hpp"
#include <algorithm>
#if defined(_WIN32)
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#if defined(__ANDROID__)
#include <sys/syscall.h>
#endif
#endif

namespace evihcra {
void Checksums::update(const std::uint8_t *data, std::size_t length) {
    static const auto table = [] {
        std::array<std::uint32_t, 256> result{};
        for (unsigned i = 0; i < 256; ++i) {
            auto c = i;
            for (int j = 0; j < 8; ++j)
                c = (c >> 1) ^ ((c & 1) ? 0xedb88320u : 0);
            result[i] = c;
        }
        return result;
    }();
    bytes = add64(bytes, length);
    while (length) {
        // 5552 is the maximum Adler-32 batch that cannot overflow uint32_t.
        auto n = std::min<std::size_t>(5552, length);
        for (std::size_t i = 0; i < n; ++i) {
            auto b = *data++;
            crc = (crc >> 8) ^ table[(crc ^ b) & 255];
            adler_a += b;
            adler_b += adler_a;
        }
        adler_a %= 65521;
        adler_b %= 65521;
        length -= n;
    }
}
bool linklike(const fs::path &p) {
    if (fs::is_symlink(fs::symlink_status(p)))
        return true;
#if defined(_WIN32)
    auto attributes = GetFileAttributesW(p.c_str());
    if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_REPARSE_POINT))
        return true;
#endif
    return false;
}
std::int64_t file_mtime_unix(const fs::path &p) {
#if defined(_WIN32)
    WIN32_FILE_ATTRIBUTE_DATA info{};
    if (!GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &info))
        return 0;
    ULARGE_INTEGER u{};
    u.LowPart = info.ftLastWriteTime.dwLowDateTime;
    u.HighPart = info.ftLastWriteTime.dwHighDateTime;
    constexpr std::uint64_t EpochDiff = 11644473600ULL;
    auto secs = u.QuadPart / 10000000ULL;
    return secs >= EpochDiff ? static_cast<std::int64_t>(secs - EpochDiff)
                             : -static_cast<std::int64_t>(EpochDiff - secs);
#else
    struct stat st {};
    if (::stat(p.c_str(), &st) != 0)
        return 0;
    return static_cast<std::int64_t>(st.st_mtime);
#endif
}
FileSource::FileSource(const Member &member, const Control &control)
    : member_(member), control_(control) {
    control_.check();
    if (linklike(member.path) || fs::file_size(member.path) != member.size ||
        fs::last_write_time(member.path) != member.modified)
        throw Error("source_changed", member.name);
    file_.open(member.path, std::ios::binary);
    if (!file_)
        throw Error("read", member.name);
}
std::size_t FileSource::read(std::uint8_t *data, std::size_t capacity) {
    control_.check();
    if (!capacity)
        return 0;
    if (read_ == member_.size) {
        if (!verified_) {
            if (file_.peek() != std::char_traits<char>::eof() || file_.bad() ||
                linklike(member_.path) || fs::file_size(member_.path) != member_.size ||
                fs::last_write_time(member_.path) != member_.modified)
                throw Error("source_changed", member_.name);
            verified_ = true;
        }
        return 0;
    }
    auto n = static_cast<std::size_t>(
        std::min<std::uint64_t>(member_.size - read_, std::min(capacity, StreamBufferSize)));
    file_.read(reinterpret_cast<char *>(data), static_cast<std::streamsize>(n));
    if (file_.gcount() != static_cast<std::streamsize>(n))
        throw Error("source_changed", member_.name);
    read_ += n;
    return n;
}
AtomicOutput::AtomicOutput(const fs::path &output, const Control &control, std::uint64_t limit)
    : output_(output), control_(control), limit_(limit) {
    control_.check();
    auto nonce = random_bytes(12);
    std::string suffix = ".evihcra-";
    const char *digits = "0123456789abcdef";
    for (auto b : nonce) {
        suffix += digits[b >> 4];
        suffix += digits[b & 15];
    }
    temporary_ = output_;
    temporary_ += fs::u8path(suffix + ".tmp");
#if defined(_WIN32)
    auto h = CreateFileW(temporary_.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                         FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        throw Error("write", std::to_string(GetLastError()));
    handle_ = reinterpret_cast<std::intptr_t>(h);
#else
    static_assert(sizeof(off_t) >= 8, "Large archives require 64-bit file offsets");
    handle_ = open(temporary_.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (handle_ < 0)
        throw Error("write", std::to_string(errno));
#endif
    owned_ = true;
}
void AtomicOutput::close() noexcept {
    if (handle_ == -1)
        return;
#if defined(_WIN32)
    CloseHandle(reinterpret_cast<HANDLE>(handle_));
#else
    ::close(static_cast<int>(handle_));
#endif
    handle_ = -1;
}
AtomicOutput::~AtomicOutput() {
    close();
    if (owned_) {
        std::error_code error;
        fs::remove(temporary_, error);
    }
}
void AtomicOutput::write_all(const std::uint8_t *data, std::size_t n) {
    while (n) {
        control_.check();
        auto amount = std::min(n, StreamBufferSize);
#if defined(_WIN32)
        DWORD written = 0;
        if (!WriteFile(reinterpret_cast<HANDLE>(handle_), data, static_cast<DWORD>(amount),
                       &written, nullptr) ||
            !written)
            throw Error("write", std::to_string(GetLastError()));
        auto count = static_cast<std::size_t>(written);
#else
        auto result = ::write(static_cast<int>(handle_), data, amount);
        if (result < 0 && errno == EINTR)
            continue;
        if (result <= 0)
            throw Error("write", std::to_string(errno));
        auto count = static_cast<std::size_t>(result);
#endif
        data += count;
        n -= count;
    }
}
void AtomicOutput::write(const std::uint8_t *data, std::size_t n) {
    auto next = add64(size_, n);
    if (next > static_cast<std::uint64_t>(INT64_MAX))
        throw Error("size_overflow");
    if (limit_ && next > limit_)
        throw Error("output_budget");
    write_all(data, n);
    size_ = next;
}
void AtomicOutput::patch(std::uint64_t offset, const Bytes &data) {
    if (offset > size_ || data.size() > size_ - offset)
        throw Error("internal");
    auto seek = [&](std::uint64_t position) {
#if defined(_WIN32)
        LARGE_INTEGER at{};
        at.QuadPart = static_cast<LONGLONG>(position);
        if (!SetFilePointerEx(reinterpret_cast<HANDLE>(handle_), at, nullptr, FILE_BEGIN))
            throw Error("write");
#else
        if (lseek(static_cast<int>(handle_), static_cast<off_t>(position), SEEK_SET) < 0)
            throw Error("write");
#endif
    };
    control_.check();
    seek(offset);
    write_all(data.data(), data.size());
    seek(size_);
}
void AtomicOutput::commit() {
    control_.check();
#if defined(_WIN32)
    if (!FlushFileBuffers(reinterpret_cast<HANDLE>(handle_)))
        throw Error("write");
    close();
    control_.check();
    if (!MoveFileExW(temporary_.c_str(), output_.c_str(), MOVEFILE_WRITE_THROUGH))
        throw Error("commit");
    owned_ = false;
#else
    if (fsync(static_cast<int>(handle_)) != 0)
        throw Error("write");
    auto descriptor = static_cast<int>(handle_);
    handle_ = -1;
    if (::close(descriptor) != 0)
        throw Error("write");
    control_.check();
#if defined(__ANDROID__)
    // Android's app SELinux policy can deny hard links even in private cache.
    // renameat2(RENAME_NOREPLACE) preserves the no-overwrite atomic contract.
    if (::syscall(SYS_renameat2, AT_FDCWD, temporary_.c_str(), AT_FDCWD,
                  output_.c_str(), 1 /* RENAME_NOREPLACE */) != 0)
        throw Error("commit", std::to_string(errno));
    owned_ = false;
#else
    if (::link(temporary_.c_str(), output_.c_str()) != 0)
        throw Error("commit", std::to_string(errno));
#endif
    // The hard link commits without replacing an existing destination. The
    // destructor removes our original temporary name after this point.
#endif
}
void BufferedSink::write(const std::uint8_t *data, std::size_t n) {
    while (n) {
        if (!used_ && n >= buffer_.size()) {
            sink_.write(data, buffer_.size());
            data += buffer_.size();
            n -= buffer_.size();
            continue;
        }
        auto amount = std::min(n, buffer_.size() - used_);
        std::memcpy(buffer_.data() + used_, data, amount);
        used_ += amount;
        data += amount;
        n -= amount;
        if (used_ == buffer_.size()) {
            sink_.write(buffer_.data(), used_);
            used_ = 0;
        }
    }
}
void BufferedSink::finish() {
    if (used_) {
        sink_.write(buffer_.data(), used_);
        used_ = 0;
    }
}
Checksums stream_copy(Source &source, std::uint64_t size, Sink &output, const Control &control) {
    std::array<std::uint8_t, StreamBufferSize> buffer{};
    Checksums sums;
    while (sums.bytes < size) {
        control.check();
        auto request =
            static_cast<std::size_t>(std::min<std::uint64_t>(buffer.size(), size - sums.bytes));
        auto got = source.read(buffer.data(), request);
        if (!got || got > request)
            throw Error("source_changed");
        sums.update(buffer.data(), got);
        output.write(buffer.data(), got);
        if (control.progress)
            control.progress(sums.bytes, size);
    }
    if (source.read(buffer.data(), 1))
        throw Error("source_changed");
    control.check();
    return sums;
}
} // namespace evihcra
