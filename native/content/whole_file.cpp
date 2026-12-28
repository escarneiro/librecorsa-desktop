#include "content/whole_file.hpp"

#include <fstream>
#include <ios>
#include <stdexcept>
#include <system_error>

namespace lcd {

std::optional<std::string> contentsOf(const std::filesystem::path& file, std::size_t most) {
    std::error_code error;
    const auto size = std::filesystem::file_size(file, error);
    if (error || size > most)
        return std::nullopt;
    std::ifstream in(file, std::ios::binary);
    std::string text(static_cast<std::size_t>(size), '\0');
    if (!in.read(text.data(), static_cast<std::streamsize>(size)))
        return std::nullopt;
    return text;
}

void writeWhole(const std::filesystem::path& file, const std::string& text) {
    std::error_code error;
    std::filesystem::create_directories(file.parent_path(), error);
    if (error)
        throw std::runtime_error("Can't make " + file.parent_path().string() + ": " + error.message());
    const std::filesystem::path next = std::filesystem::path(file) += ".new";
    {
        std::ofstream out(next, std::ios::binary | std::ios::trunc);
        out << text;
        out.flush();
        if (!out)
            throw std::runtime_error("Can't write " + next.string());
    }
    std::filesystem::rename(next, file, error);
    if (error)
        throw std::runtime_error("Can't replace " + file.string() + ": " + error.message());
}

} // namespace lcd
