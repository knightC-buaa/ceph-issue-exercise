#include "key_codec.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

// 本文件实现 key_codec.h 里描述的字节布局。公共约定：
//   - 整数定长写入，解码时按固定偏移读取；
//   - 字符串(变长)以 '!' 结尾，内容中的边界字节用 '#'/'~' + 两位十六进制转义；
//   - 编码后的字节串必须和 compare_logical 的排序结果一致；
//   - 解码函数遇到长度不足或格式非法的输入必须返回 false，不能越界读。
namespace bs
{
    namespace
    {
        constexpr char kSep = '!';
        constexpr char kHexDigits[] = "0123456789ABCDEF";
        constexpr char kHexDigitsLower[] = "0123456789abcdef";

        // 把 uint64 拆成 8 个字节追加到 out。
        //
        // 格式要求：字节串的字典序要和数值序一致。多字节整数只有按
        // 「高位字节先写入」(大端)才满足这一点，因为 RocksDB 从左到右比较，
        // 先出现的字节就是最有意义的字节。
        //
        // 实现按大端写入：每轮用掩码 0xff00000000000000ull 取出当前最高
        // 字节，右移 56 位后写出；再把 v 左移 8 位，让下一轮的最高字节
        // 变成原来的次高字节。
        void append_u64(std::string* out, uint64_t v)
        {
            for (int i = 0; i < 8; ++i) {
                out->push_back(static_cast<char>((v & 0xff00000000000000ull) >> 56));
                // tmp = v & 0xff00000000000000ull 取出最高位字节;
                // tmp >> 56 右移7个字节 把tmp尾部的56个二进制0去掉
                v <<= 8;
                // v左移一个字节 下一轮开始取新的最高位字节
            }
        }

        // 把 uint32 拆成 4 个字节追加到 out，字节顺序的约定同 append_u64。
        void append_u32(std::string* out, uint32_t v)
        {
            for (int i = 0; i < 4; ++i) {
                // 参见append_u64()的注释
                out->push_back(static_cast<char>((v & 0xff000000u) >> 24));
                v <<= 8;
            }
        }

        // 从 in 的 pos 位置读 8 个字节，组装成 uint64。
        //
        // 这里把先读到的字节当作最高位来组装(大端读法)。
        // 调用方必须保证 pos + 8 <= in.size()；为了解码路径简单，本函数不做
        // 边界检查，边界由 decode_object/decode_omap 在调用前统一校验。
        uint64_t read_u64(std::string_view in, std::size_t pos)
        {
            uint64_t v = 0;
            for (int i = 0; i < 8; ++i) {
                v = (v << 8) | static_cast<unsigned char>(in[pos + i]);
            }
            return v;
        }

        // 从 in 的 pos 位置读 4 个字节，组装成 uint32；边界约定同 read_u64。
        uint32_t read_u32(std::string_view in, std::size_t pos)
        {
            uint32_t v = 0;
            for (int i = 0; i < 4; ++i) {
                v = (v << 8) | static_cast<unsigned char>(in[pos + i]);
            }
            return v;
        }

        // shard 编码后占 1 字节(注意：ObjectKey::shard 在内存里是 int32_t，
        // 这里不是按内存布局拷贝，而是把取值 [-128, 127] 写成一个字节)。
        //
        // shard 是有符号的 [-128, 127]。字节串比较是无符号的，所以要让有符号
        // 值的顺序在字节比较中保持正确，需要把值整体加上一个偏移，映射到
        // [0, 255](Ceph 的实现是 +0x80)。
        // 实现先把 shard 加上 0x80 平移到 [0, 255]，再截成 uint8_t 写入。
        void append_shard(std::string* out, int32_t shard)
        {
            out->push_back(static_cast<uint8_t>(shard + 0x80));
        }

        // pool 占 8 字节，按 uint64 写入。
        //
        // pool 是 int64_t，可能有负数。直接转成 uint64 会让负数落在无符号区间
        // 的最高端；要让有符号顺序和字节序一致，需要先加 2^63 偏移
        // (Ceph 里是 pool + 0x8000000000000000ull)。
        // 实现先转成 uint64 再加 2^63，把 int64 的顺序平移到 uint64 区间。
        void append_pool(std::string* out, int64_t pool)
        {
            append_u64(out, static_cast<uint64_t>(pool) + 0x8000000000000000ull);
        }

        // 追加一个转义字符串，并在末尾写入 '!' 作为结束符。
        //
        // 编码规则(和下面的 decode_escaped 互为逆操作)：
        //   - 字节 <= '#'(0x23)：写成 '#' + 两位小写十六进制，
        //     例如 '!' 写成 "#21"、'#' 写成 "#23"、0x00 写成 "#00"；
        //   - 字节 >= '~'(0x7e)：写成 '~' + 两位小写十六进制，
        //     例如 '~' 写成 "~7e"、0xff 写成 "~ff"；
        //   - 其余字节(0x24-0x7d，可打印中间区)原样写入。
        // 全部写完后统一追加 '!'。
        //
        // 这样编码满足两个不变量：
        //   1. 自定界：'!' 本身 <= '#'，会被转义，所以内容里不会出现原样的
        //      '!'；解码时遇到的第一个 '!' 必然是字段结束符。'#' 和 '~' 也
        //      落在各自的转义区间里，永远不会以原样出现(标记会转义自己)，
        //      解码无歧义。
        //   2. 保序：低位字节以 '#'(0x23) 打头、高位字节以 '~'(0x7e) 打头、
        //      中间区原样，三段的编码首字节严格递增(0x23 < 0x24-0x7d < 0x7e)；
        //      同段内定长两位十六进制的字符序等于数值序；'!' = 0x21 小于
        //      所有段的首字节，保证前缀串排在长串前。因此编码串的字典序
        //      等于原始字节串的字典序。
        //
        // 为什么不用 append_escaped_double_space 的全十六进制编码：
        // 全 hex 的实现和推理都简单，任意字节都安全，但恒定写 2n + 1 字节；
        // 本方案对常见的可打印字符串(字母、数字、'-'、'_'、'.'、'/' 等)
        // 几乎不膨胀，只有 <= '#' 或 >= '~' 的边界字节才变成 3 字节，整体
        // 接近 1n + 1。RocksDB 的 key 要参与存储、比较和缓存，而对象名和
        // nspace 绝大多数是可打印 ASCII，所以这里承担「两个标记 + 标记
        // 自转义 + 阈值与保序」的复杂度，换取接近一半的空间。反过来，如果
        // 数据大量是二进制字节、或更看重实现简单，全 hex 方案更合适。
        //
        // 本函数是写入端；对应的读取端是下面的 decode_escaped。
        void append_escaped(std::string* out, std::string_view value)
        {
            for (char ch : value) {
                const unsigned char c = static_cast<unsigned char>(ch);
                if (c <= '#') {
                    out->push_back('#');
                    out->push_back(kHexDigitsLower[c >> 4]);
                    out->push_back(kHexDigitsLower[c & 0x0f]);
                } else if (c >= '~') {
                    out->push_back('~');
                    out->push_back(kHexDigitsLower[c >> 4]);
                    out->push_back(kHexDigitsLower[c & 0x0f]);
                } else {
                    out->push_back(ch);
                }
            }
            out->push_back('!');
        }

        // 把一个字符串编码成「每字节两位大写十六进制 + '!'」，追加到 out。
        //
        // 编码格式（与 decode_escaped_double_space 互为逆操作）：
        //   - value 的每个字节先写高 4 位、再写低 4 位，各映射成
        //     "0123456789ABCDEF" 中的一个字符；例如 'A'(0x41) -> "41"，
        //     0x0f -> "0F"；
        //   - 所有字节写完后追加 '!' 作为字段结束符。
        // 因此长度为 n 的字符串会写出 2n + 1 个字节。
        //
        // 这个编码同时满足两个不变量：
        //   1. 自定界：输出字母表只有 0-9A-F 和 '!'，'!' 不会出现在内容里，
        //      解码时遇到的第一个 '!' 必然是本字段的结束符；
        //   2. 保序：定长两位 + 大写十六进制(字符序 '0'-'9' < 'A'-'F'，
        //      与 nibble 数值序一致)，使编码串的字典序等于原始字节串的
        //      字典序；'!' = 0x21 小于内容字符的最小值 '0' = 0x30，所以
        //      短串(前缀)排在长串前，和 std::string 的比较规则一致。
        //
        // 与文件里 '#'/'~' 转义方案(append_escaped)的区别：这里对每个字节
        // 都编码，不需要标记字节，任意字节(含 '\0'、'!'、'#'、'~'、0xff)
        // 都安全，代价是恒定写 2n + 1 字节；对可打印为主的字符串，转义方案
        // 接近 1n + 1，更省空间。两种方案的取舍见 append_escaped 的注释。
        //
        // 语义：只追加，不覆盖 out；out 为 nullptr 时直接返回。
        [[maybe_unused]] void append_escaped_double_space(std::string* out, std::string_view value)
        {
            if (out == nullptr) {
                return;
            }

            // 每个字节编码成 2 个十六进制字符，再加 1 个分隔符。
            out->reserve(out->size() + value.size() * 2 + 1);

            for (char ch : value) {
                const unsigned char c = static_cast<unsigned char>(ch);
                out->push_back(kHexDigits[c >> 4]);
                out->push_back(kHexDigits[c & 0x0F]);
            }

            out->push_back(kSep);
        }

        // 十六进制字符 -> 0..15；非法字符返回 -1。
        int hex_value(char c)
        {
            if (c >= '0' && c <= '9') {
                return c - '0';
            }
            if (c >= 'a' && c <= 'f') {
                return c - 'a' + 10;
            }
            if (c >= 'A' && c <= 'F') {
                return c - 'A' + 10;
            }
            return -1;
        }

        // 将单个字符解析为大写十六进制值。
        // 只接受 0-9A-F，和 encode 保持一致。
        bool hex_value(char ch, unsigned char* value)
        {
            if (value == nullptr) {
                return false;
            }

            if (ch >= '0' && ch <= '9') {
                *value = static_cast<unsigned char>(ch - '0');
                return true;
            }

            if (ch >= 'A' && ch <= 'F') {
                *value = static_cast<unsigned char>(ch - 'A' + 10);
                return true;
            }

            return false;
        }

        // 解码一个「两位一组大写十六进制 + '!' 结尾」的字段，是
        // append_escaped_double_space 的逆操作。
        //
        // 从 in[*pPos] 开始，每两个十六进制字符还原成一个字节，遇到 '!'
        // 表示字段结束。输入要求：
        //   - 两个字符都必须属于大写十六进制 '0'-'9'、'A'-'F'；小写和
        //     其他字符一律非法；
        //   - '!' 之前的字符数必须是偶数(能两两成对)，否则返回 false；
        //   - 必须存在 '!' 结束符，扫到 in 末尾仍未遇到也返回 false。
        // 空字段 "!" 是合法的，解码结果为空串。
        //
        // 语义：
        //   - 成功：解码结果覆盖写入 *out(不是追加)，*pPos 前移到 '!'
        //     之后，指向下一个字段的起点，便于连续解析；
        //   - 失败：返回 false，*pPos 和 *out 都保持调用前的内容(结果先
        //     写进局部变量，成功才提交)；
        //   - pPos 或 out 为 nullptr，或 *pPos > in.size() 时返回 false。
        //
        // 与旧的 decode_escaped 的区别：本函数只认全十六进制格式，不解析
        // '#'/'~' 转义，而且是覆盖语义而不是追加语义。
        [[maybe_unused]] bool decode_escaped_double_space(std::string_view in, std::size_t* pPos, std::string* out)
        {
            if (pPos == nullptr || out == nullptr) {
                return false;
            }

            std::size_t pos = *pPos;

            if (pos > in.size()) {
                return false;
            }

            std::string result;

            while (pos < in.size() && in[pos] != kSep) {
                // 当前字段还没有结束，必须至少还能读到两个十六进制字符。
                if (pos + 1 >= in.size()) {
                    return false;
                }

                unsigned char hi = 0;
                unsigned char lo = 0;

                if (!hex_value(in[pos], &hi)) {
                    return false;
                }

                if (!hex_value(in[pos + 1], &lo)) {
                    return false;
                }

                const unsigned char byte = static_cast<unsigned char>((hi << 4) | lo);

                result.push_back(static_cast<char>(byte));
                pos += 2;
            }

            // 必须遇到终止分隔符。
            if (pos >= in.size() || in[pos] != kSep) {
                return false;
            }

            // 跳过当前字段的终止分隔符，指向下一个字段起点。
            ++pos;

            *pPos = pos;
            *out = std::move(result);
            return true;
        }

        // 解码一个转义字符串，是 append_escaped 的逆操作。
        //
        // 从 in[*pos] 开始扫描：
        //   - 遇到 '!'：字符串结束，*pos 移到 '!' 之后，返回 true；
        //   - 遇到 '#' 或 '~'：后面必须紧跟两位十六进制，还原成一个原始字节；
        //   - 其他字节：直接作为内容。
        // 若扫描到输入末尾仍没有 '!'，或转义被截断、十六进制非法，返回 false。
        //
        // 成功时把解码结果追加到 out(是追加，不是覆盖)，并让 *pos 指向下一个
        // 字段的起始位置，方便调用者连续解析多个字段。
        bool decode_escaped(std::string_view in, std::size_t* pos, std::string* out)
        {
            while (*pos < in.size()) {
                char c = in[*pos];
                if (c == '!') {
                    ++*pos;
                    return true;
                }
                if (c == '#' || c == '~') {
                    if (*pos + 2 >= in.size()) {
                        return false;
                    }
                    int hi = hex_value(in[*pos + 1]);
                    int lo = hex_value(in[*pos + 2]);
                    if (hi < 0 || lo < 0) {
                        return false;
                    }
                    out->push_back(static_cast<char>((hi << 4) | lo));
                    *pos += 3;
                } else {
                    out->push_back(c);
                    ++*pos;
                }
            }
            return false;
        }

    }  // namespace

    // 按字段顺序做逻辑比较，返回 <0 / 0 / >0。
    // 这是 BlueStore 期望的迭代顺序，也是编码函数要对齐的目标：
    //   shard -> pool -> hash -> nspace -> name -> snap -> generation
    // 注意 shard/pool 是有符号比较，snap/generation 是无符号比较。
    int compare_logical(const ObjectKey& a, const ObjectKey& b)
    {
        if (a.shard != b.shard) {
            return a.shard < b.shard ? -1 : 1;
        }
        if (a.pool != b.pool) {
            return a.pool < b.pool ? -1 : 1;
        }
        if (a.hash != b.hash) {
            return a.hash < b.hash ? -1 : 1;
        }
        if (a.nspace != b.nspace) {
            return a.nspace < b.nspace ? -1 : 1;
        }
        if (a.name != b.name) {
            return a.name < b.name ? -1 : 1;
        }
        if (a.snap != b.snap) {
            return a.snap < b.snap ? -1 : 1;
        }
        if (a.generation != b.generation) {
            return a.generation < b.generation ? -1 : 1;
        }
        return 0;
    }

    // 编码固定 13 字节前缀：shard(1) + pool(8) + hash(4)。
    // reserve(kPrefixLen) 只是预分配，避免多次扩容，对内容没有影响。
    // 所有同一个 (shard, pool, hash) 的键都以这 13 字节开头，因此前缀可以
    // 直接用作范围扫描的下界。
    std::string encode_prefix(const ObjectKey& key)
    {
        std::string out;
        out.reserve(kPrefixLen);
        append_shard(&out, key.shard);
        append_pool(&out, key.pool);
        append_u32(&out, key.hash);
        return out;
    }

    // 在固定前缀之后依次追加：
    //   nspace(转义字符串) | name(转义字符串) | '=' | snap(8) | generation(8) | 'o'
    //
    // '=' 是 name 和 snap 之间的固定分隔标记。
    // 'o' 是对象键的类型后缀，解码时会检查它是否出现在最后一个字节，从而
    // 拒绝 omap 键或其他类型的键。
    std::string encode_object(const ObjectKey& key)
    {
        std::string out = encode_prefix(key);
        append_escaped(&out, key.nspace);
        append_escaped(&out, key.name);
        out.push_back('=');
        append_u64(&out, key.snap);
        append_u64(&out, key.generation);
        out.push_back('o');
        return out;
    }

    // 在完整对象键之后追加 offset(4 字节) 和 'x'。
    // 前缀相同、对象相同的 omap 条目因此连续排列，并且按 offset 有序。
    // offset 是定长的，所以它的字节序同样要满足「字节序 == 数值序」。
    std::string encode_omap(const ObjectKey& key, uint32_t offset)
    {
        std::string out = encode_object(key);
        append_u32(&out, offset);
        out.push_back('x');
        return out;
    }

    // 按字节布局逐字段解析。每读一个字段前都做长度/格式校验，任何一步失败
    // 立即返回 false，避免越界读。
    bool decode_object(std::string_view encoded, ObjectKey* out)
    {
        // 至少要能容纳固定前缀，否则连 shard/pool/hash 都读不全。
        if (encoded.size() <= kPrefixLen) {
            return false;
        }

        std::size_t pos = 0;

        // 第 1 个字段：shard(1 字节)。
        // 读出无符号字节后减去 0x80，还原成有符号的 [-128, 127]。
        out->shard = static_cast<int32_t>(static_cast<unsigned char>(encoded[pos])) - 0x80;
        pos += 1;

        // 第 2 个字段：pool(8 字节)。
        // 读出 uint64 后减去 2^63，把 [0, 2^64) 映射回 int64 的范围。
        uint64_t pool = read_u64(encoded, pos);
        out->pool = static_cast<int64_t>(pool - 0x8000000000000000ull);
        pos += 8;

        // 第 3 个字段：hash(4 字节)，本身无符号，直接读。
        out->hash = read_u32(encoded, pos);
        pos += 4;

        // 第 4、5 个字段：nspace 和 name，都是 '!' 结尾的转义字符串。
        // decode_escaped 是追加语义，所以先清空，保证 *out 被完整覆盖，
        // 而不是在调用方传入的旧内容后面接着写。
        out->nspace.clear();
        out->name.clear();
        if (!decode_escaped(encoded, &pos, &out->nspace)) {
            return false;
        }
        if (!decode_escaped(encoded, &pos, &out->name)) {
            return false;
        }

        // 第 6 个字段：固定分隔符 '='。
        if (pos >= encoded.size() || encoded[pos] != '=') {
            return false;
        }
        ++pos;

        // 第 7、8 个字段：snap 和 generation，各 8 字节。
        // 后面还必须留 1 字节放 'o' 后缀，所以要求 pos + 16 < size。
        if (pos + 16 >= encoded.size()) {
            return false;
        }
        out->snap = read_u64(encoded, pos);
        pos += 8;
        out->generation = read_u64(encoded, pos);
        pos += 8;

        // 最后一个字节必须是 'o'，且之后不能再有多余字节。
        if (pos + 1 != encoded.size() || encoded[pos] != 'o') {
            return false;
        }
        return true;
    }

    // omap 键的布局是：<对象键> | offset(4) | 'x'。
    // 因此最短也得有 5 字节(4 字节 offset + 1 字节 'x')，且末字节必须是 'x'。
    bool decode_omap(std::string_view encoded, ObjectKey* out, uint32_t* offset)
    {
        if (encoded.size() < 5 || encoded.back() != 'x') {
            return false;
        }

        // offset 位于倒数第 5 个字节开始的 4 个字节。
        *offset = read_u32(encoded, encoded.size() - 5);

        // 去掉 offset 和 'x' 后，剩下的应该是一个完整的对象键(以 'o' 结尾)。
        // 交给 decode_object 做全部字段的校验，避免在这里重复实现一遍。
        std::string_view object_part = encoded.substr(0, encoded.size() - 5);
        return decode_object(object_part, out);
    }

}  // namespace bs
