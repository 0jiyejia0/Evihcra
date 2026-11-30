#include "stream.hpp"
#include <mbedtls/aes.h>
#include <mbedtls/md.h>
#include <mbedtls/pkcs5.h>
#include <mbedtls/platform_util.h>
#include <mbedtls/sha256.h>
#if defined(_WIN32)
#include <windows.h>
#include <bcrypt.h>
#elif defined(__APPLE__) || defined(__FreeBSD__)
#include <cstdlib>
#elif defined(__ANDROID__)
#include <fstream>
#else
#include <cerrno>
#include <sys/random.h>
#endif

namespace evihcra {
namespace {
void checked(int result) {
    if (result != 0)
        throw Error("crypto");
}
struct Secret {
    Bytes data;
    explicit Secret(std::size_t n) : data(n) {}
    ~Secret() {
        mbedtls_platform_zeroize(data.data(), data.size());
    }
};
struct Aes {
    mbedtls_aes_context ctx;
    Aes() {
        mbedtls_aes_init(&ctx);
    }
    ~Aes() {
        mbedtls_aes_free(&ctx);
    }
};
struct Digest {
    mbedtls_md_context_t ctx;
    Digest() {
        mbedtls_md_init(&ctx);
    }
    ~Digest() {
        mbedtls_md_free(&ctx);
    }
};
struct Sha256 {
    mbedtls_sha256_context ctx;
    Sha256() {
        mbedtls_sha256_init(&ctx);
    }
    ~Sha256() {
        mbedtls_sha256_free(&ctx);
    }
};
} // namespace
Bytes utf16le(const std::string &text) {
    Bytes out;
    for (std::size_t at = 0; at < text.size();) {
        auto lead = static_cast<unsigned char>(text[at++]);
        std::uint32_t code = 0, minimum = 0;
        unsigned continuation = 0;
        if (lead < 0x80)
            code = lead;
        else if (lead >= 0xc2 && lead <= 0xdf) {
            code = lead & 31;
            continuation = 1;
            minimum = 0x80;
        } else if (lead >= 0xe0 && lead <= 0xef) {
            code = lead & 15;
            continuation = 2;
            minimum = 0x800;
        } else if (lead >= 0xf0 && lead <= 0xf4) {
            code = lead & 7;
            continuation = 3;
            minimum = 0x10000;
        } else
            throw Error("unicode");
        while (continuation--) {
            if (at == text.size())
                throw Error("unicode");
            auto c = static_cast<unsigned char>(text[at++]);
            if ((c & 0xc0) != 0x80)
                throw Error("unicode");
            code = (code << 6) | (c & 63);
        }
        if (code < minimum || code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff))
            throw Error("unicode");
        if (code <= 0xffff)
            le(out, code, 2);
        else {
            code -= 0x10000;
            le(out, 0xd800 + (code >> 10), 2);
            le(out, 0xdc00 + (code & 1023), 2);
        }
    }
    return out;
}
Bytes random_bytes(std::size_t n) {
    Bytes out(n);
#if defined(_WIN32)
    if (BCryptGenRandom(nullptr, out.data(), static_cast<ULONG>(n),
                        BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0)
        throw Error("crypto");
#elif defined(__APPLE__) || defined(__FreeBSD__)
    arc4random_buf(out.data(), n);
#elif defined(__ANDROID__)
    std::ifstream random("/dev/urandom", std::ios::binary);
    if (!random.read(reinterpret_cast<char *>(out.data()), static_cast<std::streamsize>(n)))
        throw Error("crypto");
#else
    std::size_t at = 0;
    while (at < n) {
        auto count = getrandom(out.data() + at, n - at, 0);
        if (count < 0) {
            if (errno == EINTR)
                continue;
            throw Error("crypto");
        }
        if (!count)
            throw Error("crypto");
        at += static_cast<std::size_t>(count);
    }
#endif
    return out;
}

namespace {
class ZipCryptoSink final : public Sink {
  public:
    ZipCryptoSink(Sink &output, const std::string &password, std::uint32_t crc,
                  const Control &control)
        : output_(output), control_(control) {
        for (unsigned char c : password)
            update(c);
        auto header = random_bytes(11);
        header.push_back(static_cast<std::uint8_t>(crc >> 24));
        bytes(header);
    }
    ~ZipCryptoSink() {
        mbedtls_platform_zeroize(keys_.data(), sizeof keys_);
    }
    void write(const std::uint8_t *data, std::size_t n) override {
        std::array<std::uint8_t, StreamBufferSize> encoded{};
        while (n) {
            control_.check();
            auto amount = std::min(n, encoded.size());
            for (std::size_t i = 0; i < amount; ++i) {
                auto t = keys_[2] | 2;
                auto b = data[i];
                encoded[i] = b ^ static_cast<std::uint8_t>((t * (t ^ 1)) >> 8);
                update(b);
            }
            output_.write(encoded.data(), amount);
            data += amount;
            n -= amount;
        }
    }

  private:
    static std::uint32_t crc_byte(std::uint32_t crc, std::uint8_t byte) {
        static const auto table = [] {
            std::array<std::uint32_t, 256> t{};
            for (unsigned i = 0; i < 256; ++i) {
                auto c = i;
                for (int j = 0; j < 8; ++j)
                    c = (c >> 1) ^ ((c & 1) ? 0xedb88320u : 0);
                t[i] = c;
            }
            return t;
        }();
        return (crc >> 8) ^ table[(crc ^ byte) & 255];
    }
    void update(std::uint8_t byte) {
        keys_[0] = crc_byte(keys_[0], byte);
        keys_[1] = (keys_[1] + (keys_[0] & 255)) * 134775813u + 1;
        keys_[2] = crc_byte(keys_[2], static_cast<std::uint8_t>(keys_[1] >> 24));
    }
    Sink &output_;
    Control control_;
    std::array<std::uint32_t, 3> keys_{0x12345678, 0x23456789, 0x34567890};
};
class ZipAesSink final : public Sink {
  public:
    ZipAesSink(Sink &output, const std::string &password, const Control &control)
        : output_(output), control_(control) {
        auto salt = random_bytes(16);
        Secret keys(66);
        checked(mbedtls_pkcs5_pbkdf2_hmac_ext(
            MBEDTLS_MD_SHA1, reinterpret_cast<const unsigned char *>(password.data()),
            password.size(), salt.data(), salt.size(), 1000, 66, keys.data.data()));
        checked(mbedtls_aes_setkey_enc(&aes_.ctx, keys.data.data(), 256));
        checked(mbedtls_md_setup(&mac_.ctx, mbedtls_md_info_from_type(MBEDTLS_MD_SHA1), 1));
        checked(mbedtls_md_hmac_starts(&mac_.ctx, keys.data.data() + 32, 32));
        salt.push_back(keys.data[64]);
        salt.push_back(keys.data[65]);
        output_.bytes(salt);
    }
    ~ZipAesSink() {
        mbedtls_platform_zeroize(mask_.data(), mask_.size());
    }
    void write(const std::uint8_t *data, std::size_t n) override {
        std::array<std::uint8_t, StreamBufferSize> encoded{};
        while (n) {
            control_.check();
            auto amount = std::min(n, encoded.size());
            std::size_t at = 0;
            while (at < amount) {
                if (mask_at_ == 16) {
                    std::uint8_t counter[16]{};
                    for (unsigned j = 0; j < 8; ++j)
                        counter[j] = static_cast<std::uint8_t>(counter_ >> (8 * j));
                    checked(mbedtls_aes_crypt_ecb(&aes_.ctx, MBEDTLS_AES_ENCRYPT, counter,
                                                  mask_.data()));
                    ++counter_;
                    mask_at_ = 0;
                }
                auto take = std::min<std::size_t>(16 - mask_at_, amount - at);
                for (std::size_t j = 0; j < take; ++j)
                    encoded[at + j] = data[at + j] ^ mask_[mask_at_ + j];
                at += take;
                mask_at_ += take;
            }
            checked(mbedtls_md_hmac_update(&mac_.ctx, encoded.data(), amount));
            output_.write(encoded.data(), amount);
            data += amount;
            n -= amount;
        }
    }
    void finish() override {
        control_.check();
        std::uint8_t tag[20]{};
        checked(mbedtls_md_hmac_finish(&mac_.ctx, tag));
        output_.write(tag, 10);
    }

  private:
    Sink &output_;
    Control control_;
    Aes aes_;
    Digest mac_;
    std::array<std::uint8_t, 16> mask_{};
    std::size_t mask_at_ = 16;
    std::uint64_t counter_ = 1;
};
class SevenAesSink final : public Sink {
  public:
    SevenAesSink(Sink &output, const std::string &password, Bytes &properties,
                 const Control &control)
        : output_(output), control_(control) {
        auto salt = random_bytes(8), iv = random_bytes(16);
        std::copy(iv.begin(), iv.end(), iv_.begin());
        Secret prefix(0);
        prefix.data = salt;
        append(prefix.data, utf16le(password));
        Sha256 hash;
        checked(mbedtls_sha256_starts(&hash.ctx, 0));
        for (std::uint64_t i = 0; i < (1u << 19); ++i) {
            if ((i & 1023) == 0)
                control_.check();
            std::uint8_t counter[8]{};
            for (unsigned j = 0; j < 8; ++j)
                counter[j] = static_cast<std::uint8_t>(i >> (8 * j));
            checked(mbedtls_sha256_update(&hash.ctx, prefix.data.data(), prefix.data.size()));
            checked(mbedtls_sha256_update(&hash.ctx, counter, 8));
        }
        Secret key(32);
        checked(mbedtls_sha256_finish(&hash.ctx, key.data.data()));
        checked(mbedtls_aes_setkey_enc(&aes_.ctx, key.data.data(), 256));
        properties = {0x53, 0x8f};
        append(properties, salt);
        append(properties, iv);
    }
    ~SevenAesSink() {
        mbedtls_platform_zeroize(pending_.data(), pending_.size());
    }
    void write(const std::uint8_t *data, std::size_t n) override {
        if (used_) {
            auto take = std::min(n, 16 - used_);
            std::memcpy(pending_.data() + used_, data, take);
            used_ += take;
            data += take;
            n -= take;
            if (used_ == 16) {
                crypt(pending_.data(), 16);
                used_ = 0;
            }
        }
        while (n >= 16) {
            control_.check();
            auto amount = std::min<std::size_t>(n - n % 16, StreamBufferSize);
            crypt(data, amount);
            data += amount;
            n -= amount;
        }
        if (n) {
            std::memcpy(pending_.data(), data, n);
            used_ = n;
        }
    }
    void finish() override {
        control_.check();
        if (used_) {
            std::fill(pending_.begin() + used_, pending_.end(), static_cast<std::uint8_t>(0));
            crypt(pending_.data(), 16);
            used_ = 0;
        }
    }

  private:
    void crypt(const std::uint8_t *data, std::size_t size) {
        control_.check();
        std::array<std::uint8_t, StreamBufferSize> encoded{};
        checked(mbedtls_aes_crypt_cbc(&aes_.ctx, MBEDTLS_AES_ENCRYPT, size, iv_.data(), data,
                                      encoded.data()));
        output_.write(encoded.data(), size);
    }
    Sink &output_;
    Control control_;
    Aes aes_;
    std::array<std::uint8_t, 16> iv_{}, pending_{};
    std::size_t used_ = 0;
};
} // namespace
std::unique_ptr<Sink> zip_encrypt_sink(Sink &output, const std::string &password,
                                       const std::string &method, std::uint32_t crc,
                                       const Control &control) {
    if (password.empty())
        throw Error("password_required");
    control.check();
    if (method == "zipcrypto")
        return std::make_unique<ZipCryptoSink>(output, password, crc, control);
    if (method == "aes256")
        return std::make_unique<ZipAesSink>(output, password, control);
    throw Error("encryption");
}
std::unique_ptr<Sink> seven_encrypt_sink(Sink &output, const std::string &password,
                                         Bytes &properties, const Control &control) {
    if (password.empty())
        throw Error("password_required");
    control.check();
    return std::make_unique<SevenAesSink>(output, password, properties, control);
}
} // namespace evihcra
