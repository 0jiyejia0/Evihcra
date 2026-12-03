// Bloatli: deliberately expansive RFC 7932 encoding.
#include "codec_io.hpp"
#include <cmath>

namespace evihcra {
namespace {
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

// Derived from RFC 7932 Appendices A and B. For each output byte retain
// the largest word_id among the unadorned trims that leave exactly one
// byte. A zero length selects the literal path. The decoder uses only its
// built-in dictionary; the encoder needs no copy of that dictionary.
constexpr BrDictionaryRef BrRefs[256] = {
    {57340, 8},  {57339, 8},  {50169, 8},  {57342, 8},  {50157, 8},  {0, 0},      {0, 0},
    {57343, 8},  {57341, 8},  {83807, 7},  {129641, 6}, {0, 0},      {0, 0},      {80487, 6},
    {0, 0},      {57328, 8},  {57331, 8},  {0, 0},      {0, 0},      {0, 0},      {0, 0},
    {0, 0},      {0, 0},      {57330, 8},  {57333, 8},  {0, 0},      {0, 0},      {0, 0},
    {0, 0},      {0, 0},      {0, 0},      {57332, 8},  {129631, 6}, {116222, 7}, {129585, 6},
    {115754, 7}, {49343, 8},  {27266, 4},  {129440, 6}, {116224, 7}, {116571, 7}, {129491, 6},
    {82709, 7},  {35491, 5},  {129477, 6}, {129633, 6}, {129630, 6}, {116623, 7}, {129625, 6},
    {129504, 6}, {129617, 6}, {129363, 6}, {27508, 4},  {129593, 6}, {27499, 4},  {27498, 4},
    {43569, 5},  {35415, 5},  {129635, 6}, {116608, 7}, {129644, 6}, {129605, 6}, {129642, 6},
    {116536, 7}, {0, 0},      {129552, 6}, {129614, 6}, {129575, 6}, {129495, 6}, {129331, 6},
    {129485, 6}, {129238, 6}, {129437, 6}, {129624, 6}, {116529, 7}, {116473, 7}, {129134, 6},
    {129589, 6}, {129534, 6}, {129620, 6}, {129611, 6}, {0, 0},      {129286, 6}, {129615, 6},
    {129531, 6}, {129439, 6}, {116620, 7}, {116618, 7}, {0, 0},      {116530, 7}, {27297, 4},
    {116176, 7}, {116573, 7}, {114977, 7}, {0, 0},      {129542, 6}, {0, 0},      {130800, 6},
    {130810, 6}, {130814, 6}, {130767, 6}, {130813, 6}, {130805, 6}, {130783, 6}, {130808, 6},
    {130721, 6}, {130910, 6}, {129602, 6}, {130803, 6}, {130791, 6}, {130761, 6}, {130774, 6},
    {130804, 6}, {130738, 6}, {130766, 6}, {130797, 6}, {130809, 6}, {130811, 6}, {130788, 6},
    {129636, 6}, {83814, 7},  {129146, 6}, {81634, 6},  {116566, 7}, {129561, 6}, {129496, 6},
    {0, 0},      {0, 0},      {81798, 6},  {81859, 6},  {81721, 6},  {81910, 6},  {81916, 6},
    {81914, 6},  {81913, 6},  {81899, 6},  {81873, 6},  {81843, 6},  {81880, 6},  {81784, 6},
    {81295, 6},  {81494, 6},  {81483, 6},  {81779, 6},  {81698, 6},  {81480, 6},  {81440, 6},
    {81269, 6},  {81467, 6},  {81756, 6},  {81284, 6},  {81796, 6},  {81287, 6},  {81430, 6},
    {81470, 6},  {81435, 6},  {81759, 6},  {81488, 6},  {81726, 6},  {81436, 6},  {83862, 7},
    {83954, 7},  {81448, 6},  {81493, 6},  {81323, 6},  {81485, 6},  {81465, 6},  {81903, 6},
    {81919, 6},  {81891, 6},  {81906, 6},  {81850, 6},  {81786, 6},  {81852, 6},  {81790, 6},
    {81912, 6},  {81844, 6},  {81918, 6},  {81794, 6},  {81909, 6},  {81735, 6},  {81874, 6},
    {81831, 6},  {81823, 6},  {81791, 6},  {81911, 6},  {81704, 6},  {81676, 6},  {81731, 6},
    {81482, 6},  {81764, 6},  {81746, 6},  {0, 0},      {0, 0},      {0, 0},      {130796, 6},
    {61223, 9},  {0, 0},      {0, 0},      {0, 0},      {0, 0},      {0, 0},      {0, 0},
    {0, 0},      {0, 0},      {0, 0},      {0, 0},      {0, 0},      {130886, 6}, {130887, 6},
    {0, 0},      {0, 0},      {0, 0},      {0, 0},      {0, 0},      {66325, 10}, {131071, 6},
    {131070, 6}, {0, 0},      {0, 0},      {0, 0},      {0, 0},      {0, 0},      {0, 0},
    {130950, 6}, {0, 0},      {24079, 4},  {0, 0},      {130639, 6}, {130646, 6}, {130644, 6},
    {130645, 6}, {130631, 6}, {130636, 6}, {0, 0},      {0, 0},      {27399, 4},  {61228, 9},
    {0, 0},      {0, 0},      {0, 0},      {0, 0},      {0, 0},      {0, 0},      {0, 0},
    {0, 0},      {0, 0},      {0, 0},      {0, 0},      {0, 0},      {0, 0},      {0, 0},
    {0, 0},      {0, 0},      {0, 0},      {57335, 8},
};

struct BrDistance {
    unsigned symbol, extra, width;
};

BrDistance br_dictionary_distance(const BrDictionaryRef &ref, std::uint64_t position) {
    // All selected references use a distance beyond the direct codes.
    // Invert the postfix-distance formula in RFC 7932 section 4.
    unsigned distance =
        static_cast<unsigned>(std::min<std::uint64_t>(position, 65520)) + 1 + ref.word_id;
    unsigned adjusted = ((distance - 121) >> 3) + 4;
    unsigned width = 1;
    while ((4u << width) <= adjusted)
        ++width;
    unsigned half = (adjusted >> width) - 2;
    unsigned group = 2 * (width - 1) + half;
    return {136 + 8 * group + ((distance - 121) & 7), adjusted - ((2 + half) << width), width};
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
                     unsigned *tail_bits = nullptr) {
    BrCompactGroups groups(n - wide, compact);
    std::uint64_t bytes = n - wide;
    unsigned remainder = 1; // WBITS=16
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
    plan.width = literal_width;
    plan.blocks = wide + compact;
    plan.packed_size = add64(bytes, remainder != 0);
    plan.lower_blocks = 0;
    plan.fat_blocks = wide;
    plan.xz_blocks = 1;
    plan.bloatli_full_trees = full_trees && wide != 0;
    return plan;
}
} // namespace

EncodingPlan plan_bloatli(std::uint64_t n, double desired, std::uint64_t cap, bool maximize,
                          bool pure, bool full_trees) {
    if (!n)
        return {0, 1, 1, 0, 0};
    auto limit = cap ? std::min(n, cap) : n;
    auto least = br_ceil(n, BrMaxBlock);
    if (limit < least)
        throw Error("block_limit");
    auto max_wide = limit - br_ceil(n - limit, BrMaxBlock - 1);
    if (maximize)
        return br_plan(n, max_wide, limit - max_wide, full_trees);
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
            auto candidate = br_plan(n, wide, compact, full_trees);
            if (std::abs(static_cast<long double>(candidate.packed_size) - target) <
                std::abs(static_cast<long double>(best.packed_size) - target))
                best = candidate;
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
                                     double desired, bool maximize, const Control &control) {
    unsigned tail = 0;
    br_plan(n, base.fat_blocks, base.blocks - base.fat_blocks, base.bloatli_full_trees, &tail);
    // With three full tables both block kinds have equal fixed costs.
    unsigned fixed_extra = base.bloatli_full_trees ? 0 : BrDictionaryBits - BrWideBits;
    auto whole = base.packed_size - (tail != 0);
    const auto first = n - base.fat_blocks;
    Reader reader(source, n, control);
    std::uint64_t position = 0;
    while (auto count = reader.available()) {
        auto skip = first > position ? std::min<std::uint64_t>(first - position, count) : 0;
        for (std::size_t i = static_cast<std::size_t>(skip); i < count; ++i) {
            const auto &ref = BrRefs[reader.data()[i]];
            if (!ref.length)
                continue;
            auto distance = br_dictionary_distance(ref, position + i);
            auto bits = tail + fixed_extra + distance.width + (ref.length == 10);
            auto floor = add64(whole, bits / 8);
            auto next = add64(floor, bits % 8 != 0);
            if (!maximize && std::abs(static_cast<long double>(next) - desired) >=
                                 std::abs(static_cast<long double>(base.packed_size) - desired))
                return base; // later qualifying blocks only add more bytes
            whole = floor;
            tail = bits % 8;
            base.packed_size = next;
            ++base.bloatli_dictionary_blocks;
        }
        position += count;
        reader.consume(count);
    }
    reader.finish();
    return base;
}

Checksums stream_bloatli(Source &source, std::uint64_t n, const EncodingPlan &plan, Sink &output,
                         const Control &control) {
    Reader reader(source, n, control);
    BitWriter writer(output);
    writer.put(0, 1); // 16-bit window; no history is referenced
    if (!n) {
        writer.put(3, 2); // the single required, final empty meta-block
    } else {
        auto wide = plan.fat_blocks;
        if (wide > plan.blocks || wide > n)
            throw Error("internal");
        BrCompactGroups groups(n - wide, plan.blocks - wide);
        auto remaining = plan.blocks;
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
            const auto &ref = BrRefs[byte];
            bool dictionary = dictionary_left && ref.length;
            br_header(writer, 1, --remaining == 0, dictionary || plan.bloatli_full_trees);
            if (dictionary) {
                auto distance = br_dictionary_distance(ref, n - wide + i);
                br_dictionary_body(writer, ref, distance, plan.bloatli_full_trees);
                --dictionary_left;
            } else {
                writer.bitstring(br_wide_bodies(plan.bloatli_full_trees)[byte],
                                 br_wide_bits(plan.bloatli_full_trees) - 33);
            }
            reader.consume(1);
        }
        if (dictionary_left)
            throw Error("source_changed");
    }
    if (writer.finish() != plan.packed_size)
        throw Error("internal");
    return reader.finish();
}
} // namespace evihcra
