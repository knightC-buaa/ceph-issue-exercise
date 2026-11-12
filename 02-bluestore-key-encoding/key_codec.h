#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace bs
{
    // BlueStore 对象键的简化模型。
    // 逻辑顺序：(shard, pool, hash, nspace, name, snap, generation)。
    struct ObjectKey
    {
        int32_t shard = 0;  // 取值范围 [-128, 127]
        int64_t pool = 0;
        uint32_t hash = 0;
        std::string nspace;
        std::string name;
        uint64_t snap = 0;
        uint64_t generation = 0;
    };

    // 对象前缀的固定长度：shard(1) + pool(8) + hash(4)。
    inline constexpr std::size_t kPrefixLen = 1 + 8 + 4;

    // 按逻辑顺序比较两个 key。
    int compare_logical(const ObjectKey& a, const ObjectKey& b);

    // 编码函数。encode_object 以 'o' 结尾，encode_omap 以 'x' 结尾。
    std::string encode_prefix(const ObjectKey& key);
    std::string encode_object(const ObjectKey& key);
    std::string encode_omap(const ObjectKey& key, uint32_t offset);

    // 解码函数。输入不合法时返回 false。
    bool decode_object(std::string_view encoded, ObjectKey* out);
    bool decode_omap(std::string_view encoded, ObjectKey* out, uint32_t* offset);

}  // namespace bs
