#pragma once

#include "kv.h"

#include <string>
#include <vector>

namespace test_fixture_01
{
    inline std::vector<std::string> collect(kv::Store::Iterator it)
    {
        std::vector<std::string> out;
        for (; it.valid(); it.next()) {
            auto k = it.key();
            out.emplace_back(k.data(), k.size());
        }
        return out;
    }
}  // namespace test_fixture_01
