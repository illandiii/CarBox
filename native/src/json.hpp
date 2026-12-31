// A small JSON reader for the messages VISE delivers. Read-only, bounded depth.
#pragma once
#include <charconv>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace json {

struct Value {
    enum class Type { null, boolean, number, text, list, object } type = Type::null;
    bool flag = false;
    double number = 0;
    std::string text;
    std::vector<Value> list;
    std::map<std::string, Value, std::less<>> object;

    const Value* find(std::string_view key) const
    {
        const auto it = object.find(key);
        return it == object.end() ? nullptr : &it->second;
    }
    std::string_view str(std::string_view key) const
    {
        const auto* v = find(key);
        return v && v->type == Type::text ? std::string_view(v->text) : std::string_view();
    }
    double num(std::string_view key, double fallback = 0) const
    {
        const auto* v = find(key);
        return v && v->type == Type::number ? v->number : fallback;
    }
};

class Reader {
public:
    explicit Reader(std::string_view s) : s_(s) {}

    std::optional<Value> read()
    {
        Value v;
        if (!value(v, 0))
            return std::nullopt;
        space();
        if (at_ != s_.size())
            return std::nullopt;
        return v;
    }

private:
    std::string_view s_;
    size_t at_ = 0;

    void space()
    {
        while (at_ < s_.size() && (s_[at_] == ' ' || s_[at_] == '\t' || s_[at_] == '\n' || s_[at_] == '\r'))
            ++at_;
    }
    bool take(char c)
    {
        space();
        if (at_ >= s_.size() || s_[at_] != c)
            return false;
        ++at_;
        return true;
    }
    bool word(std::string_view w)
    {
        if (s_.substr(at_, w.size()) != w)
            return false;
        at_ += w.size();
        return true;
    }
    bool hex(uint32_t& out)
    {
        if (at_ + 4 > s_.size())
            return false;
        const auto r = std::from_chars(s_.data() + at_, s_.data() + at_ + 4, out, 16);
        if (r.ec != std::errc() || r.ptr != s_.data() + at_ + 4)
            return false;
        at_ += 4;
        return true;
    }
    static void utf8(std::string& to, uint32_t c)
    {
        if (c < 0x80) {
            to += static_cast<char>(c);
        } else if (c < 0x800) {
            to += static_cast<char>(0xC0 | c >> 6);
            to += static_cast<char>(0x80 | (c & 63));
        } else if (c < 0x10000) {
            to += static_cast<char>(0xE0 | c >> 12);
            to += static_cast<char>(0x80 | (c >> 6 & 63));
            to += static_cast<char>(0x80 | (c & 63));
        } else {
            to += static_cast<char>(0xF0 | c >> 18);
            to += static_cast<char>(0x80 | (c >> 12 & 63));
            to += static_cast<char>(0x80 | (c >> 6 & 63));
            to += static_cast<char>(0x80 | (c & 63));
        }
    }
    bool string(std::string& out)
    {
        if (!take('"'))
            return false;
        while (at_ < s_.size()) {
            const char c = s_[at_++];
            if (c == '"')
                return true;
            if (static_cast<unsigned char>(c) < 0x20)
                return false;
            if (c != '\\') {
                out += c;
                continue;
            }
            if (at_ >= s_.size())
                return false;
            switch (s_[at_++]) {
            case '"': out += '"'; break;
            case '\\': out += '\\'; break;
            case '/': out += '/'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            case 'u': {
                uint32_t a = 0, b = 0;
                if (!hex(a))
                    return false;
                if (a >= 0xDC00 && a < 0xE000)
                    return false;
                if (a >= 0xD800 && a < 0xDC00) {
                    if (!word("\\u") || !hex(b) || b < 0xDC00 || b >= 0xE000)
                        return false;
                    a = 0x10000 + ((a - 0xD800) << 10) + (b - 0xDC00);
                }
                utf8(out, a);
                break;
            }
            default: return false;
            }
        }
        return false;
    }
    bool value(Value& v, int depth)
    {
        if (depth > 8)
            return false;
        space();
        if (at_ >= s_.size())
            return false;
        const char c = s_[at_];
        if (c == '{') {
            ++at_;
            v.type = Value::Type::object;
            if (take('}'))
                return true;
            do {
                std::string key;
                space();
                if (!string(key) || !take(':'))
                    return false;
                Value child;
                if (!value(child, depth + 1))
                    return false;
                v.object.insert_or_assign(std::move(key), std::move(child));
            } while (take(','));
            return take('}');
        }
        if (c == '[') {
            ++at_;
            v.type = Value::Type::list;
            if (take(']'))
                return true;
            do {
                Value child;
                if (!value(child, depth + 1))
                    return false;
                v.list.push_back(std::move(child));
            } while (take(','));
            return take(']');
        }
        if (c == '"') {
            v.type = Value::Type::text;
            return string(v.text);
        }
        if (word("true")) {
            v.type = Value::Type::boolean;
            v.flag = true;
            return true;
        }
        if (word("false")) {
            v.type = Value::Type::boolean;
            return true;
        }
        if (word("null"))
            return true;
        const auto r = std::from_chars(s_.data() + at_, s_.data() + s_.size(), v.number);
        if (r.ec != std::errc() || r.ptr == s_.data() + at_)
            return false;
        at_ = static_cast<size_t>(r.ptr - s_.data());
        v.type = Value::Type::number;
        return true;
    }
};

inline std::optional<Value> parse(std::string_view s) { return Reader(s).read(); }

} // namespace json
