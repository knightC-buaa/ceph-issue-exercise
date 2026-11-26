#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace bs
{
    constexpr uint32_t kBlockSize = 64;
    constexpr uint32_t kBlockCount = 256;

    // 对象的一段逻辑区间映射到块设备的物理区间。
    struct Extent
    {
        uint64_t logical = 0;
        uint32_t length = 0;
        uint32_t physical = 0;  // 字节偏移，按 kBlockSize 对齐
    };

    struct ObjectMeta
    {
        uint64_t size = 0;
        std::vector<Extent> extents;  // 按 logical 升序，互不重叠
    };

    // 带写缓存的块设备。write 只进缓存，sync 才落盘，crash 丢弃未落盘的数据。
    class Disk
    {
    public:
        Disk();
        void write(uint64_t offset, std::string_view data);
        std::string read(uint64_t offset, std::size_t length) const;
        bool sync();
        void fail_next_sync();
        void crash();

    private:
        std::vector<char> durable_;
        std::map<uint64_t, std::string> cache_;
        bool fail_next_sync_ = false;
    };

    // 带原子提交的元数据 KV。put/erase 先进入 pending，commit 才原子生效。
    class MetaKV
    {
    public:
        void put(const std::string& key, const std::string& value);
        bool get(const std::string& key, std::string* value) const;
        void erase(const std::string& key);
        bool commit();
        void fail_next_commit();
        void crash();
        std::map<std::string, std::string> dump() const;

    private:
        std::map<std::string, std::string> durable_;
        std::map<std::string, std::string> pending_;
        std::set<std::string> erased_;
        bool fail_next_commit_ = false;
    };

    // 简单的 first-fit 块分配器，按块计数。
    class Allocator
    {
    public:
        Allocator();
        void reset();
        int allocate(std::size_t blocks);
        void free(std::size_t block, std::size_t blocks);
        void mark_used(std::size_t block, std::size_t blocks);
        std::size_t free_blocks() const;

    private:
        std::vector<bool> used_;
    };

    // 简化的 BlueStore 写路径。
    // 写约束：offset 和 data.size() 都必须按 kBlockSize 对齐。
    class Store
    {
    public:
        static constexpr int kNoSpace = -1;
        static constexpr int kIOError = -2;
        static constexpr int kInvalid = -3;

        Store();

        int write(const std::string& object, uint64_t offset, std::string_view data);
        std::string read(const std::string& object, uint64_t offset, std::size_t length) const;
        uint64_t object_size(const std::string& object) const;

        // 丢弃内存状态；disk_ 与 meta_ 的持久状态保留。
        void crash();
        // 从持久状态恢复：加载元数据、重建分配器、处理未完成的写。
        int reopen();

        // 测试注入：让下一次 sync / commit 失败。
        void fail_next_sync();
        void fail_next_commit();
        std::size_t free_blocks() const;

    private:
        Disk disk_;
        MetaKV meta_;
        Allocator alloc_;
        std::map<std::string, ObjectMeta> objects_;
    };

}  // namespace bs
