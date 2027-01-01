#pragma once

#include <cmath>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

/// Text and JSON as JavaScript has them: UTF-16, perhaps with half a surrogate pair, the same numbers and
/// escapes
namespace lcd {

/// UTF-8 bytes as a browser reads them (`TextDecoder`, `File.text()`): bad bytes become U+FFFD, a leading BOM
/// goes
std::u16string fromUtf8(std::string_view bytes);
/// String.trim
std::u16string trimmed(std::u16string_view text);
/// UTF-16 as UTF-8, a lone surrogate as U+FFFD (`TextEncoder`)
std::string toUtf8(std::u16string_view text);

namespace js {

/// JavaScript's WhiteSpace and LineTerminator (`String.prototype.trim`, `\s`)
bool isSpace(char16_t c);
std::u16string ascii(std::string_view text);
bool sameText(std::u16string_view a, std::string_view b);

struct Value {
    enum class Type { Null, Bool, Number, String, Array, Object } type = Type::Null;
    bool flag = false;
    double number = 0.0;
    std::u16string text;
    std::vector<Value> items;
    /// A key given twice keeps its first place and its last value, as in a JavaScript object. Apart, so that
    /// no pair needs the Value whole before it is
    std::vector<std::u16string> keys;
    std::vector<Value> values;

    bool isRecord() const { return type == Type::Object; }
    bool isFinite() const { return type == Type::Number && std::isfinite(number); }
    const Value* at(std::string_view key) const {
        for (std::size_t i = 0; i < keys.size(); i++)
            if (sameText(keys[i], key))
                return &values[i];
        return nullptr;
    }
    void set(std::u16string key, Value value) {
        for (std::size_t i = 0; i < keys.size(); i++)
            if (keys[i] == key) {
                values[i] = std::move(value);
                return;
            }
        keys.push_back(std::move(key));
        values.push_back(std::move(value));
    }
};

Value number(double x);
Value string(std::u16string text);
Value object();

/// JSON.parse; nothing where it throws, or for JSON nested deeper than a thousand levels
std::optional<Value> parseJson(std::u16string_view text);

/// An object written as JSON.stringify writes it, with `indent` spaces a level or on one line
class Writer {
public:
    explicit Writer(int indent) : indent_(indent) {}

    void open();
    void close();
    void key(std::string_view name);
    void number(std::string_view name, double x);
    void text(std::string_view name, std::u16string_view value);
    void null(std::string_view name);
    void flag(std::string_view name, bool value);
    void inside(std::string_view name);
    /// A list, and what goes in it: objects (then `close`), numbers, texts and nulls
    void list(std::string_view name);
    void endList();
    void item();
    void item(double x);
    void item(std::u16string_view value);
    void nullItem();
    std::u16string done() { return std::move(out_); }

private:
    int indent_;
    int depth_ = 0;
    bool first_ = true;
    std::u16string out_;

    void line();
    void next();
};

} // namespace js

} // namespace lcd
