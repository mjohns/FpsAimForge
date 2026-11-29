#include "search.h"

#include <iostream>
#include <string_view>

#include "absl/strings/ascii.h"
#include "absl/strings/str_split.h"
#include "aim/common/name_util.h"

namespace aim {
namespace {

std::vector<std::string_view> SplitCamelCase(const std::string_view& full_word) {
  if (full_word.length() < 3) {
    return {};
  }

  std::vector<int> word_starts;
  word_starts.push_back(0);
  for (size_t i = 0; i < full_word.length() - 1; ++i) {
    if (absl::ascii_islower(static_cast<unsigned char>(full_word[i])) &&
        absl::ascii_isupper(static_cast<unsigned char>(full_word[i + 1]))) {
      // Is lower and the next letter is upper.
      word_starts.push_back(i + 1);
    }
  }

  if (word_starts.size() <= 1) {
    return {};
  }
  std::vector<std::string_view> words;
  for (size_t i = 0; i < word_starts.size() - 1; ++i) {
    words.push_back(full_word.substr(word_starts[i], word_starts[i + 1] - word_starts[i]));
  }
  words.push_back(full_word.substr(word_starts.back()));
  return words;
}

bool InputMatchesSearchWord(const std::vector<std::string>& input_word_parts,
                            const std::string_view search_word) {
  if (search_word.starts_with("-")) {
    if (search_word.size() == 1) {
      return true;
    }
    for (const std::string& value : input_word_parts) {
      if (absl::StartsWith(value, search_word.substr(1))) {
        return false;
      }
    }
    return true;
  }
  for (const std::string& value : input_word_parts) {
    if (absl::StartsWith(value, search_word)) {
      return true;
    }
  }
  return false;
}

}  // namespace

SearchQuery GetSearchQuery(const std::string& text) {
  SearchQuery query;
  if (text.size() == 0) {
    return {};
  }
  std::vector<std::string_view> search_words =
      absl::StrSplit(text, absl::ByAnyChar(" \t\n\r\f\v"), absl::SkipEmpty());
  std::vector<std::string> result;
  for (std::string_view part : search_words) {
    bool is_dynamic_suffix = query.name_info.SetDynamicSuffixValue(part);
    if (!is_dynamic_suffix) {
      query.search_words.push_back(absl::AsciiStrToLower(part));
    }
  }
  return query;
}

std::vector<std::string> GetSearchWords(const std::string& text) {
  if (text.size() == 0) {
    return {};
  }
  std::vector<std::string_view> search_words = absl::StrSplit(text, ' ');
  std::vector<std::string> result;
  for (auto& part : search_words) {
    std::string normalized_part = absl::AsciiStrToLower(absl::StripAsciiWhitespace(part));
    if (normalized_part.size() > 0) {
      result.push_back(std::move(normalized_part));
    }
  }
  return result;
}

bool StringMatchesSearch(const std::string& input,
                         const std::vector<std::string>& search_words,
                         bool empty_matches) {
  if (search_words.size() == 0) {
    return empty_matches;
  }

  std::vector<std::string_view> base_input_words = absl::StrSplit(input, ' ');
  std::vector<std::string> input_words;
  for (auto& word : base_input_words) {
    input_words.push_back(absl::AsciiStrToLower(word));
    for (auto& camel_case_part : SplitCamelCase(word)) {
      input_words.push_back(absl::AsciiStrToLower(camel_case_part));
    }
  }

  for (auto& part : search_words) {
    if (!InputMatchesSearchWord(input_words, part)) {
      return false;
    }
  }
  return true;
}

bool StringMatchesContainsSearch(const std::string& input,
                                 const std::vector<std::string>& search_words,
                                 bool empty_matches) {
  if (search_words.size() == 0) {
    return empty_matches;
  }

  auto lower_input = absl::AsciiStrToLower(input);
  for (const std::string& search_word : search_words) {
    if (search_word.size() > 0 && !lower_input.contains(search_word)) {
      return false;
    }
  }
  return true;
}

bool FuzzyMatch(const std::string& str, const std::string& pattern) {
  size_t p_idx = 0;
  size_t s_idx = 0;

  while (p_idx < pattern.length() && s_idx < str.length()) {
    if (absl::ascii_tolower(static_cast<unsigned char>(pattern[p_idx])) ==
        absl::ascii_tolower(static_cast<unsigned char>(str[s_idx]))) {
      p_idx++;
    }
    s_idx++;
  }

  return p_idx == pattern.length();
}

}  // namespace aim
