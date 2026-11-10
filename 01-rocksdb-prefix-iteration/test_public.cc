#include "kv.h"

#include <cstdio>
#include <string>
#include <vector>

namespace
{

    int failures = 0;

#define CHECK(cond)                                                                                                    \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            std::fprintf(stderr, "FAIL %s:%d [%s()]: %s\n", __FILE__, __LINE__, __func__, #cond);                      \
            ++failures;                                                                                                \
        }                                                                                                              \
    } while (0)

    std::vector<std::string> collect(kv::Store::Iterator it)
    {
        std::vector<std::string> out;
        for (; it.valid(); it.next()) {
            auto k = it.key();
            out.emplace_back(k.data(), k.size());  // 隐式构造string, 把只读的string_view转化为"拥有"性质的string
        }
        return out;
    }

    void case_01()
    {
        kv::Store s;
        s.put("P", "K", "V");
        std::string v;
        CHECK(s.get("P", "K", &v));
        CHECK(v == "V");
        CHECK(!s.get("P", "X", &v));
        s.erase("P", "K");
        CHECK(!s.get("P", "K", &v));
    }

    void case_02()
    {
        kv::Store s;
        s.put("A", "k1", "v1");
        s.put("A", "k2", "v2");
        s.put("B", "k3", "v3");

        auto got = collect(s.iterate("A"));
        CHECK(got.size() == 2);
        CHECK(got.size() == 2 && got[0] == "k1" && got[1] == "k2");
    }

    void case_03()
    {
        kv::Store s;
        s.put("A", "a", "1");
        std::string tail(1, '\xff');
        tail += "z";
        s.put("A", tail, "2");

        auto got = collect(s.iterate("A"));
        CHECK(got.size() == 2);
    }

    void case_04()
    {
        kv::Store s;
        std::string prefix(1, '\xff');
        std::string tail(1, '\xff');
        tail += "tail";
        s.put(prefix, "k", "1");
        s.put(prefix, tail, "2");

        auto got = collect(s.iterate(prefix));
        CHECK(got.size() == 2);
    }

    void case_05()
    {
        kv::Store s;
        s.put("A", "", "empty");
        s.put("A", "a", "1");

        auto got = collect(s.iterate("A"));
        CHECK(got.size() == 2);
        CHECK(got.size() == 2 && got[0] == "" && got[1] == "a");
    }

    void case_06()
    {
        kv::Store s;
        s.put("A", "x", "1");
        s.put("AB", "y", "2");

        auto got = collect(s.iterate(""));
        CHECK(got.size() == 2);
        CHECK(got.size() == 2 && got[0] == kv::combine("A", "x"));
        CHECK(got.size() == 2 && got[1] == kv::combine("AB", "y"));
    }

    void case_07()
    {
        kv::Store s;
        s.put("A", "x", "1");
        CHECK(collect(s.iterate("nope")).empty());
    }

    void case_08()
    {
        kv::Store s;
        s.put("A", "a", "1");
        s.put("AB", "b", "2");
        s.put("A", "c", "3");

        auto got = collect(s.iterate_wholespace("A"));
        CHECK(got.size() == 2);
        for (const auto& k : got) {
            CHECK(k == "a" || k == "c");
        }
    }

    void case_09()
    {
        std::string out;
        CHECK(kv::prefix_end("A", &out));
        CHECK(out == "B");

        std::string a_ff = "A";
        a_ff.push_back('\xff');
        CHECK(kv::prefix_end(a_ff, &out));
        CHECK(out == "B");

        CHECK(!kv::prefix_end("", &out));

        std::string all_ff(2, '\xff');
        CHECK(!kv::prefix_end(all_ff, &out));
    }

    void case_10()
    {
        kv::Store big;
        for (int i = 0; i < 10000; ++i) {
            char buf[8];
            std::snprintf(buf, sizeof(buf), "%04d", i);
            big.put("hot", buf, "v");
        }

        big.reset_stats();
        auto it = big.iterate("hot", "5000", "5100");
        auto got = collect(it);
        CHECK(got.size() == 100);
        CHECK(got.size() == 100 && got.front() == "5000");
        CHECK(got.size() == 100 && got.back() == "5099");
        CHECK(big.keys_scanned() <= 105);
    }

    void case_11()
    {
        kv::Store s;
        s.put("A", "a", "1");
        s.put("A", "b", "2");
        s.put("A", "c", "3");

        auto got = collect(s.iterate("A", "a", "c"));
        CHECK(got.size() == 2);
        CHECK(got.size() == 2 && got[0] == "a" && got[1] == "b");
    }

    void case_12()
    {
        kv::Store s;
        s.put("A", "a", "1");
        CHECK(collect(s.iterate("A", "a", "a")).empty());
    }

}  // namespace

int main()
{
    case_01();
    case_02();
    case_03();
    case_04();
    case_05();
    case_06();
    case_07();
    case_08();
    case_09();
    case_10();
    case_11();
    case_12();

    if (failures == 0) {
        std::printf("all public tests passed\n");
        return 0;
    }
    std::fprintf(stderr, "%d public test(s) failed\n", failures);
    return 1;
}
