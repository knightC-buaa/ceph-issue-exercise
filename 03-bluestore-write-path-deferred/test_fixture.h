#pragma once

#include "store.h"

#include <initializer_list>
#include <string>

namespace test_fixture_03
{
    inline constexpr uint64_t B = bs::kBlockSize;

    inline std::string blk(char c)
    {
        return std::string(bs::kBlockSize, c);
    }

    inline std::string blocks(std::initializer_list<char> cs)
    {
        std::string s;
        for (char c : cs) {
            s += blk(c);
        }
        return s;
    }
}  // namespace test_fixture_03
