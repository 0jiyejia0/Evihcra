// Bloatli: deliberately expansive RFC 7932 encoding.
#include "codec_io.hpp"
#include "common/dictionary.h"
#include "common/transform.h"
#include <cmath>

namespace evihcra {
namespace {
// Maximize without skipped metadata, zero-output copies or unqueried optional
// trees. The only zero-output block allowed is the stream's unique end marker.
// RFC 7932. A wide meta-block contains one insertion and one literal. Both
// trees are used. The required distance tree is a singleton with default
// distance parameters. There are no context maps or block-type switches.
constexpr unsigned BrMaxBlock = 1u << 24;
// 33 framing bits, 1352 literal-tree bits, 3592 command-tree bits,
// 10 singleton distance-tree bits and two executed 15-bit codes.
constexpr unsigned BrWideBits = 5017;
constexpr unsigned BrDictionaryBits = 33 + 12 + 3592 + 2672 + 30;
constexpr unsigned BrFullLiteralTreeBits = 72 + 5 * 256;
// With the full mandatory distance tree its descriptor takes 2672 bits instead of 10.
constexpr unsigned BrFullTreeBits = BrWideBits - 10 + 2672;
unsigned br_wide_bits(bool full_trees) {
    return full_trees ? BrFullTreeBits : BrWideBits;
}
constexpr unsigned BrOrder[] = {1, 2, 3, 4, 0, 5, 17, 6, 16, 7, 8, 9, 10, 11, 12, 13, 14, 15};

struct InsertRange {
    unsigned base, extra;
};
constexpr InsertRange BrInserts[] = {
    {0, 0},   {1, 0},   {2, 0},   {3, 0},   {4, 0},     {5, 0},     {6, 1},     {8, 1},
    {10, 2},  {14, 2},  {18, 3},  {26, 3},  {34, 4},    {50, 4},    {66, 5},    {98, 5},
    {130, 6}, {194, 7}, {322, 8}, {578, 9}, {1090, 10}, {2114, 12}, {6210, 14}, {22594, 24}};

unsigned br_insert(unsigned length) {
    unsigned i = 0;
    while (i + 1 < 24 && BrInserts[i + 1].base <= length)
        ++i;
    return i;
}

unsigned br_length_nibbles(unsigned n) {
    return n <= 0x10000 ? 4 : n <= 0x100000 ? 5 : 6;
}

void br_header(BitWriter &w, unsigned n, bool last, bool wide_distance = false) {
    w.put(last, 1);
    if (last)
        w.put(0, 1); // ISLASTEMPTY
    auto nibbles = br_length_nibbles(n);
    w.put(nibbles - 4, 2);
    w.put(n - 1, nibbles * 4);
    if (!last)
        w.put(0, 1); // ISUNCOMPRESSED
    // The full distance alphabet uses NPOSTFIX=3, NDIRECT=120.
    w.put(wide_distance ? 63u << 3 : 0u, 13);
}

void br_singleton(BitWriter &w, unsigned symbol, unsigned width) {
    w.put(1, 4); // simple prefix code, one symbol
    w.put(symbol, width);
}

// Start with a balanced full tree. Each deepening split adds a leaf;
// merging one pair elsewhere preserves the alphabet size and Kraft sum.
std::vector<unsigned> br_deep_tree(unsigned alphabet, unsigned actual) {
    unsigned width = 0;
    while ((1u << width) < alphabet)
        ++width;
    unsigned split = 15 - width, short_count = (1u << width) - alphabet;
    std::vector<unsigned> lengths(short_count + split, width - 1);
    lengths.insert(lengths.end(), alphabet - short_count - 2 * split - 1, width);
    for (unsigned depth = width + 1; depth < 15; ++depth)
        lengths.push_back(depth);
    lengths.insert(lengths.end(), 2, 15);
    std::swap(lengths[actual], lengths.back());
    return lengths;
}

void br_complex_tree(BitWriter &w, const std::vector<unsigned> &lengths) {
    static const auto meta = [] {
        std::vector<unsigned> sizes(18, 5);
        sizes[16] = sizes[17] = 2;
        return codes(sizes);
    }();
    w.put(0, 2); // HSKIP
    for (unsigned s : BrOrder) {
        if (s >= 16)
            w.put(3, 3); // length 2
        else
            w.put(15, 4); // length 5
    }
    for (auto length : lengths)
        w.put(meta[length]);
}

const std::array<Bytes, 256> &br_wide_bodies(bool full_trees) {
    auto make = [](bool full) {
        std::array<Bytes, 256> table;
        const auto cmd = br_deep_tree(704, 8); // insert 1, minimum copy, no extra bits
        auto command = codes(cmd)[8];
        std::vector<unsigned> distances(504, 9);
        distances.resize(520, 10); // 504/512 + 16/1024 = 1
        for (unsigned value = 0; value < table.size(); ++value) {
            VectorSink out;
            BitWriter w(out);
            auto lit = br_deep_tree(256, value);
            br_complex_tree(w, lit);
            br_complex_tree(w, cmd);
            if (full)
                br_complex_tree(w, distances);
            else
                br_singleton(w, 0, 6); // default distance alphabet has 64 symbols
            w.put(command);
            w.put(codes(lit)[value]);
            if (w.finish() != (br_wide_bits(full) - 33 + 7) / 8)
                throw Error("internal");
            table[value] = std::move(out.data);
        }
        return table;
    };
    if (full_trees) {
        static const auto full = make(true);
        return full;
    }
    static const auto active = make(false);
    return active;
}

struct BrDictionaryRef {
    unsigned word_id, length;
};

// Within each copy-length cost class, the largest word_id maximizes the
// distance suffix. A ten-byte word also consumes one copy-length bit.
struct BrReferences {
    BrDictionaryRef farthest{}, length10{};
};

const std::array<BrReferences, 256> &br_references() {
    static const auto refs = [] {
        std::array<BrReferences, 256> result{};
        const auto *dict = BrotliGetDictionary();
        const auto *transforms = BrotliGetTransforms();
        for (unsigned t = 0; t < transforms->num_transforms; ++t) {
            if (*BROTLI_TRANSFORM_PREFIX(transforms, t) || *BROTLI_TRANSFORM_SUFFIX(transforms, t))
                continue;
            auto type = BROTLI_TRANSFORM_TYPE(transforms, t);
            bool first = type >= BROTLI_TRANSFORM_OMIT_FIRST_3 &&
                         type <= BROTLI_TRANSFORM_OMIT_FIRST_9;
            bool last = type >= BROTLI_TRANSFORM_OMIT_LAST_3 &&
                        type <= BROTLI_TRANSFORM_OMIT_LAST_9;
            if (!first && !last)
                continue;
            unsigned length = 4 + type - (first ? BROTLI_TRANSFORM_OMIT_FIRST_3
                                                : BROTLI_TRANSFORM_OMIT_LAST_3);
            unsigned count = 1u << dict->size_bits_by_length[length];
            auto words = dict->data + dict->offsets_by_length[length];
            for (unsigned j = 0; j < count; ++j) {
                auto byte = words[j * length + (first ? length - 1 : 0)];
                BrDictionaryRef ref{t * count + j, length};
                auto &choices = result[byte];
                if (ref.word_id > choices.farthest.word_id)
                    choices.farthest = ref;
                if (length == 10 && ref.word_id > choices.length10.word_id)
                    choices.length10 = ref;
            }
        }
        return result;
    }();
    return refs;
}

unsigned br_window_limit(unsigned window) {
    return (1u << window) - 16;
}

// RFC 7932 section 9.1. WBITS=17 has the longest header and the largest
// window among the seven-bit encodings. Larger windows use four bits.
Code br_window_code(unsigned window) {
    if (window == 16)
        return {0, 1};
    if (window == 17)
        return {1, 7};
    return {2 * (window - 17) + 1, 4};
}

struct BrDistance {
    unsigned symbol, extra, width;
};

BrDistance br_dictionary_distance(const BrDictionaryRef &ref, unsigned history) {
    // All selected references use a distance beyond the direct codes.
    // Invert the postfix-distance formula in RFC 7932 section 4.
    unsigned distance = history + 1 + ref.word_id;
    unsigned adjusted = ((distance - 121) >> 3) + 4;
    unsigned width = 1;
    while ((4u << width) <= adjusted)
        ++width;
    unsigned half = (adjusted >> width) - 2;
    unsigned group = 2 * (width - 1) + half;
    return {136 + 8 * group + ((distance - 121) & 7), adjusted - ((2 + half) << width), width};
}

struct BrMatch {
    BrDictionaryRef ref;
    BrDistance distance;
    unsigned extra_bits() const {
        return distance.width + (ref.length == 10);
    }
};

BrMatch br_match(const BrReferences &choices, std::uint64_t position, unsigned window) {
    auto history = static_cast<unsigned>(std::min<std::uint64_t>(position, br_window_limit(window)));
    BrMatch best{choices.farthest, br_dictionary_distance(choices.farthest, history)};
    // Keep the original reference sequence as a candidate for explicit targets.
    if (window != 16 && choices.length10.length && best.ref.length != 10) {
        BrMatch alt{choices.length10, br_dictionary_distance(choices.length10, history)};
        if (alt.extra_bits() > best.extra_bits())
            best = alt;
    }
    return best;
}

struct BrTreeCode {
    Bytes header;
    Code actual;
};

BrTreeCode br_tree_code(unsigned size, unsigned symbol) {
    auto lengths = br_deep_tree(size, symbol);
    VectorSink out;
    BitWriter writer(out);
    br_complex_tree(writer, lengths);
    writer.finish();
    return {std::move(out.data), codes(lengths)[symbol]};
}

void br_dictionary_body(BitWriter &w, const BrDictionaryRef &ref, BrDistance distance,
                        bool full_trees) {
    static const auto commands = [] {
        std::array<BrTreeCode, 7> trees;
        for (unsigned length = 4; length <= 10; ++length)
            trees[length - 4] = br_tree_code(704, length == 10 ? 192 : 128 + length - 2);
        return trees;
    }();
    static const auto distances = [] {
        std::array<BrTreeCode, 520> trees;
        for (unsigned symbol = 0; symbol < trees.size(); ++symbol)
            trees[symbol] = br_tree_code(520, symbol);
        return trees;
    }();
    const auto &cmd = commands[ref.length - 4];
    const auto &dist = distances[distance.symbol];
    if (full_trees) {
        static const auto literal = br_tree_code(256, 0);
        w.bitstring(literal.header, BrFullLiteralTreeBits);
    } else {
        br_singleton(w, 0, 8); // mandatory unused literal tree in its smallest form
    }
    w.bitstring(cmd.header, 72 + 5 * 704);
    w.bitstring(dist.header, 72 + 5 * 520);
    w.put(cmd.actual);
    if (ref.length == 10)
        w.put(0, 1); // copy-length code 8 represents 10 or 11
    w.put(dist.actual);
    w.put(distance.extra, distance.width);
}

void br_compact(BitWriter &w, Reader &reader, unsigned length, bool last) {
    br_header(w, length, last);
    // All 256 literal codes have length 8. The only code-length symbol is 8.
    w.put(3, 2);
    for (unsigned i = 3; i < 18; ++i) {
        if (BrOrder[i] == 8)
            w.put(7, 4); // singleton code-length alphabet
        else
            w.put(0, 2);
    }
    unsigned ins = br_insert(length);
    unsigned cmd = (ins < 8 ? 0 : ins < 16 ? 256 : 448) + 8 * (ins % 8);
    br_singleton(w, cmd, 10);
    br_singleton(w, 0, 6);
    w.put(length - BrInserts[ins].base, BrInserts[ins].extra);
    static const auto literals = codes(std::vector<unsigned>(256, 8));
    unsigned pending = length;
    while (pending) {
        auto take = static_cast<unsigned>(std::min<std::size_t>(pending, reader.available()));
        if (!take)
            throw Error("source_changed");
        auto data = reader.data();
        for (unsigned i = 0; i < take; ++i)
            w.put(literals[data[i]]);
        pending -= take;
        reader.consume(take);
    }
}

std::uint64_t br_ceil(std::uint64_t n, unsigned divisor) {
    return n / divisor + (n % divisor != 0);
}

// A compact group has at most 2^24 literal bytes. Fill earlier groups first;
// at most one group is neither a singleton nor full. Planning stays O(1).
struct BrCompactGroups {
    std::uint64_t full = 0, singles = 0;
    unsigned partial = 0;
    BrCompactGroups(std::uint64_t bytes, std::uint64_t groups) {
        if (groups > bytes || groups < br_ceil(bytes, BrMaxBlock))
            throw Error("internal");
        auto extra = bytes - groups;
        full = extra / (BrMaxBlock - 1);
        auto tail = static_cast<unsigned>(extra % (BrMaxBlock - 1));
        partial = tail ? tail + 1 : 0;
        singles = groups - full - (partial != 0);
    }
};

EncodingPlan br_plan(std::uint64_t n, std::uint64_t wide, std::uint64_t compact, bool full_trees,
                     unsigned window = 16, unsigned *tail_bits = nullptr) {
    BrCompactGroups groups(n - wide, compact);
    std::uint64_t bytes = n - wide;
    unsigned remainder = br_window_code(window).size;
    auto bits = [&](std::uint64_t count, unsigned width) {
        bytes = add64(bytes, mul64(count / 8, width));
        auto tail = remainder + static_cast<unsigned>(count % 8) * width;
        bytes = add64(bytes, tail / 8);
        remainder = tail % 8;
    };
    auto compact_bits = [&](std::uint64_t count, unsigned size) {
        bits(count, 91 + 4 * (br_length_nibbles(size) - 4) + BrInserts[br_insert(size)].extra);
    };
    bits(wide, br_wide_bits(full_trees));
    compact_bits(groups.full, BrMaxBlock);
    if (groups.partial)
        compact_bits(1, groups.partial);
    compact_bits(groups.singles, 1);
    if (tail_bits)
        *tail_bits = remainder;
    unsigned literal_width = wide == n ? 15u : (wide ? 0u : 8u);
    EncodingPlan plan;
    plan.bloatli_window = window;
    plan.width = literal_width;
    plan.blocks = wide + compact;
    plan.packed_size = add64(bytes, remainder != 0);
    plan.lower_blocks = 0;
    plan.fat_blocks = wide;
    plan.xz_blocks = 1;
    plan.bloatli_full_trees = full_trees && wide != 0;
    return plan;
}

// A compressed last block and a non-last one have the same header length.
// Only use a separate two-bit terminator when it improves the rounded size.
EncodingPlan br_finish(EncodingPlan plan, unsigned tail, bool allow_marker, bool maximize,
                       double desired) {
    if (allow_marker && plan.bloatli_full_trees && (tail == 0 || tail == 7) &&
        (maximize || static_cast<long double>(desired) - plan.packed_size > 0.5L)) {
        plan.packed_size = add64(plan.packed_size, 1);
        plan.bloatli_end_marker = true;
    }
    return plan;
}
} // namespace

EncodingPlan plan_bloatli(std::uint64_t n, double desired, std::uint64_t cap, bool maximize,
                          bool pure, bool full_trees) {
    if (!n) {
        EncodingPlan empty{0, 1, 1, 0, 0};
        if (maximize && full_trees) {
            empty.bloatli_window = 17;
            empty.packed_size = 2;
        }
        return empty;
    }
    auto limit = cap ? std::min(n, cap) : n;
    auto least = br_ceil(n, BrMaxBlock);
    if (limit < least)
        throw Error("block_limit");
    auto max_wide = limit - br_ceil(n - limit, BrMaxBlock - 1);
    auto candidate_for = [&](std::uint64_t wide, std::uint64_t compact, unsigned window) {
        unsigned tail;
        auto plan = br_plan(n, wide, compact, full_trees, window, &tail);
        return br_finish(plan, tail, !cap || plan.blocks < cap, maximize, desired);
    };
    if (maximize)
        return candidate_for(max_wide, limit - max_wide, 17);
    auto best = br_plan(n, 0, least, full_trees);
    long double target = desired;
    if (pure || target <= best.packed_size)
        return best;
    auto fits = [&](std::uint64_t wide, std::uint64_t compact) {
        try {
            return br_plan(n, wide, compact, full_trees).packed_size <= target;
        } catch (const Error &e) {
            if (e.key != "size_overflow")
                throw;
            return false;
        }
    };
    auto last_fit = [](std::uint64_t lo, std::uint64_t hi, const auto &predicate) {
        while (lo < hi) {
            auto mid = lo + (hi - lo) / 2 + (hi - lo) % 2;
            if (predicate(mid))
                lo = mid;
            else
                hi = mid - 1;
        }
        return lo;
    };
    auto consider = [&](std::uint64_t wide, std::uint64_t compact) {
        try {
            for (unsigned window : {16u, 17u}) {
                auto candidate = candidate_for(wide, compact, window);
                if (std::abs(static_cast<long double>(candidate.packed_size) - target) <
                    std::abs(static_cast<long double>(best.packed_size) - target))
                    best = candidate;
            }
        } catch (const Error &e) {
            if (e.key != "size_overflow")
                throw;
        }
    };
    auto wide = last_fit(0, max_wide, [&](std::uint64_t count) {
        return fits(count, br_ceil(n - count, BrMaxBlock));
    });
    if (wide < max_wide)
        consider(wide + 1, br_ceil(n - wide - 1, BrMaxBlock));
    // Replace a few wide blocks with compact blocks to reduce rounding error.
    auto stop = wide - std::min<std::uint64_t>(wide, 16);
    for (;;) {
        auto min_c = br_ceil(n - wide, BrMaxBlock);
        auto max_c = limit - wide;
        auto compact = last_fit(min_c, max_c, [&](std::uint64_t c) { return fits(wide, c); });
        consider(wide, compact);
        if (compact < max_c)
            consider(wide, compact + 1);
        if (wide == stop || best.packed_size == target)
            break;
        --wide;
    }
    return best;
}

EncodingPlan plan_bloatli_dictionary(Source &source, std::uint64_t n, EncodingPlan base,
                                     double desired, bool maximize, bool allow_marker,
                                     const Control &control) {
    struct Candidate {
        EncodingPlan plan;
        unsigned tail = 0;
        bool done = false;
    };
    std::vector<Candidate> candidates;
    auto add_window = [&](unsigned window) {
        Candidate c;
        c.plan = br_plan(n, base.fat_blocks, base.blocks - base.fat_blocks,
                         base.bloatli_full_trees, window, &c.tail);
        candidates.push_back(c);
    };
    if (!maximize)
        add_window(16);
    add_window(17);
    // Distance widths never decrease with history. Among four-bit headers
    // the smallest window covering the input ties WBITS=24, or use 24.
    if (n - 1 > br_window_limit(17)) {
        unsigned window = 18;
        while (window < 24 && n - 1 > br_window_limit(window))
            ++window;
        add_window(window);
    }
    auto better = [&](std::uint64_t a, std::uint64_t b) {
        if (maximize)
            return a > b;
        return std::abs(static_cast<long double>(a) - desired) <
               std::abs(static_cast<long double>(b) - desired);
    };
    auto best_plan = [&] {
        auto best = base;
        for (const auto &c : candidates) {
            auto finished = br_finish(c.plan, c.tail, allow_marker, maximize, desired);
            if (better(finished.packed_size, best.packed_size))
                best = finished;
        }
        return best;
    };
    const auto &refs = br_references();
    unsigned fixed_extra = base.bloatli_full_trees ? 0 : BrDictionaryBits - BrWideBits;
    const auto first = n - base.fat_blocks;
    Reader reader(source, n, control);
    std::uint64_t position = 0;
    while (auto count = reader.available()) {
        auto skip = first > position ? std::min<std::uint64_t>(first - position, count) : 0;
        for (std::size_t i = static_cast<std::size_t>(skip); i < count; ++i) {
            const auto &choices = refs[reader.data()[i]];
            if (!choices.farthest.length)
                continue;
            for (auto &c : candidates) {
                if (c.done)
                    continue;
                auto match = br_match(choices, position + i, c.plan.bloatli_window);
                auto bits = c.tail + fixed_extra + match.extra_bits();
                auto next = add64(c.plan.packed_size - (c.tail != 0), (bits + 7) / 8);
                if (!maximize && !better(next, c.plan.packed_size)) {
                    c.done = true;
                    continue;
                }
                c.tail = bits % 8;
                c.plan.packed_size = next;
                ++c.plan.bloatli_dictionary_blocks;
                if (!maximize && next == desired)
                    return c.plan;
            }
            if (!maximize && std::all_of(candidates.begin(), candidates.end(),
                                         [](const Candidate &c) { return c.done; }))
                return best_plan();
        }
        position += count;
        reader.consume(count);
    }
    reader.finish();
    return best_plan();
}

Checksums stream_bloatli(Source &source, std::uint64_t n, const EncodingPlan &plan, Sink &output,
                         const Control &control) {
    Reader reader(source, n, control);
    BitWriter writer(output);
    writer.put(br_window_code(plan.bloatli_window));
    if (!n) {
        writer.put(3, 2); // the single required, final empty meta-block
    } else {
        auto wide = plan.fat_blocks;
        if (wide > plan.blocks || wide > n)
            throw Error("internal");
        BrCompactGroups groups(n - wide, plan.blocks - wide);
        auto remaining = add64(plan.blocks, plan.bloatli_end_marker);
        auto emit_compact = [&](unsigned size) {
            control.check();
            br_compact(writer, reader, size, --remaining == 0);
        };
        for (std::uint64_t i = 0; i < groups.full; ++i)
            emit_compact(BrMaxBlock);
        if (groups.partial)
            emit_compact(groups.partial);
        for (std::uint64_t i = 0; i < groups.singles; ++i)
            emit_compact(1);
        auto dictionary_left = plan.bloatli_dictionary_blocks;
        for (std::uint64_t i = 0; i < wide; ++i) {
            control.check();
            if (!reader.available())
                throw Error("source_changed");
            auto byte = reader.data()[0];
            bool dictionary = dictionary_left && br_references()[byte].farthest.length;
            br_header(writer, 1, --remaining == 0, dictionary || plan.bloatli_full_trees);
            if (dictionary) {
                auto match = br_match(br_references()[byte], n - wide + i, plan.bloatli_window);
                br_dictionary_body(writer, match.ref, match.distance, plan.bloatli_full_trees);
                --dictionary_left;
            } else {
                writer.bitstring(br_wide_bodies(plan.bloatli_full_trees)[byte],
                                 br_wide_bits(plan.bloatli_full_trees) - 33);
            }
            reader.consume(1);
        }
        if (dictionary_left)
            throw Error("source_changed");
        if (plan.bloatli_end_marker)
            writer.put(3, 2);
    }
    if (writer.finish() != plan.packed_size)
        throw Error("internal");
    return reader.finish();
}
} // namespace evihcra
