#pragma once

#include <string>

namespace cpp_pinyin::v2
{
    std::u16string tone3ToTone(const std::u16string &pinyin);
    /// The TONE2 number placement pypinyin uses for a toneless syllable: after the main vowel, or after the
    /// final nasal when there is no vowel (men -> me5n, hao -> ha5o, hng -> hn5g). Empty stays empty.
    std::u16string placeNeutralTone2Five(const std::u16string &toneless);
    /// Move a trailing tone3 digit to its TONE2 position; inputs already in another shape pass unchanged.
    std::u16string tone2DigitsAfterVowel(const std::u16string &pinyin);
    namespace detail
    {
        /// True when at least one code unit is a tone-marked vowel/nasal this converter recognises.
        bool containsManToneDiacritic(const std::u16string &pinyin);
    }  // namespace detail
}  // namespace cpp_pinyin::v2
