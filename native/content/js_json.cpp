#include "content/js_json.hpp"

#include "core/js_text.hpp"

#include <algorithm>
#include <charconv>
#include <cstdlib>

namespace lcd {

namespace {

bool isSurrogate(char16_t c) {
    return c >= 0xD800 && c <= 0xDFFF;
}

} // namespace

std::u16string trimmed(std::u16string_view text) {
    std::size_t from = 0;
    std::size_t to = text.size();
    while (from < to && js::isSpace(text[from]))
        from++;
    while (to > from && js::isSpace(text[to - 1]))
        to--;
    return std::u16string(text.substr(from, to - from));
}

std::u16string fromUtf8(std::string_view bytes) {
    // The WHATWG decoder: each byte that can't go on a sequence is one U+FFFD, and the sequence is tried
    // again from it
    std::u16string out;
    std::size_t i = 0;
    const auto put = [&out](char32_t code) {
        if (code >= 0x10000) {
            code -= 0x10000;
            out += static_cast<char16_t>(0xD800 + (code >> 10));
            out += static_cast<char16_t>(0xDC00 + (code & 0x3FF));
        } else {
            out += static_cast<char16_t>(code);
        }
    };
    while (i < bytes.size()) {
        const auto b = static_cast<unsigned char>(bytes[i]);
        if (b < 0x80) {
            put(b);
            i++;
            continue;
        }
        std::size_t need = 0;
        char32_t code = 0;
        unsigned char lower = 0x80;
        unsigned char upper = 0xBF;
        if (b >= 0xC2 && b <= 0xDF) {
            need = 1;
            code = b & 0x1F;
        } else if (b >= 0xE0 && b <= 0xEF) {
            lower = b == 0xE0 ? 0xA0 : 0x80;
            upper = b == 0xED ? 0x9F : 0xBF;
            need = 2;
            code = b & 0xF;
        } else if (b >= 0xF0 && b <= 0xF4) {
            lower = b == 0xF0 ? 0x90 : 0x80;
            upper = b == 0xF4 ? 0x8F : 0xBF;
            need = 3;
            code = b & 0x7;
        } else {
            put(0xFFFD);
            i++;
            continue;
        }
        std::size_t k = 1;
        bool good = true;
        for (; k <= need; k++) {
            if (i + k >= bytes.size()) {
                good = false;
                break;
            }
            const auto c = static_cast<unsigned char>(bytes[i + k]);
            if (c < lower || c > upper) {
                good = false;
                break;
            }
            lower = 0x80;
            upper = 0xBF;
            code = code << 6 | (c & 0x3F);
        }
        if (good) {
            put(code);
            i += need + 1;
        } else {
            put(0xFFFD);
            i += k;
        }
    }
    if (!out.empty() && out.front() == 0xFEFF)
        out.erase(0, 1);
    return out;
}

std::string toUtf8(std::u16string_view text) {
    std::string out;
    for (std::size_t i = 0; i < text.size(); i++) {
        char32_t code = text[i];
        if (code >= 0xD800 && code <= 0xDBFF && i + 1 < text.size() && text[i + 1] >= 0xDC00 &&
            text[i + 1] <= 0xDFFF)
            code = 0x10000 + ((code - 0xD800) << 10) + (text[++i] - 0xDC00);
        else if (isSurrogate(static_cast<char16_t>(code)))
            code = 0xFFFD;
        if (code < 0x80) {
            out += static_cast<char>(code);
        } else if (code < 0x800) {
            out += static_cast<char>(0xC0 | (code >> 6));
            out += static_cast<char>(0x80 | (code & 0x3F));
        } else if (code < 0x10000) {
            out += static_cast<char>(0xE0 | (code >> 12));
            out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (code & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (code >> 18));
            out += static_cast<char>(0x80 | ((code >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (code & 0x3F));
        }
    }
    return out;
}

namespace js {

bool isSpace(char16_t c) {
    switch (c) {
    case 0x09:
    case 0x0A:
    case 0x0B:
    case 0x0C:
    case 0x0D:
    case 0x20:
    case 0xA0:
    case 0x1680:
    case 0x2028:
    case 0x2029:
    case 0x202F:
    case 0x205F:
    case 0x3000:
    case 0xFEFF:
        return true;
    default:
        return c >= 0x2000 && c <= 0x200A;
    }
}

std::u16string ascii(std::string_view text) {
    return {text.begin(), text.end()};
}

bool sameText(std::u16string_view a, std::string_view b) {
    return std::ranges::equal(a, b, [](char16_t x, char y) { return x == static_cast<unsigned char>(y); });
}

Value number(double x) {
    Value v;
    v.type = Value::Type::Number;
    v.number = x;
    return v;
}
Value string(std::u16string text) {
    Value v;
    v.type = Value::Type::String;
    v.text = std::move(text);
    return v;
}
Value object() {
    Value v;
    v.type = Value::Type::Object;
    return v;
}

namespace {

// ---- JSON.parse ----

class Reader {
public:
    explicit Reader(std::u16string_view text) : text_(text) {}

    std::optional<Value> whole() {
        std::optional<Value> v = value();
        space();
        if (!v || at_ != text_.size())
            return std::nullopt;
        return v;
    }

private:
    std::u16string_view text_;
    std::size_t at_ = 0;
    int depth_ = 0;
    static constexpr int kDeepest = 1000;

    void space() {
        while (at_ < text_.size() &&
               (text_[at_] == u' ' || text_[at_] == u'\t' || text_[at_] == u'\n' || text_[at_] == u'\r'))
            at_++;
    }
    bool word(std::u16string_view w) {
        if (text_.substr(at_, w.size()) != w)
            return false;
        at_ += w.size();
        return true;
    }
    bool digit() const { return at_ < text_.size() && text_[at_] >= u'0' && text_[at_] <= u'9'; }

    std::optional<Value> value() {
        // Deeper than anything the game writes: nothing from outside may use up the stack
        if (++depth_ > kDeepest)
            return std::nullopt;
        std::optional<Value> out = valueHere();
        depth_--;
        return out;
    }
    std::optional<Value> valueHere() {
        space();
        if (at_ >= text_.size())
            return std::nullopt;
        const char16_t c = text_[at_];
        if (c == u'{')
            return members();
        if (c == u'[')
            return items();
        if (c == u'"') {
            std::optional<std::u16string> s = quoted();
            if (!s)
                return std::nullopt;
            return string(std::move(*s));
        }
        Value v;
        if (word(u"true")) {
            v.type = Value::Type::Bool;
            v.flag = true;
            return v;
        }
        if (word(u"false")) {
            v.type = Value::Type::Bool;
            return v;
        }
        if (word(u"null"))
            return v;
        if (c == u'-' || (c >= u'0' && c <= u'9'))
            return numeral();
        return std::nullopt;
    }

    std::optional<Value> numeral() {
        const std::size_t from = at_;
        if (text_[at_] == u'-')
            at_++;
        if (!digit())
            return std::nullopt;
        if (text_[at_] == u'0')
            at_++;
        else
            while (digit())
                at_++;
        if (at_ < text_.size() && text_[at_] == u'.') {
            at_++;
            if (!digit())
                return std::nullopt;
            while (digit())
                at_++;
        }
        if (at_ < text_.size() && (text_[at_] == u'e' || text_[at_] == u'E')) {
            at_++;
            if (at_ < text_.size() && (text_[at_] == u'+' || text_[at_] == u'-'))
                at_++;
            if (!digit())
                return std::nullopt;
            while (digit())
                at_++;
        }
        const std::string digits(text_.begin() + static_cast<std::ptrdiff_t>(from),
                                 text_.begin() + static_cast<std::ptrdiff_t>(at_));
        double x = 0.0;
        const auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), x);
        // Past a double's range: Infinity or 0, as JavaScript reads it
        if (error == std::errc::result_out_of_range)
            x = std::strtod(digits.c_str(), nullptr);
        return number(x);
    }

    std::optional<std::u16string> quoted() {
        at_++;
        std::u16string out;
        while (true) {
            if (at_ >= text_.size())
                return std::nullopt;
            const char16_t c = text_[at_++];
            if (c == u'"')
                return out;
            if (c < 0x20)
                return std::nullopt;
            if (c != u'\\') {
                out += c;
                continue;
            }
            if (at_ >= text_.size())
                return std::nullopt;
            switch (text_[at_++]) {
            case u'"':
                out += u'"';
                break;
            case u'\\':
                out += u'\\';
                break;
            case u'/':
                out += u'/';
                break;
            case u'b':
                out += u'\b';
                break;
            case u'f':
                out += u'\f';
                break;
            case u'n':
                out += u'\n';
                break;
            case u'r':
                out += u'\r';
                break;
            case u't':
                out += u'\t';
                break;
            case u'u': {
                if (at_ + 4 > text_.size())
                    return std::nullopt;
                char16_t code = 0;
                for (int i = 0; i < 4; i++) {
                    const char16_t h = text_[at_++];
                    const int d = h >= u'0' && h <= u'9'   ? h - u'0'
                                  : h >= u'a' && h <= u'f' ? h - u'a' + 10
                                  : h >= u'A' && h <= u'F' ? h - u'A' + 10
                                                           : -1;
                    if (d < 0)
                        return std::nullopt;
                    code = static_cast<char16_t>(code * 16 + d);
                }
                out += code;
                break;
            }
            default:
                return std::nullopt;
            }
        }
    }

    std::optional<Value> items() {
        at_++;
        Value out;
        out.type = Value::Type::Array;
        space();
        if (at_ < text_.size() && text_[at_] == u']') {
            at_++;
            return out;
        }
        while (true) {
            std::optional<Value> item = value();
            if (!item)
                return std::nullopt;
            out.items.push_back(std::move(*item));
            space();
            if (at_ >= text_.size())
                return std::nullopt;
            const char16_t c = text_[at_++];
            if (c == u']')
                return out;
            if (c != u',')
                return std::nullopt;
        }
    }

    std::optional<Value> members() {
        at_++;
        Value out = object();
        space();
        if (at_ < text_.size() && text_[at_] == u'}') {
            at_++;
            return out;
        }
        while (true) {
            space();
            if (at_ >= text_.size() || text_[at_] != u'"')
                return std::nullopt;
            std::optional<std::u16string> key = quoted();
            if (!key)
                return std::nullopt;
            space();
            if (at_ >= text_.size() || text_[at_] != u':')
                return std::nullopt;
            at_++;
            std::optional<Value> item = value();
            if (!item)
                return std::nullopt;
            out.set(std::move(*key), std::move(*item));
            space();
            if (at_ >= text_.size())
                return std::nullopt;
            const char16_t c = text_[at_++];
            if (c == u'}')
                return out;
            if (c != u',')
                return std::nullopt;
        }
    }
};

// ---- JSON.stringify ----

void quote(std::u16string& out, std::u16string_view text) {
    static constexpr char kHex[] = "0123456789abcdef";
    out += u'"';
    for (std::size_t i = 0; i < text.size(); i++) {
        const char16_t c = text[i];
        const auto escaped = [&out](char16_t code) {
            out += u"\\u";
            for (int shift = 12; shift >= 0; shift -= 4)
                out += static_cast<char16_t>(kHex[(code >> shift) & 0xF]);
        };
        switch (c) {
        case u'"':
            out += u"\\\"";
            continue;
        case u'\\':
            out += u"\\\\";
            continue;
        case u'\b':
            out += u"\\b";
            continue;
        case u'\f':
            out += u"\\f";
            continue;
        case u'\n':
            out += u"\\n";
            continue;
        case u'\r':
            out += u"\\r";
            continue;
        case u'\t':
            out += u"\\t";
            continue;
        default:
            break;
        }
        if (c < 0x20) {
            escaped(c);
        } else if (c >= 0xD800 && c <= 0xDBFF) {
            // A pair stays as it is; a lone half is written as its escape (well-formed JSON.stringify)
            if (i + 1 < text.size() && text[i + 1] >= 0xDC00 && text[i + 1] <= 0xDFFF) {
                out += c;
                out += text[++i];
            } else {
                escaped(c);
            }
        } else if (c >= 0xDC00 && c <= 0xDFFF) {
            escaped(c);
        } else {
            out += c;
        }
    }
    out += u'"';
}

} // namespace

std::optional<Value> parseJson(std::u16string_view text) {
    return Reader(text).whole();
}

void Writer::open() {
    out_ += u'{';
    depth_++;
    first_ = true;
}

void Writer::close() {
    depth_--;
    if (!first_)
        line();
    out_ += u'}';
    first_ = false;
}

void Writer::key(std::string_view name) {
    if (!first_)
        out_ += u',';
    line();
    quote(out_, ascii(name));
    out_ += u':';
    if (indent_ > 0)
        out_ += u' ';
    first_ = false;
}

void Writer::number(std::string_view name, double x) {
    key(name);
    // JSON has no word for NaN or the infinities
    out_ += ascii(std::isfinite(x) ? js::text(x) : "null");
}

void Writer::text(std::string_view name, std::u16string_view value) {
    key(name);
    quote(out_, value);
}

void Writer::inside(std::string_view name) {
    key(name);
    open();
}

void Writer::line() {
    if (indent_ <= 0)
        return;
    out_ += u'\n';
    out_.append(static_cast<std::size_t>(depth_ * indent_), u' ');
}

void Writer::flag(std::string_view name, bool value) {
    key(name);
    out_ += value ? u"true" : u"false";
}

void Writer::next() {
    if (!first_)
        out_ += u',';
    line();
    first_ = false;
}

void Writer::list(std::string_view name) {
    key(name);
    out_ += u'[';
    depth_++;
    first_ = true;
}

void Writer::endList() {
    depth_--;
    if (!first_)
        line();
    out_ += u']';
    first_ = false;
}

void Writer::item() {
    next();
    open();
}

void Writer::item(double x) {
    next();
    out_ += ascii(std::isfinite(x) ? js::text(x) : "null");
}

void Writer::item(std::u16string_view value) {
    next();
    quote(out_, value);
}

void Writer::nullItem() {
    next();
    out_ += u"null";
}

void Writer::null(std::string_view name) {
    key(name);
    out_ += u"null";
}

} // namespace js

} // namespace lcd
