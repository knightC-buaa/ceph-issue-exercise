#pragma once

#include <cstddef>
#include <map>
#include <string>
#include <string_view>

namespace kv
{

    // Ceph/RocksDB 风格的复合键：prefix + '\0' + key。
    // '\0' 分隔符是磁盘布局的一部分。键是二进制安全的，
    // 因此 prefix 或 key 中可能出现任意字节（包括 '\0' 和 '\xff'）。
    std::string combine(std::string_view prefix, std::string_view key);

    // 严格大于所有以 `prefix` 开头的字符串的最小字符串。
    // 不存在这样的字符串时返回 false。
    bool prefix_end(std::string_view prefix, std::string* out);

    class Store
    {
    public:
        using Map = std::map<std::string, std::string>;

        void put(std::string_view prefix, std::string_view key, std::string_view value);
        bool get(std::string_view prefix, std::string_view key, std::string* value) const;
        void erase(std::string_view prefix, std::string_view key);

        class Iterator
        {
        public:
            bool valid() const;
            // 尾部键（不含前缀及其分隔符）。如果迭代器创建时前缀为空，
            // 则返回原始复合键。
            std::string_view key() const;
            std::string_view value() const;
            void next();

        private:
            friend class Store;
            Iterator(const Store* store, std::string prefix, std::string start, std::string end, Map::const_iterator it,
                     Map::const_iterator limit);

            bool in_prefix(std::string_view composite) const;
            // TODO 看样子是将it 移动到prefix+start这里, 但是我认为其实现存在问题
            void skip_to_start();

            const Store* store_;
            std::string prefix_;
            std::string start_;
            std::string end_;
            Map::const_iterator it_;
            Map::const_iterator limit_;
        };

        // 迭代 `prefix` 下 tail 落在 [start, end) 内的键。
        // `start` 为空表示"从第一个 tail 开始"；`end` 为空表示"到最后一个
        // tail 为止"。`prefix` 为空时迭代整个存储，并返回原始复合键。
        Iterator iterate(std::string_view prefix, std::string_view start = {}, std::string_view end = {}) const;

        // 模拟 Ceph 中包装在 WholeSpaceIterator 之上的 PrefixIteratorImpl：
        // 从 `prefix` 开始向前扫描，当键不再匹配前缀时停止。
        // 这是没有列族匹配该前缀时使用的回退路径。
        Iterator iterate_wholespace(std::string_view prefix) const;

        // 检查过的底层 map 位置数（seek + 前进次数）。
        std::size_t keys_scanned() const
        {
            return keys_scanned_;
        }
        void reset_stats() const
        {
            keys_scanned_ = 0;
        }

    private:
        Map db_;
        mutable std::size_t keys_scanned_ = 0;
    };

}  // namespace kv
