#include "kv.h"

#include <utility>

namespace kv
{
    namespace
    {

        std::string to_string(std::string_view sv)
        {
            if (sv.empty()) {
                return {};
            }
            return std::string(sv.data(), sv.size());
        }

    }  // namespace

    std::string combine(std::string_view prefix, std::string_view key)
    {
        std::string out;
        out.reserve(prefix.size() + 1 + key.size());
        if (!prefix.empty()) {
            out.append(prefix.data(), prefix.size());
        }
        out.push_back('\0');
        if (!key.empty()) {
            out.append(key.data(), key.size());
        }
        return out;
    }

    bool prefix_end(std::string_view prefix, std::string* out)
    {
        *out = to_string(prefix);
        out->push_back('\xff');
        return true;
    }

    void Store::put(std::string_view prefix, std::string_view key, std::string_view value)
    {
        db_[combine(prefix, key)] = to_string(value);
    }

    bool Store::get(std::string_view prefix, std::string_view key, std::string* value) const
    {
        auto it = db_.find(combine(prefix, key));
        if (it == db_.end()) {
            return false;
        }
        *value = it->second;
        return true;
    }

    void Store::erase(std::string_view prefix, std::string_view key)
    {
        db_.erase(combine(prefix, key));
    }

    Store::Iterator::Iterator(const Store* store, std::string prefix, std::string start, std::string end,
                              Map::const_iterator it, Map::const_iterator limit)
        : store_(store)
        , prefix_(std::move(prefix))
        , start_(std::move(start))
        , end_(std::move(end))
        , it_(it)
        , limit_(limit)
    {
        skip_to_start();
    }

    bool Store::Iterator::in_prefix(std::string_view composite) const
    {
        if (prefix_.empty()) {
            return true;
        }
        return composite.compare(0, prefix_.size(), prefix_) == 0;
    }

    void Store::Iterator::skip_to_start()
    {
        if (start_.empty()) {
            return;
        }
        while (it_ != limit_ && in_prefix(it_->first) && key() < start_) {
            ++it_;
            ++store_->keys_scanned_;
        }
    }

    bool Store::Iterator::valid() const
    {
        if (it_ == limit_) {
            return false;
        }
        if (!in_prefix(it_->first)) {
            return false;
        }
        if (!start_.empty() && key() < start_) {
            return false;
        }
        if (!end_.empty() && key() >= end_) {
            return false;
        }
        return true;
    }

    std::string_view Store::Iterator::key() const
    {
        if (prefix_.empty()) {
            return it_->first;
        }
        return std::string_view(it_->first).substr(prefix_.size() + 1);
    }

    std::string_view Store::Iterator::value() const
    {
        return it_->second;
    }

    void Store::Iterator::next()
    {
        if (it_ != limit_) {
            ++it_;
            ++store_->keys_scanned_;
        }
    }

    Store::Iterator Store::iterate_wholespace(std::string_view prefix) const
    {
        // Whole-space path: locate the first key >= prefix and let in_prefix()
        // decide where the matching range ends.
        auto it = db_.lower_bound(to_string(prefix));
        ++keys_scanned_;
        return Iterator(this, to_string(prefix), {}, {}, it, db_.end());
    }

    Store::Iterator Store::iterate(std::string_view prefix, std::string_view start, std::string_view end) const
    {
        std::string lo;
        std::string hi;
        bool has_hi = false;

        if (prefix.empty()) {
            // Whole-store iteration: start/end are raw composite keys.
            if (!end.empty()) {
                hi = to_string(end);
                has_hi = true;
            }
        } else {
            lo = combine(prefix, "");
            if (!end.empty()) {
                hi = combine(prefix, end);
                has_hi = true;
            } else {
                has_hi = prefix_end(combine(prefix, ""), &hi);
            }
        }

        auto it = db_.lower_bound(lo);
        ++keys_scanned_;
        auto limit = has_hi ? db_.lower_bound(hi) : db_.end();
        return Iterator(this, to_string(prefix), to_string(start), to_string(end), it, limit);
    }

}  // namespace kv
