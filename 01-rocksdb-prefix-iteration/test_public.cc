#include "../common/test_util.h"
#include "kv.h"
#include "test_fixture.h"

#include <string>
#include <vector>

namespace
{

    using test_fixture_01::collect;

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
    RUN_TEST(case_01);
    RUN_TEST(case_02);
    RUN_TEST(case_03);
    RUN_TEST(case_04);
    RUN_TEST(case_05);
    RUN_TEST(case_06);
    RUN_TEST(case_07);
    RUN_TEST(case_08);
    RUN_TEST(case_09);
    RUN_TEST(case_10);
    RUN_TEST(case_11);
    RUN_TEST(case_12);

    return test_util::report("public tests");
}
