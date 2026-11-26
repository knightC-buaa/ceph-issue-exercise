#pragma once

#include "../common/test_util.h"
#include "key_codec.h"

#include <string>

namespace test_fixture_02
{
    inline bs::ObjectKey make_key()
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

    inline bool same(const bs::ObjectKey& a, const bs::ObjectKey& b)
    {
        return a.shard == b.shard && a.pool == b.pool && a.hash == b.hash && a.nspace == b.nspace && a.name == b.name &&
               a.snap == b.snap && a.generation == b.generation;
    }

    inline void check_order(const bs::ObjectKey& a, const bs::ObjectKey& b)
    {
        int logical = bs::compare_logical(a, b);
        int encoded = bs::encode_object(a).compare(bs::encode_object(b));
        CHECK((logical < 0) == (encoded < 0));
        CHECK((logical == 0) == (encoded == 0));
    }
}  // namespace test_fixture_02
