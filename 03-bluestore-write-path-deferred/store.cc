#include "store.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace bs
{
    namespace
    {
        void put_u64(std::string* out, uint64_t v)
        {
            for (int i = 7; i >= 0; --i) {
                out->push_back(static_cast<char>((v >> (8 * i)) & 0xff));
            }
        }

        void put_u32(std::string* out, uint32_t v)
        {
            for (int i = 3; i >= 0; --i) {
                out->push_back(static_cast<char>((v >> (8 * i)) & 0xff));
            }
        }

        uint64_t get_u64(std::string_view in, std::size_t pos)
        {
            uint64_t v = 0;
            for (int i = 0; i < 8; ++i) {
                v = (v << 8) | static_cast<unsigned char>(in[pos + i]);
            }
            return v;
        }

        uint32_t get_u32(std::string_view in, std::size_t pos)
        {
            uint32_t v = 0;
            for (int i = 0; i < 4; ++i) {
                v = (v << 8) | static_cast<unsigned char>(in[pos + i]);
            }
            return v;
        }

        std::string encode_meta(const ObjectMeta& meta)
        {
            std::string out;
            put_u64(&out, meta.size);
            put_u32(&out, static_cast<uint32_t>(meta.extents.size()));
            for (const auto& e : meta.extents) {
                put_u64(&out, e.logical);
                put_u32(&out, e.length);
                put_u32(&out, e.physical);
            }
            return out;
        }

        bool decode_meta(std::string_view in, ObjectMeta* out)
        {
            if (in.size() < 12) {
                return false;
            }
            out->size = get_u64(in, 0);
            uint32_t count = get_u32(in, 8);
            std::size_t pos = 12;
            out->extents.clear();
            for (uint32_t i = 0; i < count; ++i) {
                if (pos + 16 > in.size()) {
                    return false;
                }
                Extent e;
                e.logical = get_u64(in, pos);
                pos += 8;
                e.length = get_u32(in, pos);
                pos += 4;
                e.physical = get_u32(in, pos);
                pos += 4;
                out->extents.push_back(e);
            }
            return pos == in.size();
        }

    }  // namespace

    Disk::Disk()
        : durable_(static_cast<std::size_t>(kBlockCount) * kBlockSize, 0)
    {
    }

    void Disk::write(uint64_t offset, std::string_view data)
    {
        for (std::size_t i = 0; i < data.size(); i += kBlockSize) {
            std::size_t n = std::min<std::size_t>(kBlockSize, data.size() - i);
            cache_[offset + i] = std::string(data.substr(i, n));
        }
    }

    std::string Disk::read(uint64_t offset, std::size_t length) const
    {
        std::string out(length, '\0');
        for (std::size_t i = 0; i < length; ++i) {
            uint64_t pos = offset + i;
            if (pos >= durable_.size()) {
                break;
            }
            uint64_t block_off = (pos / kBlockSize) * kBlockSize;
            std::size_t in_block = static_cast<std::size_t>(pos % kBlockSize);
            auto it = cache_.find(block_off);
            if (it != cache_.end() && in_block < it->second.size()) {
                out[i] = it->second[in_block];
            } else {
                out[i] = durable_[pos];
            }
        }
        return out;
    }

    bool Disk::sync()
    {
        if (fail_next_sync_) {
            fail_next_sync_ = false;
            return false;
        }
        for (const auto& entry : cache_) {
            std::copy(entry.second.begin(), entry.second.end(),
                      durable_.begin() + static_cast<std::ptrdiff_t>(entry.first));
        }
        cache_.clear();
        return true;
    }

    void Disk::fail_next_sync()
    {
        fail_next_sync_ = true;
    }

    void Disk::crash()
    {
        cache_.clear();
    }

    void MetaKV::put(const std::string& key, const std::string& value)
    {
        pending_[key] = value;
        erased_.erase(key);
    }

    bool MetaKV::get(const std::string& key, std::string* value) const
    {
        if (erased_.count(key) != 0) {
            return false;
        }
        auto p = pending_.find(key);
        if (p != pending_.end()) {
            *value = p->second;
            return true;
        }
        auto d = durable_.find(key);
        if (d == durable_.end()) {
            return false;
        }
        *value = d->second;
        return true;
    }

    void MetaKV::erase(const std::string& key)
    {
        pending_.erase(key);
        erased_.insert(key);
    }

    bool MetaKV::commit()
    {
        if (fail_next_commit_) {
            fail_next_commit_ = false;
            return false;
        }
        for (const auto& entry : pending_) {
            durable_[entry.first] = entry.second;
        }
        for (const auto& key : erased_) {
            durable_.erase(key);
        }
        pending_.clear();
        erased_.clear();
        return true;
    }

    void MetaKV::fail_next_commit()
    {
        fail_next_commit_ = true;
    }

    void MetaKV::crash()
    {
        pending_.clear();
        erased_.clear();
    }

    std::map<std::string, std::string> MetaKV::dump() const
    {
        std::map<std::string, std::string> out = durable_;
        for (const auto& entry : pending_) {
            out[entry.first] = entry.second;
        }
        for (const auto& key : erased_) {
            out.erase(key);
        }
        return out;
    }

    Allocator::Allocator()
        : used_(kBlockCount, false)
    {
    }

    void Allocator::reset()
    {
        std::fill(used_.begin(), used_.end(), false);
    }

    int Allocator::allocate(std::size_t blocks)
    {
        if (blocks == 0) {
            return -1;
        }
        std::size_t run = 0;
        for (std::size_t i = 0; i < used_.size(); ++i) {
            if (used_[i]) {
                run = 0;
                continue;
            }
            ++run;
            if (run == blocks) {
                std::size_t start = i + 1 - blocks;
                for (std::size_t j = start; j <= i; ++j) {
                    used_[j] = true;
                }
                return static_cast<int>(start);
            }
        }
        return -1;
    }

    void Allocator::free(std::size_t block, std::size_t blocks)
    {
        for (std::size_t i = 0; i < blocks && block + i < used_.size(); ++i) {
            used_[block + i] = false;
        }
    }

    void Allocator::mark_used(std::size_t block, std::size_t blocks)
    {
        for (std::size_t i = 0; i < blocks && block + i < used_.size(); ++i) {
            used_[block + i] = true;
        }
    }

    std::size_t Allocator::free_blocks() const
    {
        std::size_t n = 0;
        for (bool used : used_) {
            if (!used) {
                ++n;
            }
        }
        return n;
    }

    Store::Store() = default;

    int Store::write(const std::string& object, uint64_t offset, std::string_view data)
    {
        const uint64_t device_size = static_cast<uint64_t>(kBlockCount) * kBlockSize;
        if (offset % kBlockSize != 0 || data.size() % kBlockSize != 0) {
            return kInvalid;
        }
        if (offset > device_size || data.size() > device_size - offset) {
            return kInvalid;
        }
        if (data.empty()) {
            return 0;
        }

        auto it = objects_.find(object);
        ObjectMeta meta = (it == objects_.end()) ? ObjectMeta{} : it->second;

        uint32_t physical = 0;
        bool reuse = false;
        for (const auto& e : meta.extents) {
            if (offset >= e.logical && offset < e.logical + e.length) {
                physical = e.physical + static_cast<uint32_t>(offset - e.logical);
                reuse = true;
                break;
            }
        }

        if (!reuse) {
            int block = alloc_.allocate(data.size() / kBlockSize);
            if (block < 0) {
                return kNoSpace;
            }
            physical = static_cast<uint32_t>(block) * kBlockSize;
            Extent e;
            e.logical = offset;
            e.length = static_cast<uint32_t>(data.size());
            e.physical = physical;
            meta.extents.push_back(e);
            std::sort(meta.extents.begin(), meta.extents.end(),
                      [](const Extent& a, const Extent& b) { return a.logical < b.logical; });
        }

        if (offset + data.size() > meta.size) {
            meta.size = offset + data.size();
        }

        disk_.write(physical, data);
        disk_.sync();
        meta_.put("obj/" + object, encode_meta(meta));
        meta_.commit();
        objects_[object] = meta;
        return 0;
    }

    std::string Store::read(const std::string& object, uint64_t offset, std::size_t length) const
    {
        std::string out(length, '\0');
        auto it = objects_.find(object);
        if (it == objects_.end()) {
            return out;
        }
        const ObjectMeta& meta = it->second;
        if (offset >= meta.size) {
            return out;
        }
        uint64_t want = std::min<uint64_t>(length, meta.size - offset);
        for (const auto& e : meta.extents) {
            uint64_t extent_end = e.logical + e.length;
            uint64_t read_start = std::max<uint64_t>(offset, e.logical);
            uint64_t read_end = std::min<uint64_t>(offset + want, extent_end);
            if (read_start >= read_end) {
                continue;
            }
            std::string chunk = disk_.read(e.physical + (read_start - e.logical), read_end - read_start);
            std::copy(chunk.begin(), chunk.end(), out.begin() + static_cast<std::ptrdiff_t>(read_start - offset));
        }
        return out;
    }

    uint64_t Store::object_size(const std::string& object) const
    {
        auto it = objects_.find(object);
        return it == objects_.end() ? 0 : it->second.size;
    }

    void Store::crash()
    {
        objects_.clear();
        disk_.crash();
        meta_.crash();
    }

    int Store::reopen()
    {
        objects_.clear();
        alloc_.reset();

        auto dump = meta_.dump();
        for (const auto& entry : dump) {
            if (entry.first.rfind("obj/", 0) != 0) {
                continue;
            }
            ObjectMeta meta;
            if (!decode_meta(entry.second, &meta)) {
                return kIOError;
            }
            objects_[entry.first.substr(4)] = meta;
            for (const auto& e : meta.extents) {
                alloc_.mark_used(e.physical / kBlockSize, e.length / kBlockSize);
            }
        }
        return 0;
    }

    void Store::fail_next_sync()
    {
        disk_.fail_next_sync();
    }

    void Store::fail_next_commit()
    {
        meta_.fail_next_commit();
    }

    std::size_t Store::free_blocks() const
    {
        return alloc_.free_blocks();
    }

}  // namespace bs
