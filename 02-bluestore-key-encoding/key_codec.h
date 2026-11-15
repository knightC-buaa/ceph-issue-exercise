#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

// ============================================================================
// 背景：BlueStore 为什么要把对象编码成字节串
// ============================================================================
//
// BlueStore 是 Ceph 的 OSD 后端，用 RocksDB 存元数据。对象本身、对象内部的
// 有序数据(omap / extent 等)都以「key -> value」的形式写进同一个 RocksDB 实例。
//
// RocksDB 不理解 pool、快照、对象名这些概念。它对 key 只有一种排序规则：
// 把 key 当成一串无符号字节，从左到右逐字节比较字典序。所以如果直接把结构体
// 字段的原始字节拼接起来，顺序往往和业务期望不同，例如：
//   - 整数 0x0100 按低位在前写入是 00 01，反而排在 0x0001 前面；
//   - 有符号数 -1 的字节是 0xff，会排在 0 的 0x00 后面；
//   - 字符串没有边界，拼在一起后无法判断 nspace 到哪里结束、name 从哪里开始。
//
// 因此 BlueStore 需要一层编码，把「逻辑上的比较顺序」翻译成「字节串的比较
// 顺序」。本文件就是这个编码层的简化模型，核心约束只有一条：
//
//     compare_logical(a, b) 的符号  ==  encode(a).compare(encode(b)) 的符号
//
// 满足这条约束后，对 RocksDB 做一次迭代(或 seek + 范围扫描)，取出的顺序就
// 和按字段排序的结果一致。
//
// 编码后的对象键布局(从左到右即字节顺序)。表中的字节数是编码后的长度，
// 不是结构体字段在内存中的大小(例如 shard 字段是 int32_t，编码后只占 1 字节)：
//
//   +--------+--------+--------+------------+------------+---+--------+------------+-----+
//   | shard  | pool   | hash   | nspace     | name       | = | snap   | generation | 'o' |
//   | 1 字节 | 8 字节 | 4 字节 | 转义字符串 | 转义字符串 |   | 8 字节 | 8 字节     |     |
//   +--------+--------+--------+------------+------------+---+--------+------------+-----+
//   |<--- kPrefixLen = 13 ---->|
//
// 对象内部的有序条目(本练习里叫 omap)则在对象键之后再接 offset 和 'x'：
//
//   <对象键> | offset(4 字节) | 'x'
//
// 注意：name/nspace 允许任意字节(含 '\0')，整个编码必须是二进制安全的。
// ============================================================================

namespace bs
{
    // BlueStore 对象键的简化模型。
    //
    // 字段的声明顺序就是逻辑比较顺序：
    //   shard -> pool -> hash -> nspace -> name -> snap -> generation
    // 前一个字段不同时，后面的字段不再参与比较。
    struct ObjectKey
    {
        // 分片号。Ceph 里是 shard_id_t(int8_t)，用来区分 EC 池的分片等。
        // 本练习把内存中的字段放宽成 int32_t 方便比较，但有效取值仍然只有
        // [-128, 127]；编码进 key 时只写 1 个字节，不是 4 个字节。
        int32_t shard = 0;  // 内存中 int32_t，编码后 1 字节；取值范围 [-128, 127]

        // 存储池 ID。Ceph 里用 int64_t 表示，可能出现负数。
        int64_t pool = 0;

        // 对象名哈希。BlueStore 用它把对象均匀打散到不同位置；前缀里存的是
        // 哈希值而不是对象名，哈希相同的不同对象再靠 nspace/name 区分。
        uint32_t hash = 0;

        // 命名空间。Ceph 用它隔离不同用途的对象(如 RBD 的 "rbd_directory")；
        // 普通对象一般为空串。
        std::string nspace;

        // 对象名。二进制安全，可以包含任意字节(包括 '\0'、'!'、'#'、'~')。
        std::string name;

        // 快照号。0 表示当前版本(head)，非 0 表示某个快照。
        uint64_t snap = 0;

        // 对象 generation。用于区分「同名对象被删除后又重新创建」的情况，
        // 保证新对象不会和旧对象遗留的数据混在一起。
        uint64_t generation = 0;
    };

    // 对象前缀的固定长度：shard(编码后 1 字节) + pool(8) + hash(4) = 13 字节。
    //
    // 注意区分内存布局和编码布局：结构体里 shard 是 int32_t(4 字节)、pool 是
    // int64_t(8 字节)，但编码不是直接 memcpy 结构体，而是逐字段按下面的格式
    // 写入，所以 shard 只占 1 字节。
    //
    // 前缀只包含「定位对象」的字段，不包含 nspace/name/snap 等。
    // 同一个 (shard, pool, hash) 的所有键都有相同的 13 字节开头，因此：
    //   - 可以只构造前缀做 seek，扫到前缀的字典序后继为止，实现范围扫描；
    //   - 便于 RocksDB 做 prefix seek / prefix bloom filter 之类的优化。
    // 固定长度也让这些操作不需要先解析变长字段。
    inline constexpr std::size_t kPrefixLen = 1 + 8 + 4;  // 编码后的固定字节数

    // 按逻辑顺序比较两个 key，返回负数/0/正数(和 memcmp 的风格一致)。
    // 只做字段比较，不涉及编码；编码函数必须让字节串比较与它保持一致。
    int compare_logical(const ObjectKey& a, const ObjectKey& b);

    // 编码固定 13 字节的对象前缀：shard(编码后 1 字节) + pool(8) + hash(4)。
    // 这是对象键的开头，也是范围扫描的起点。
    std::string encode_prefix(const ObjectKey& key);

    // 编码完整对象键，布局：
    //   prefix | nspace | name | '=' | snap | generation | 'o'
    // 结尾的 'o' 是类型标记：RocksDB 的同一个 keyspace 里还存放着 omap 等
    // 其他类型的键，靠最后一个字节区分。
    std::string encode_object(const ObjectKey& key);

    // 编码对象内部的有序条目(omap)，在对象键后追加：
    //   offset(4 字节) | 'x'
    // offset 是条目在对象内部的逻辑偏移，按它排序能让同一对象的条目连续且
    // 有序。结尾的 'x' 用来和普通对象键区分。
    std::string encode_omap(const ObjectKey& key, uint32_t offset);

    // 把 encode_object 的结果解码回 ObjectKey。
    // 输入不合法(长度不够、缺少结束标记、转义非法、后缀不对、存在多余字节等)
    // 时返回 false；此时 *out 的内容不保证有意义。
    // 成功时返回 true，*out 被完整覆盖。
    bool decode_object(std::string_view encoded, ObjectKey* out);

    // 把 encode_omap 的结果解码回 ObjectKey + offset。
    // 先拆出末尾的 offset 和 'x'，再把剩下的部分当作对象键交给
    // decode_object 做完整校验(包括对象键自己的 'o' 后缀)。
    // 输入不合法时返回 false。
    bool decode_omap(std::string_view encoded, ObjectKey* out, uint32_t* offset);

}  // namespace bs
