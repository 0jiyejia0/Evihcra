// ZIP/DEFLATE reader for OPC documents. RFC 1951 / APPNOTE 6.3.10.
// No extraction to the filesystem; each part is streamed through a 32 KiB window.
#include "stream.hpp"
#include <set>

namespace evihcra {
namespace {
std::uint64_t integer(const Bytes &b, std::size_t at, unsigned n) {
    if (at > b.size() || n > b.size() - at)
        throw Error("document_invalid");
    std::uint64_t value = 0;
    for (unsigned i = 0; i < n; ++i)
        value |= static_cast<std::uint64_t>(b[at + i]) << (8 * i);
    return value;
}
Bytes read_at(std::ifstream &file, std::uint64_t offset, std::size_t n, std::uint64_t size) {
    if (offset > size || n > size - offset || offset > INT64_MAX)
        throw Error("document_invalid");
    file.clear();
    file.seekg(static_cast<std::streamoff>(offset));
    Bytes bytes(n);
    if (n && !file.read(reinterpret_cast<char *>(bytes.data()), static_cast<std::streamsize>(n)))
        throw Error("read");
    return bytes;
}
struct Tree {
    std::array<unsigned, 16> count{};
    std::vector<unsigned> symbols;
    void build(const std::vector<unsigned> &lengths, bool code_lengths = false) {
        count.fill(0);
        symbols.clear();
        for (auto n : lengths) {
            if (n > 15)
                throw Error("document_invalid");
            ++count[n];
        }
        int left = 1;
        for (unsigned n = 1; n <= 15; ++n) {
            left = (left << 1) - static_cast<int>(count[n]);
            if (left < 0)
                throw Error("document_invalid");
            for (unsigned i = 0; i < lengths.size(); ++i)
                if (lengths[i] == n)
                    symbols.push_back(i);
        }
        // RFC 1951 permits a single one-bit code, and an empty distance tree
        // for literal-only blocks. Other incomplete trees are malformed;
        // the code-length alphabet must always describe a complete tree.
        if (left && (code_lengths ||
                     (!symbols.empty() && (symbols.size() != 1 || count[1] != 1))))
            throw Error("document_invalid");
    }
};
class ZipSource final : public Source {
  public:
    ZipSource(const Member &m, const Control &c) : m_(m), control_(c) {
        if (linklike(m.path) || fs::last_write_time(m.path) != m.modified)
            throw Error("source_changed", m.name);
        original_size_ = fs::file_size(m.path);
        file_.open(m.path, std::ios::binary);
        file_.seekg(static_cast<std::streamoff>(m.data_offset));
        if (!file_)
            throw Error("read", m.name);
    }
    std::size_t read(std::uint8_t *out, std::size_t capacity) override {
        control_.check();
        std::size_t used = 0;
        while (used < capacity && !finished_) {
            if ((used & 4095) == 0)
                control_.check();
            int byte = m_.source_method == 0
                           ? (consumed_ < m_.compressed_size ? static_cast<int>(get()) : -1)
                           : next();
            if (byte < 0) {
                finished_ = true;
                if (sums_.bytes != m_.size || consumed_ != m_.compressed_size ||
                    sums_.crc32() != m_.expected_crc)
                    throw Error("document_invalid", m_.name);
                if (fs::file_size(m_.path) != original_size_ || linklike(m_.path) ||
                    fs::last_write_time(m_.path) != m_.modified)
                    throw Error("source_changed", m_.name);
                break;
            }
            if (sums_.bytes >= m_.size)
                throw Error("document_invalid", m_.name);
            out[used++] = static_cast<std::uint8_t>(byte);
            window_[sums_.bytes % window_.size()] = static_cast<std::uint8_t>(byte);
            std::uint8_t b = static_cast<std::uint8_t>(byte);
            sums_.update(&b, 1);
        }
        return used;
    }
  private:
    unsigned get() {
        if (consumed_ == m_.compressed_size)
            throw Error("document_invalid", "truncated DEFLATE: " + m_.name);
        if (at_ == available_) {
            auto n = static_cast<std::size_t>(std::min<std::uint64_t>(input_.size(),
                                                                     m_.compressed_size - consumed_));
            if (!file_.read(reinterpret_cast<char *>(input_.data()), n))
                throw Error("source_changed", m_.name);
            at_ = 0;
            available_ = n;
        }
        ++consumed_;
        return input_[at_++];
    }
    unsigned bits(unsigned n) {
        while (bit_count_ < n) {
            bit_buffer_ |= get() << bit_count_;
            bit_count_ += 8;
        }
        unsigned result = bit_buffer_ & ((1u << n) - 1);
        bit_buffer_ >>= n;
        bit_count_ -= n;
        return result;
    }
    unsigned symbol(const Tree &t) {
        unsigned code = 0, first = 0, index = 0;
        for (unsigned len = 1; len <= 15; ++len) {
            code = (code << 1) | bits(1);
            if (code >= first && code - first < t.count[len])
                return t.symbols.at(index + code - first);
            index += t.count[len];
            first = (first + t.count[len]) << 1;
        }
        throw Error("document_invalid", m_.name);
    }
    void header() {
        final_ = bits(1) != 0;
        auto type = bits(2);
        if (type == 0) {
            bit_count_ = 0;
            bit_buffer_ = 0;
            auto len = bits(16), complement = bits(16);
            if ((len ^ complement) != 65535)
                throw Error("document_invalid");
            stored_ = len;
            state_ = 1;
        } else if (type == 1) {
            std::vector<unsigned> lens(288, 8);
            std::fill(lens.begin() + 144, lens.begin() + 256, 9);
            std::fill(lens.begin() + 256, lens.begin() + 280, 7);
            literal_.build(lens);
            distance_.build(std::vector<unsigned>(32, 5));
            state_ = 2;
        } else if (type == 2) {
            unsigned nl = bits(5) + 257, nd = bits(5) + 1, nc = bits(4) + 4;
            if (nl > 286)
                throw Error("document_invalid");
            constexpr unsigned order[]{16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
            std::vector<unsigned> meta(19), lens;
            for (unsigned i = 0; i < nc; ++i)
                meta[order[i]] = bits(3);
            Tree code;
            code.build(meta, true);
            while (lens.size() < nl + nd) {
                auto s = symbol(code);
                if (s < 16) {
                    lens.push_back(s);
                } else {
                    if (s == 16 && lens.empty())
                        throw Error("document_invalid");
                    auto value = s == 16 ? lens.back() : 0;
                    auto count = s == 16 ? bits(2) + 3 : s == 17 ? bits(3) + 3 : bits(7) + 11;
                    if (count > nl + nd - lens.size())
                        throw Error("document_invalid");
                    lens.insert(lens.end(), count, value);
                }
            }
            if (!lens[256])
                throw Error("document_invalid");
            literal_.build({lens.begin(), lens.begin() + nl});
            distance_.build({lens.begin() + nl, lens.end()});
            state_ = 2;
        } else {
            throw Error("document_invalid");
        }
    }
    int next() {
        constexpr unsigned lb[]{3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
        constexpr unsigned le[]{0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
        constexpr unsigned db[]{1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
        for (;;) {
            if (match_) {
                --match_;
                return window_[(sums_.bytes - back_) % window_.size()];
            }
            if (state_ == 0)
                header();
            if (state_ == 1 && stored_) {
                --stored_;
                return bits(8);
            }
            if (state_ == 2) {
                auto s = symbol(literal_);
                if (s < 256)
                    return s;
                if (s != 256) {
                    if (s > 285)
                        throw Error("document_invalid");
                    match_ = lb[s - 257] + bits(le[s - 257]);
                    auto d = symbol(distance_);
                    if (d > 29)
                        throw Error("document_invalid");
                    back_ = db[d] + bits(d < 4 ? 0 : d / 2 - 1);
                    if (back_ > sums_.bytes || back_ > window_.size())
                        throw Error("document_invalid");
                    continue;
                }
            }
            if (final_)
                return -1;
            state_ = 0;
            control_.check();
        }
    }
    Member m_;
    Control control_;
    std::ifstream file_;
    Checksums sums_;
    std::uint64_t consumed_ = 0, original_size_ = 0;
    std::array<std::uint8_t, StreamBufferSize> input_{};
    std::array<std::uint8_t, 32768> window_{};
    std::size_t at_ = 0, available_ = 0;
    unsigned bit_buffer_ = 0, bit_count_ = 0, state_ = 0, stored_ = 0, match_ = 0, back_ = 0;
    bool final_ = false, finished_ = false;
    Tree literal_, distance_;
};
}
std::unique_ptr<Source> member_source(const Member &m, const Control &c) {
    if (m.zip_source)
        return std::make_unique<ZipSource>(m, c);
    return std::make_unique<FileSource>(m, c);
}
std::vector<Member> read_document(const Options &o, const Control &control) {
    if (o.inputs.size() != 1 || !fs::is_regular_file(o.inputs[0]))
        throw Error("single_document");
    auto path = fs::absolute(o.inputs[0]).lexically_normal();
    for (auto p = path; !p.empty() && p != p.root_path(); p = p.parent_path())
        if (linklike(p))
            throw Error("link");
    auto size = fs::file_size(path);
    auto modified = fs::last_write_time(path);
    auto doc_mtime_unix = file_mtime_unix(path);
    if (size < 22)
        throw Error("document_invalid");
    std::ifstream file(path, std::ios::binary);
    auto tail = read_at(file, size - std::min<std::uint64_t>(size, 65557),
                        static_cast<std::size_t>(std::min<std::uint64_t>(size, 65557)), size);
    std::size_t end = tail.size() - 22;
    for (;;) {
        if (integer(tail, end, 4) == 0x06054b50 &&
            end + 22 + integer(tail, end + 20, 2) == tail.size())
            break;
        if (!end--)
            throw Error("document_invalid");
    }
    if (integer(tail, end + 4, 4) || integer(tail, end + 8, 2) != integer(tail, end + 10, 2))
        throw Error("document_invalid");
    auto count = integer(tail, end + 10, 2), central_size = integer(tail, end + 12, 4),
         central = integer(tail, end + 16, 4);
    auto end_offset = size - tail.size() + end;
    if (count == 65535 || central_size == UINT32_MAX || central == UINT32_MAX) {
        if (end_offset < 20)
            throw Error("document_invalid");
        auto locator = read_at(file, end_offset - 20, 20, size);
        if (integer(locator, 0, 4) != 0x07064b50 || integer(locator, 4, 4) || integer(locator, 16, 4) != 1)
            throw Error("document_invalid");
        end_offset = integer(locator, 8, 8);
        auto z = read_at(file, end_offset, 56, size);
        if (integer(z, 0, 4) != 0x06064b50 || integer(z, 4, 8) < 44 ||
            integer(z, 16, 8) || integer(z, 24, 8) != integer(z, 32, 8))
            throw Error("document_invalid");
        count = integer(z, 32, 8);
        central_size = integer(z, 40, 8);
        central = integer(z, 48, 8);
    }
    if (central > end_offset || central_size > end_offset - central || count > central_size / 46)
        throw Error("document_invalid");
    auto cursor = central;
    std::vector<Member> members;
    std::set<std::string> names;
    for (std::uint64_t i = 0; i < count; ++i) {
        control.check();
        auto h = read_at(file, cursor, 46, size);
        if (integer(h, 0, 4) != 0x02014b50 || integer(h, 34, 2))
            throw Error("document_invalid");
        auto flags = integer(h, 8, 2), method = integer(h, 10, 2);
        if ((flags & ~0x80eull) || (flags & 1) || (method != 0 && method != 8))
            throw Error("document_method");
        auto name_len = integer(h, 28, 2), extra_len = integer(h, 30, 2);
        auto b = read_at(file, add64(cursor, 46), static_cast<std::size_t>(name_len + extra_len), size);
        std::string name(b.begin(), b.begin() + static_cast<std::size_t>(name_len));
        utf16le(name);
        if (!names.insert(name).second)
            throw Error("duplicate", name);
        if (name.rfind("_xmlsignatures/", 0) == 0)
            throw Error("document_signed");
        auto packed = integer(h, 20, 4), unpacked = integer(h, 24, 4), offset = integer(h, 42, 4);
        for (std::size_t j = static_cast<std::size_t>(name_len); j < b.size();) {
            auto type = integer(b, j, 2), length = integer(b, j + 2, 2);
            j += 4;
            if (length > b.size() - j)
                throw Error("document_invalid");
            if (type == 1) {
                auto k = j;
                auto field = [&](std::uint64_t &value) {
                    if (value == UINT32_MAX) {
                        if (k + 8 > j + length)
                            throw Error("document_invalid");
                        value = integer(b, k, 8);
                        k += 8;
                    }
                };
                field(unpacked); field(packed); field(offset);
            }
            j += static_cast<std::size_t>(length);
        }
        auto local = read_at(file, offset, 30, size);
        if (integer(local, 0, 4) != 0x04034b50 || integer(local, 6, 2) != flags ||
            integer(local, 8, 2) != method || integer(local, 26, 2) != name_len)
            throw Error("document_invalid");
        auto local_name = read_at(file, add64(offset, 30), static_cast<std::size_t>(name_len), size);
        if (!std::equal(local_name.begin(), local_name.end(), b.begin()))
            throw Error("document_invalid");
        auto data = add64(offset, 30 + name_len + integer(local, 28, 2));
        if (data > central || packed > central - data || (method == 0 && packed != unpacked))
            throw Error("document_invalid");
        bool directory = !name.empty() && name.back() == '/';
        if (directory && unpacked)
            throw Error("document_invalid");
        Member m{path, name, unpacked, directory, modified};
        m.zip_source = true;
        m.data_offset = data;
        m.compressed_size = packed;
        m.expected_crc = static_cast<std::uint32_t>(integer(h, 16, 4));
        m.source_method = static_cast<unsigned>(method);
        m.source_mtime_unix = doc_mtime_unix;
        m.source_dos_time = static_cast<std::uint16_t>(integer(h, 12, 2));
        m.source_dos_date = static_cast<std::uint16_t>(integer(h, 14, 2));
        m.has_source_dos = true;
        members.push_back(std::move(m));
        cursor = add64(cursor, 46 + name_len + extra_len + integer(h, 32, 2));
        if (cursor > central + central_size)
            throw Error("document_invalid");
    }
    std::string main = o.format == "docx" ? "word/document.xml" :
                       o.format == "xlsx" ? "xl/workbook.xml" : "ppt/presentation.xml";
    if (cursor != central + central_size || !names.count("[Content_Types].xml") ||
        !names.count("_rels/.rels") || !names.count(main))
        throw Error("document_invalid", "Missing OPC parts for " + o.format);
    if (fs::file_size(path) != size || fs::last_write_time(path) != modified)
        throw Error("source_changed");
    return members;
}
} // namespace evihcra
