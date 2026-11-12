#include "key_codec.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

namespace
{
    int failures = 0;

#define CHECK(cond)                                                                                                    \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                                       \
            ++failures;                                                                                                \
        }                                                                                                              \
    } while (0)

    std::string bytes(std::initializer_list<int> xs)
    {
        std::string s;
        for (int x : xs) {
            s.push_back(static_cast<char>(x));
        }
        return s;
    }

    bs::ObjectKey make_key()
    {
        bs::ObjectKey k;
        k.shard = 3;
        k.pool = 7;
        k.hash = 0x12345678;
        k.nspace = "ns";
        k.name = "obj";
        k.snap = 0x0102030405060708ull;
        k.generation = 0x1112131415161718ull;
        return k;
    }

    bool same(const bs::ObjectKey& a, const bs::ObjectKey& b)
    {
        return a.shard == b.shard && a.pool == b.pool && a.hash == b.hash && a.nspace == b.nspace && a.name == b.name &&
               a.snap == b.snap && a.generation == b.generation;
    }

    void check_order(const bs::ObjectKey& a, const bs::ObjectKey& b)
    {
        int logical = bs::compare_logical(a, b);
        int encoded = bs::encode_object(a).compare(bs::encode_object(b));
        CHECK((logical < 0) == (encoded < 0));
        CHECK((logical == 0) == (encoded == 0));
    }

    void case_01_roundtrip()
    {
        bs::ObjectKey in = make_key();
        bs::ObjectKey out;
        CHECK(bs::decode_object(bs::encode_object(in), &out));
        CHECK(same(in, out));
    }

    void case_02_numeric_order()
    {
        const std::vector<uint64_t> values = {0,
                                              1,
                                              0x7f,
                                              0x80,
                                              0xff,
                                              0x100,
                                              0xffff,
                                              0x10000,
                                              0xffffffffull,
                                              0x100000000ull,
                                              std::numeric_limits<uint64_t>::max()};

        for (std::size_t i = 0; i + 1 < values.size(); ++i) {
            bs::ObjectKey a = make_key();
            bs::ObjectKey b = make_key();
            a.snap = values[i];
            b.snap = values[i + 1];
            check_order(a, b);
        }
        for (std::size_t i = 0; i + 1 < values.size(); ++i) {
            bs::ObjectKey a = make_key();
            bs::ObjectKey b = make_key();
            a.generation = values[i];
            b.generation = values[i + 1];
            check_order(a, b);
        }
    }

    void case_03_signed_order()
    {
        const std::vector<int32_t> shards = {-128, -1, 0, 1, 127};
        for (std::size_t i = 0; i + 1 < shards.size(); ++i) {
            bs::ObjectKey a = make_key();
            bs::ObjectKey b = make_key();
            a.shard = shards[i];
            b.shard = shards[i + 1];
            check_order(a, b);

            bs::ObjectKey out;
            CHECK(bs::decode_object(bs::encode_object(a), &out));
            CHECK(out.shard == a.shard);
        }

        const std::vector<int64_t> pools = {std::numeric_limits<int64_t>::min(), -2, -1, 0, 1, 2,
                                            std::numeric_limits<int64_t>::max()};
        for (std::size_t i = 0; i + 1 < pools.size(); ++i) {
            bs::ObjectKey a = make_key();
            bs::ObjectKey b = make_key();
            a.pool = pools[i];
            b.pool = pools[i + 1];
            check_order(a, b);

            bs::ObjectKey out;
            CHECK(bs::decode_object(bs::encode_object(a), &out));
            CHECK(out.pool == a.pool);
        }
    }

    void case_04_binary_strings()
    {
        const std::vector<std::string> values = {
            "",    "a",   "ab",  bytes({0x00}),           bytes({0xff}),           "!", "#", "~",
            "a!b", "a#b", "a~b", bytes({'a', 0x00, 'b'}), bytes({'a', 0xff, 'b'}),
        };

        for (const auto& v : values) {
            for (int field = 0; field < 2; ++field) {
                bs::ObjectKey in = make_key();
                if (field == 0) {
                    in.nspace = v;
                } else {
                    in.name = v;
                }
                bs::ObjectKey out;
                CHECK(bs::decode_object(bs::encode_object(in), &out));
                CHECK(same(in, out));
            }
        }

        for (std::size_t i = 0; i + 1 < values.size(); ++i) {
            bs::ObjectKey a = make_key();
            bs::ObjectKey b = make_key();
            a.name = values[i];
            b.name = values[i + 1];
            check_order(a, b);
        }
    }

    void case_05_prefix_grouping()
    {
        bs::ObjectKey a = make_key();
        bs::ObjectKey b = make_key();
        b.nspace = "other";
        b.name = "other";
        b.snap = 99;
        b.generation = 100;

        CHECK(bs::encode_prefix(a).size() == bs::kPrefixLen);
        CHECK(bs::encode_object(a).compare(0, bs::kPrefixLen, bs::encode_prefix(a)) == 0);
        CHECK(bs::encode_prefix(a) == bs::encode_prefix(b));

        bs::ObjectKey c = make_key();
        c.pool += 1;
        CHECK(bs::encode_prefix(a) != bs::encode_prefix(c));
    }

    void case_06_omap_order()
    {
        const std::vector<uint32_t> offsets = {0, 1, 255, 256, 65535, 65536, std::numeric_limits<uint32_t>::max()};
        bs::ObjectKey k = make_key();

        for (std::size_t i = 0; i + 1 < offsets.size(); ++i) {
            std::string a = bs::encode_omap(k, offsets[i]);
            std::string b = bs::encode_omap(k, offsets[i + 1]);
            CHECK(a < b);
        }

        for (uint32_t offset : offsets) {
            bs::ObjectKey out;
            uint32_t got = 0;
            CHECK(bs::decode_omap(bs::encode_omap(k, offset), &out, &got));
            CHECK(same(k, out));
            CHECK(got == offset);
        }
    }

    void case_07_decode_invalid()
    {
        bs::ObjectKey k = make_key();
        bs::ObjectKey out;

        CHECK(!bs::decode_object("", &out));
        CHECK(!bs::decode_object(std::string(bs::kPrefixLen, 'x'), &out));

        std::string encoded = bs::encode_object(k);
        CHECK(!bs::decode_object(encoded.substr(0, encoded.size() - 1), &out));

        std::string wrong_suffix = encoded;
        wrong_suffix.back() = 'z';
        CHECK(!bs::decode_object(wrong_suffix, &out));

        std::string extra = encoded;
        extra.push_back('x');
        CHECK(!bs::decode_object(extra, &out));

        std::string bad_hex = bs::encode_prefix(k);
        bad_hex += "#zz!";
        bad_hex += "!=";
        bad_hex.append(16, '\0');
        bad_hex.push_back('o');
        CHECK(!bs::decode_object(bad_hex, &out));
    }

    void case_08_suffixes()
    {
        bs::ObjectKey k = make_key();
        CHECK(bs::encode_object(k).back() == 'o');
        CHECK(bs::encode_omap(k, 0).back() == 'x');

        bs::ObjectKey out;
        uint32_t offset = 0;
        CHECK(!bs::decode_object(bs::encode_omap(k, 0), &out));
        CHECK(!bs::decode_omap(bs::encode_object(k), &out, &offset));
    }

    void case_09_pool_extremes()
    {
        const std::vector<int64_t> pools = {
            std::numeric_limits<int64_t>::min(),     std::numeric_limits<int64_t>::min() + 1, -1, 0, 1,
            std::numeric_limits<int64_t>::max() - 1, std::numeric_limits<int64_t>::max(),
        };

        for (std::size_t i = 0; i + 1 < pools.size(); ++i) {
            bs::ObjectKey a = make_key();
            bs::ObjectKey b = make_key();
            a.pool = pools[i];
            b.pool = pools[i + 1];
            check_order(a, b);
        }

        for (int64_t pool : pools) {
            bs::ObjectKey in = make_key();
            in.pool = pool;
            bs::ObjectKey out;
            CHECK(bs::decode_object(bs::encode_object(in), &out));
            CHECK(out.pool == pool);
        }
    }

    void case_10_empty_strings()
    {
        bs::ObjectKey in = make_key();
        in.nspace.clear();
        in.name.clear();
        bs::ObjectKey out;
        CHECK(bs::decode_object(bs::encode_object(in), &out));
        CHECK(same(in, out));
    }

    void case_11_full_order()
    {
        std::vector<bs::ObjectKey> keys;
        for (int32_t shard : {-1, 0, 1}) {
            for (int64_t pool : {-1, 0, 1}) {
                for (uint32_t hash : {0u, 1u, 0xffu, 0x100u}) {
                    for (const std::string ns : {"", "a", "b"}) {
                        for (uint64_t snap : {0ull, 1ull, 0xffull, 0x100ull}) {
                            bs::ObjectKey k;
                            k.shard = shard;
                            k.pool = pool;
                            k.hash = hash;
                            k.nspace = ns;
                            k.name = "obj";
                            k.snap = snap;
                            k.generation = 0;
                            keys.push_back(k);
                        }
                    }
                }
            }
        }

        std::vector<bs::ObjectKey> by_logical = keys;
        std::sort(by_logical.begin(), by_logical.end(),
                  [](const bs::ObjectKey& a, const bs::ObjectKey& b) { return bs::compare_logical(a, b) < 0; });

        std::vector<bs::ObjectKey> by_encoded = keys;
        std::sort(by_encoded.begin(), by_encoded.end(), [](const bs::ObjectKey& a, const bs::ObjectKey& b)
                  { return bs::encode_object(a) < bs::encode_object(b); });

        CHECK(by_logical.size() == by_encoded.size());
        bool order_ok = true;
        for (std::size_t i = 0; i < by_logical.size(); ++i) {
            order_ok = order_ok && same(by_logical[i], by_encoded[i]);
        }
        CHECK(order_ok);
    }

    void case_12_shard_range()
    {
        bool roundtrip_ok = true;
        for (int32_t shard = -128; shard <= 127; ++shard) {
            bs::ObjectKey in = make_key();
            in.shard = shard;
            bs::ObjectKey out;
            if (!bs::decode_object(bs::encode_object(in), &out) || out.shard != shard) {
                roundtrip_ok = false;
            }
        }
        CHECK(roundtrip_ok);

        bool order_ok = true;
        for (int32_t shard = -128; shard < 127; ++shard) {
            bs::ObjectKey a = make_key();
            bs::ObjectKey b = make_key();
            a.shard = shard;
            b.shard = shard + 1;
            if (!(bs::encode_object(a) < bs::encode_object(b))) {
                order_ok = false;
            }
        }
        CHECK(order_ok);
    }

}  // namespace

int main()
{
    case_01_roundtrip();
    case_02_numeric_order();
    case_03_signed_order();
    case_04_binary_strings();
    case_05_prefix_grouping();
    case_06_omap_order();
    case_07_decode_invalid();
    case_08_suffixes();
    case_09_pool_extremes();
    case_10_empty_strings();
    case_11_full_order();
    case_12_shard_range();

    if (failures == 0) {
        std::printf("all public tests passed\n");
        return 0;
    }
    std::fprintf(stderr, "%d public test(s) failed\n", failures);
    return 1;
}
