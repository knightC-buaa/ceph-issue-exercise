#include "key_codec.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace bs
{
    namespace
    {
        void append_u64(std::string* out, uint64_t v)
        {
            // 当前实现按低字节在前写入。
            for (int i = 0; i < 8; ++i) {
                out->push_back(static_cast<char>(v & 0xff));
                v >>= 8;
            }
        }

        void append_u32(std::string* out, uint32_t v)
        {
            for (int i = 0; i < 4; ++i) {
                out->push_back(static_cast<char>(v & 0xff));
                v >>= 8;
            }
        }

        uint64_t read_u64(std::string_view in, std::size_t pos)
        {
            uint64_t v = 0;
            for (int i = 0; i < 8; ++i) {
                v = (v << 8) | static_cast<unsigned char>(in[pos + i]);
            }
            return v;
        }

        uint32_t read_u32(std::string_view in, std::size_t pos)
        {
            uint32_t v = 0;
            for (int i = 0; i < 4; ++i) {
                v = (v << 8) | static_cast<unsigned char>(in[pos + i]);
            }
            return v;
        }

        void append_shard(std::string* out, int32_t shard)
        {
            // shard 占 1 字节。
            out->push_back(static_cast<char>(shard));
        }

        void append_pool(std::string* out, int64_t pool)
        {
            // pool 占 8 字节。
            append_u64(out, static_cast<uint64_t>(pool));
        }

        void append_escaped(std::string* out, std::string_view value)
        {
            // 在字符串末尾追加 '!' 作为结束符。
            out->append(value.data(), value.size());
            out->push_back('!');
        }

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

    std::string encode_prefix(const ObjectKey& key)
    {
        std::string out;
        out.reserve(kPrefixLen);
        append_shard(&out, key.shard);
        append_pool(&out, key.pool);
        append_u32(&out, key.hash);
        return out;
    }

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

    std::string encode_omap(const ObjectKey& key, uint32_t offset)
    {
        std::string out = encode_object(key);
        append_u32(&out, offset);
        out.push_back('x');
        return out;
    }

    bool decode_object(std::string_view encoded, ObjectKey* out)
    {
        if (encoded.size() <= kPrefixLen) {
            return false;
        }

        std::size_t pos = 0;
        out->shard = static_cast<int32_t>(static_cast<unsigned char>(encoded[pos])) - 0x80;
        pos += 1;

        uint64_t pool = read_u64(encoded, pos);
        out->pool = static_cast<int64_t>(pool - 0x8000000000000000ull);
        pos += 8;

        out->hash = read_u32(encoded, pos);
        pos += 4;

        if (!decode_escaped(encoded, &pos, &out->nspace)) {
            return false;
        }
        if (!decode_escaped(encoded, &pos, &out->name)) {
            return false;
        }
        if (pos >= encoded.size() || encoded[pos] != '=') {
            return false;
        }
        ++pos;

        if (pos + 16 >= encoded.size()) {
            return false;
        }
        out->snap = read_u64(encoded, pos);
        pos += 8;
        out->generation = read_u64(encoded, pos);
        pos += 8;

        if (pos + 1 != encoded.size() || encoded[pos] != 'o') {
            return false;
        }
        return true;
    }

    bool decode_omap(std::string_view encoded, ObjectKey* out, uint32_t* offset)
    {
        if (encoded.size() < 5 || encoded.back() != 'x') {
            return false;
        }
        *offset = read_u32(encoded, encoded.size() - 5);
        std::string_view object_part = encoded.substr(0, encoded.size() - 5);
        return decode_object(object_part, out);
    }

}  // namespace bs
