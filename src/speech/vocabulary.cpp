#include "speech/vocabulary.hpp"

#include "speech/text.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>

namespace rtx::speech {

std::string Vocabulary::prompt() const {
    std::string text;
    for (const std::string& term : terms) {
        text += text.empty() ? "" : ", ";
        text += term;
    }
    if (!text.empty()) {
        text += '.';
    }
    return text;
}

Vocabulary parseVocabulary(std::string_view text) {
    constexpr std::string_view kByteOrderMark = "\xEF\xBB\xBF";
    if (text.starts_with(kByteOrderMark)) {
        text.remove_prefix(kByteOrderMark.size());
    }
    Vocabulary vocabulary;
    while (!text.empty()) {
        const std::size_t end = text.find('\n');
        std::string_view line = text.substr(0, end);
        text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
        line = trimmed(line.substr(0, line.find('#')));
        if (!line.empty() && std::ranges::find(vocabulary.terms, line) == vocabulary.terms.end()) {
            vocabulary.terms.emplace_back(line);
        }
    }
    return vocabulary;
}

std::expected<Vocabulary, core::Error> loadVocabulary(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return core::makeError(core::ErrorCode::FileNotFound,
                               "Cannot read the vocabulary file " + path.string());
    }
    const std::string text{std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{}};
    return parseVocabulary(text);
}

}  // namespace rtx::speech
