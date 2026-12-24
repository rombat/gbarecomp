#pragma once

#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace gbarecomp {

// Rewriting a file that exists but can't be read would lose what it holds.
inline bool can_rewrite(const std::string& path) {
    std::error_code ignored;
    return std::ifstream(path).good() || !std::filesystem::exists(path, ignored);
}

// Replaces the file in one go, so a crash can't leave half of it.
inline bool replace_file(const std::string& path, const std::string& text) {
    const std::string draft = path + ".tmp";
    {
        std::ofstream output(draft, std::ios::trunc);
        output << text;
        output.close();
        if (!output) return false;
    }
    std::error_code error;
    std::filesystem::rename(draft, path, error);
    if (!error) return true;
    std::error_code ignored;
    std::filesystem::remove(draft, ignored);
    return false;
}

// Sets one `key = value` under [section], and leaves every other line alone.
inline void save_ini_value(const std::string& path, const std::string& section,
                           const std::string& key, const std::string& value) {
    if (path.empty() || !can_rewrite(path)) return;
    const auto trim = [](const std::string& text) {
        const auto first = text.find_first_not_of(" \t\r");
        const auto last = text.find_last_not_of(" \t\r");
        return first == std::string::npos ? std::string() : text.substr(first, last - first + 1);
    };
    const auto same = [](const std::string& a, const std::string& b) {
        if (a.size() != b.size()) return false;
        for (std::size_t i = 0; i < a.size(); ++i)
            if (std::tolower(static_cast<unsigned char>(a[i])) !=
                std::tolower(static_cast<unsigned char>(b[i])))
                return false;
        return true;
    };

    const std::string entry = key + " = " + value;
    std::vector<std::string> lines;
    bool inside = false, done = false;
    std::size_t section_end = 0;  // where a new key goes, 0 without the section
    {
        std::ifstream input(path);
        std::string line;
        while (std::getline(input, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            const std::string text = trim(line);
            if (!text.empty() && text.front() == '[') {
                inside = same(text.substr(0, text.find(']') + 1), "[" + section + "]");
            } else if (inside && !text.empty() && text.front() != '#' && text.front() != ';' &&
                       same(trim(text.substr(0, text.find('='))), key)) {
                if (done) continue;
                line = entry;
                done = true;
            }
            lines.push_back(line);
            if (inside && !text.empty()) section_end = lines.size();
        }
    }
    if (!done && section_end) {
        lines.insert(lines.begin() + static_cast<std::ptrdiff_t>(section_end), entry);
    } else if (!done) {
        if (!lines.empty()) lines.emplace_back();
        lines.push_back("[" + section + "]");
        lines.push_back(entry);
    }

    std::ostringstream text;
    for (const auto& line : lines) text << line << '\n';
    replace_file(path, text.str());
}

}  // namespace gbarecomp
