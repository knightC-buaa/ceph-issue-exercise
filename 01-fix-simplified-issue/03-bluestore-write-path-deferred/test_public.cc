#include "../common/test_util.h"
#include "store.h"
#include "test_fixture.h"

#include <string>

namespace
{

    using test_fixture_03::B;
    using test_fixture_03::blk;
    using test_fixture_03::blocks;

    void case_01_basic()
    {
        bs::Store s;
        std::string data = blocks({'a', 'b', 'c', 'd'});
        CHECK(s.write("obj", 0, data) == 0);
        CHECK(s.read("obj", 0, data.size()) == data);
        CHECK(s.object_size("obj") == data.size());
        CHECK(s.read("missing", 0, 10) == std::string(10, '\0'));
    }

    void case_02_spanning_overwrite()
    {
        bs::Store s;
        CHECK(s.write("obj", 0, blocks({'a', 'b'})) == 0);
        CHECK(s.write("obj", 4 * B, blocks({'e', 'f'})) == 0);
        CHECK(s.write("obj", 2 * B, blocks({'c', 'd'})) == 0);
        CHECK(s.read("obj", 0, 6 * B) == blocks({'a', 'b', 'c', 'd', 'e', 'f'}));

        CHECK(s.write("obj", 1 * B, blocks({'X', 'Y'})) == 0);
        CHECK(s.read("obj", 0, 6 * B) == blocks({'a', 'X', 'Y', 'd', 'e', 'f'}));
        CHECK(s.object_size("obj") == 6 * B);
    }

    void case_03_single_extent_overwrite()
    {
        bs::Store s;
        CHECK(s.write("obj", 0, blocks({'a', 'b', 'c', 'd'})) == 0);
        CHECK(s.write("obj", 1 * B, blk('X')) == 0);
        CHECK(s.read("obj", 0, 4 * B) == blocks({'a', 'X', 'c', 'd'}));
    }

    void case_04_gap_and_extend()
    {
        bs::Store s;
        CHECK(s.write("obj", 0, blocks({'a', 'b'})) == 0);
        CHECK(s.write("obj", 4 * B, blocks({'e', 'f'})) == 0);
        CHECK(s.object_size("obj") == 6 * B);
        CHECK(s.read("obj", 0, 6 * B) == blocks({'a', 'b', 0, 0, 'e', 'f'}));
    }

    void case_05_crash_before_commit()
    {
        bs::Store s;
        CHECK(s.write("obj", 0, blocks({'a', 'b', 'c', 'd'})) == 0);

        s.fail_next_commit();
        CHECK(s.write("obj", 1 * B, blk('X')) == bs::Store::kIOError);

        s.crash();
        CHECK(s.reopen() == 0);
        CHECK(s.object_size("obj") == 4 * B);
        CHECK(s.read("obj", 0, 4 * B) == blocks({'a', 'b', 'c', 'd'}));
    }

    void case_06_crash_after_commit_before_sync()
    {
        bs::Store s;
        CHECK(s.write("obj", 0, blocks({'a', 'b'})) == 0);

        s.fail_next_sync();
        int r = s.write("obj", 2 * B, blocks({'X', 'Y'}));
        CHECK(r == bs::Store::kIOError);

        s.crash();
        CHECK(s.reopen() == 0);

        uint64_t size = s.object_size("obj");
        std::string got = s.read("obj", 0, 4 * B);
        bool old_ok = (size == 2 * B && got.substr(0, 2 * B) == blocks({'a', 'b'}));
        bool new_ok = (size == 4 * B && got == blocks({'a', 'b', 'X', 'Y'}));
        CHECK(old_ok || new_ok);
    }

    void case_07_reopen_idempotent()
    {
        bs::Store s;
        std::string data = blocks({'a', 'b', 'c', 'd'});
        CHECK(s.write("obj", 0, data) == 0);

        s.crash();
        CHECK(s.reopen() == 0);
        CHECK(s.read("obj", 0, data.size()) == data);
        CHECK(s.free_blocks() == bs::kBlockCount - 4);

        s.crash();
        CHECK(s.reopen() == 0);
        CHECK(s.read("obj", 0, data.size()) == data);
        CHECK(s.free_blocks() == bs::kBlockCount - 4);
    }

    void case_08_failed_write_no_leak()
    {
        bs::Store s;
        CHECK(s.write("obj", 0, blocks({'a', 'b'})) == 0);
        CHECK(s.free_blocks() == bs::kBlockCount - 2);

        s.fail_next_commit();
        CHECK(s.write("obj", 2 * B, blocks({'X', 'Y'})) == bs::Store::kIOError);
        CHECK(s.free_blocks() == bs::kBlockCount - 2);

        s.crash();
        CHECK(s.reopen() == 0);
        CHECK(s.free_blocks() == bs::kBlockCount - 2);
        CHECK(s.read("obj", 0, 2 * B) == blocks({'a', 'b'}));
    }

    void case_09_out_of_space()
    {
        bs::Store s;
        std::string big;
        for (int i = 0; i < 255; ++i) {
            big += blk('a');
        }
        CHECK(s.write("obj", 0, big) == 0);
        CHECK(s.free_blocks() == 1);

        CHECK(s.write("obj", 254 * B, blocks({'X', 'Y'})) == bs::Store::kNoSpace);
        CHECK(s.read("obj", 0, 2 * B) == blk('a') + blk('a'));
    }

    void case_10_zero_length()
    {
        bs::Store s;
        CHECK(s.write("obj", 0, "") == 0);
        CHECK(s.object_size("obj") == 0);
        CHECK(s.free_blocks() == bs::kBlockCount);
    }

    void case_11_alignment()
    {
        bs::Store s;
        CHECK(s.write("obj", 1, blk('a')) == bs::Store::kInvalid);
        CHECK(s.write("obj", 0, std::string(10, 'a')) == bs::Store::kInvalid);
        CHECK(s.object_size("obj") == 0);
    }

    void case_12_read_gap()
    {
        bs::Store s;
        CHECK(s.write("obj", 0, blocks({'a', 'b'})) == 0);
        CHECK(s.write("obj", 4 * B, blocks({'e', 'f'})) == 0);
        CHECK(s.read("obj", 1 * B, 4 * B) == blocks({'b', 0, 0, 'e'}));
        CHECK(s.read("obj", 5 * B, 4 * B) == blocks({'f', 0, 0, 0}));
    }

}  // namespace

int main()
{
    RUN_TEST(case_01_basic);
    RUN_TEST(case_02_spanning_overwrite);
    RUN_TEST(case_03_single_extent_overwrite);
    RUN_TEST(case_04_gap_and_extend);
    RUN_TEST(case_05_crash_before_commit);
    RUN_TEST(case_06_crash_after_commit_before_sync);
    RUN_TEST(case_07_reopen_idempotent);
    RUN_TEST(case_08_failed_write_no_leak);
    RUN_TEST(case_09_out_of_space);
    RUN_TEST(case_10_zero_length);
    RUN_TEST(case_11_alignment);
    RUN_TEST(case_12_read_gap);

    return test_util::report("public tests");
}
