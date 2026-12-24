export module greeting;

import std;

/// @brief Repeats a word, with contracts like those of GFC.
/// @param[in] word   the word.
/// @param[in] count  how often; must be positive.
/// @return the repeated word.
export std::string repeat(std::string_view word, int count) pre(count > 0) post(text : !text.empty())
{
    return std::views::repeat(word, count) | std::views::join | std::ranges::to<std::string>();
}
