#include "content/converter_output.hpp"

#include <algorithm>
#include <cstdlib>
#include <regex>

namespace lcd {

namespace {

constexpr std::size_t kLogMost = 400;
constexpr std::size_t kWarningsMost = 40;
/// What a line may be: a converter gone wrong can print a file
constexpr std::size_t kLineMost = 2000;

std::string trimmed(const std::string& text) {
    const std::size_t from = text.find_first_not_of(" \t\r");
    return from == std::string::npos ? "" : text.substr(from, text.find_last_not_of(" \t\r") - from + 1);
}

/// The rest of a line that starts so, the space before it left out
bool after(const std::string& text, const char* start, std::string& rest) {
    const std::string t = trimmed(text);
    if (!t.starts_with(start))
        return false;
    rest = trimmed(t.substr(std::char_traits<char>::length(start)));
    return !rest.empty();
}

} // namespace

void ConverterOutput::add(const std::string& piece) {
    for (const char c : piece) {
        // A bare return starts the line anew, as a progress bar on a terminal does
        if (c == '\n' || c == '\r') {
            if (!open_.empty())
                line(std::move(open_));
            open_.clear();
        } else if (open_.size() < kLineMost) {
            open_ += c;
        }
    }
}

void ConverterOutput::end(Step how) {
    if (!open_.empty())
        line(std::move(open_));
    open_.clear();
    if (!steps_.empty())
        steps_.back().state = how;
    percent_ = -1.0;
    doing_.clear();
}

void ConverterOutput::line(std::string text) {
    std::string rest;
    if (after(text, "==>", rest)) {
        if (!steps_.empty())
            steps_.back().state = Step::Done;
        steps_.push_back({rest, Step::Running});
        percent_ = -1.0;
        doing_.clear();
    } else if (after(text, "progress:", rest)) {
        // "40% measuring its road"
        char* end = nullptr;
        const double value = std::strtod(rest.c_str(), &end);
        const std::string tail = trimmed(end);
        if (end != rest.c_str() && tail.starts_with("%")) {
            percent_ = std::clamp(value, 0.0, 100.0);
            doing_ = trimmed(tail.substr(1));
        }
    } else if (after(text, "warning:", rest)) {
        if (warnings_.size() < kWarningsMost && std::ranges::find(warnings_, rest) == warnings_.end())
            warnings_.push_back(rest);
    } else if (after(text, "failed:", rest)) {
        failed_ = rest;
    }
    if (log_.size() >= kLogMost)
        log_.erase(log_.begin());
    log_.push_back(std::move(text));
}

std::string ConverterOutput::reason() const {
    // Its title says already that it was refused
    const auto plain = [](const std::string& why) {
        return why.starts_with("refused:") ? trimmed(why.substr(8)) : why;
    };
    if (!failed_.empty())
        return plain(failed_);
    // An exception's last line, without its type
    static const std::regex error(
        R"re(^(?:[A-Za-z_][\w.]*(?:Error|Exception|Exit)|Error|refused):\s*(.+)$)re");
    for (auto it = log_.rbegin(); it != log_.rend(); ++it) {
        std::smatch found;
        const std::string text = trimmed(*it);
        if (std::regex_match(text, found, error))
            return found[1];
    }
    return {};
}

} // namespace lcd
