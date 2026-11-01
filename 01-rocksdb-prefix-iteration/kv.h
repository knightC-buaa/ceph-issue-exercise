#pragma once

#include <cstddef>
#include <map>
#include <string>
#include <string_view>

namespace kv
{

    // Ceph/RocksDB-style composite key: prefix + '\0' + key.
    // The '\0' separator is part of the on-disk layout. Keys are binary-safe,
    // so any byte (including '\0' and '\xff') may appear in prefix or key.
    std::string combine(std::string_view prefix, std::string_view key);

    // Smallest string strictly greater than every string starting with `prefix`.
    // Returns false when no such string exists.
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
            // Tail key (without the prefix and its separator). If the iterator was
            // created with an empty prefix, this returns the raw composite key.
            std::string_view key() const;
            std::string_view value() const;
            void next();

        private:
            friend class Store;
            Iterator(const Store* store, std::string prefix, std::string start, std::string end, Map::const_iterator it,
                     Map::const_iterator limit);

            bool in_prefix(std::string_view composite) const;
            void skip_to_start();

            const Store* store_;
            std::string prefix_;
            std::string start_;
            std::string end_;
            Map::const_iterator it_;
            Map::const_iterator limit_;
        };

        // Iterate keys under `prefix` whose tail is in [start, end).
        // Empty `start` means "from the first tail"; empty `end` means "to the
        // last tail". An empty `prefix` iterates the whole store and returns raw
        // composite keys.
        Iterator iterate(std::string_view prefix, std::string_view start = {}, std::string_view end = {}) const;

        // Models Ceph's PrefixIteratorImpl wrapped around a WholeSpaceIterator:
        // it scans forward from `prefix` and stops when the key stops matching
        // the prefix. This is the fallback path used when no column family
        // matches the prefix.
        Iterator iterate_wholespace(std::string_view prefix) const;

        // Number of underlying map positions examined (seek + advances).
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
