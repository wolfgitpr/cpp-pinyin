#include <algorithm>
#include <array>
#include <unordered_map>

#include <cpp-pinyin2/core/G2pglobal.h>
#include <cpp-pinyin2/dialects/ManTone.h>

#include "ManToneUtil.h"

namespace cpp_pinyin::v2
{
    // Local ASCII-letter test. cpp_pinyin::v2::isLetter() is an exported symbol (cpp-pinyin2/G2pglobal.h),
    // so calls to it from this translation unit cannot be inlined and cost one call per character
    // of every reading. Its definition is exactly the range test below (src/G2pglobal.cpp), so this
    // is equivalent for every possible char16_t.
    static inline bool isAsciiLetter(const char16_t c) { return (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z'); }

    // Pinyin initials in the order the reading splitter scans (zh/ch/sh before z/c/s, which is what makes the
    // two-letter initials win). toneToInitials/toneToFinals and the bopomofo converter share this ONE order.
    static constexpr std::array<const char16_t *, 21> kPinyinInitials = {
        u"b", u"p", u"m", u"f",  u"d",  u"t",  u"n", u"l", u"g", u"k", u"h",
        u"j", u"q", u"x", u"zh", u"ch", u"sh", u"r", u"z", u"c", u"s",
    };
    static constexpr size_t kInitialCount = kPinyinInitials.size();

    // Bopomofo is a spelling translation, not a final lookup on the raw tone3 surface: y/w spellings stand for
    // i/u/ü, j/q/x + u stands for ü, and the contraction/zero-initial rules interact in a fixed order. This is a
    // direct port of pypinyin 0.55's BOPOMOFO_REPLACE chain (style/bopomofo.py), the same authority K7 names.
    // The old initial/final table lookup returned raw tone3 for every y/w syllable and rendered ju/qu/xu with
    // ㄨ instead of ㄩ; keeping the ordered rewrite is what makes the whole syllable inventory agree with it.
    static void replaceAll(std::u16string &text, const std::u16string_view from, const std::u16string_view to) {
        size_t pos = 0;
        while ((pos = text.find(from.data(), pos, from.size())) != std::u16string::npos) {
            text.replace(pos, from.size(), to.data(), to.size());
            pos += to.size();
        }
    }

    static bool beginsWith(const std::u16string &text, const std::u16string_view prefix) {
        return text.size() >= prefix.size() && text.compare(0, prefix.size(), prefix.data(), prefix.size()) == 0;
    }

    static char16_t bopomofoUnit(const char16_t c) {
        switch (c) {
        case u'b':
            return u'\u3105';
        case u'p':
            return u'\u3106';
        case u'm':
            return u'\u3107';
        case u'f':
            return u'\u3108';
        case u'd':
            return u'\u3109';
        case u't':
            return u'\u310A';
        case u'n':
            return u'\u310B';
        case u'l':
            return u'\u310C';
        case u'g':
            return u'\u310D';
        case u'k':
            return u'\u310E';
        case u'h':
            return u'\u310F';
        case u'j':
            return u'\u3110';
        case u'q':
            return u'\u3111';
        case u'x':
            return u'\u3112';
        case u'Z':
            return u'\u3113';
        case u'C':
            return u'\u3114';
        case u'S':
            return u'\u3115';
        case u'r':
            return u'\u3116';
        case u'z':
            return u'\u3117';
        case u'c':
            return u'\u3118';
        case u's':
            return u'\u3119';
        case u'i':
            return u'\u3127';
        case u'u':
            return u'\u3128';
        case u'v':
            return u'\u3129';
        case u'a':
            return u'\u311A';
        case u'o':
            return u'\u311B';
        case u'e':
            return u'\u311C';
        case u'E':
            return u'\u311D';
        case u'\u00EA':
            return u'\u311D';
        case u'A':
            return u'\u311E';
        case u'I':
            return u'\u311F';
        case u'O':
            return u'\u3120';
        case u'U':
            return u'\u3121';
        case u'M':
            return u'\u3122';
        case u'N':
            return u'\u3123';
        case u'K':
            return u'\u3124';
        case u'G':
            return u'\u3125';
        case u'R':
            return u'\u3126';
        case u'2':
            return u'\u02CA';
        case u'3':
            return u'\u02C7';
        case u'4':
            return u'\u02CB';
        case u'0':
            return u'\u02D9';
        default:
            return c;
        }
    }

    static std::u16string pinyinToBopomofo(std::u16string text) {
        if (text.empty())
            return text;

        // Same ordered rewrites as pypinyin's BOPOMOFO_REPLACE. Each step is intentionally separate: e.g.
        // ong→ung must precede the y/w rules, and iu→v must precede ([iuv])n→\\1en.
        if (text.size() == 2 && text[0] == u'm' && text[1] >= u'0' && text[1] <= u'9')
            text.replace(0, 1, u"mu");
        else if (text.size() == 2 && text[0] == u'n' && text[1] >= u'0' && text[1] <= u'9')
            text[0] = u'N';
        else if (text == u"r5")
            text = u"er5";

        replaceAll(text, u"iu", u"iou");
        replaceAll(text, u"ui", u"uei");
        replaceAll(text, u"ong", u"ung");
        if (!text.empty() && text[0] == u'y') {
            if (text.size() >= 2 && text[1] == u'i')
                text.erase(0, 1);
            else
                text[0] = u'i';
        }
        if (!text.empty() && text[0] == u'w') {
            if (text.size() >= 2 && text[1] == u'u')
                text.erase(0, 1);
            else
                text[0] = u'u';
        }
        replaceAll(text, u"iu", u"v");
        if (text.size() >= 2 && (text[0] == u'j' || text[0] == u'q' || text[0] == u'x') && text[1] == u'u')
            text[1] = u'v';
        replaceAll(text, u"in", u"ien");
        replaceAll(text, u"un", u"uen");
        replaceAll(text, u"vn", u"ven");
        if (beginsWith(text, u"zhi"))
            text.replace(0, 3, u"Z");
        else if (beginsWith(text, u"zh"))
            text.replace(0, 2, u"Z");
        if (beginsWith(text, u"chi"))
            text.replace(0, 3, u"C");
        else if (beginsWith(text, u"ch"))
            text.replace(0, 2, u"C");
        if (beginsWith(text, u"shi"))
            text.replace(0, 3, u"S");
        else if (beginsWith(text, u"sh"))
            text.replace(0, 2, u"S");
        if (text.size() >= 2 && text[1] == u'i' &&
            (text[0] == u'z' || text[0] == u'c' || text[0] == u's' || text[0] == u'r'))
            text.erase(1, 1);

        replaceAll(text, u"ai", u"A");
        replaceAll(text, u"ei", u"I");
        replaceAll(text, u"ao", u"O");
        replaceAll(text, u"ou", u"U");
        replaceAll(text, u"ang", u"K");
        replaceAll(text, u"eng", u"G");
        replaceAll(text, u"an", u"M");
        replaceAll(text, u"en", u"N");
        replaceAll(text, u"er", u"R");
        replaceAll(text, u"eh", u"E");
        replaceAll(text, u"ie", u"iE");
        replaceAll(text, u"ve", u"vE");
        if (text.back() < u'0' || text.back() > u'4')
            text.push_back(u'0');
        if (text.back() == u'1')
            text.pop_back();

        for (char16_t &unit : text)
            unit = bopomofoUnit(unit);
        return text;
    }
    // Direct-indexed tone diacritic lookup.
    // Maps tone diacritic char16_t -> (base vowel, tone digit).
    // Covers U+00E0..U+01DC (253 entries). One outlier ḿ (U+1E3F) handled inline.
    struct ToneEntry {
        char16_t base;  // 0 = not a tone diacritic
        char16_t digit;
    };

    static constexpr char16_t TONE_TABLE_BASE = 0x00E0;
    static constexpr size_t TONE_TABLE_SIZE = 0x01DC - 0x00E0 + 1;  // 253

    static constexpr auto buildToneTable() {
        std::array<ToneEntry, TONE_TABLE_SIZE> t{};
        // à(E0) á(E1) è(E8) é(E9) ì(EC) í(ED) ò(F2) ó(F3) ù(F9) ú(FA)
        t[0xE0 - TONE_TABLE_BASE] = {u'a', u'4'};
        t[0xE1 - TONE_TABLE_BASE] = {u'a', u'2'};
        t[0xE8 - TONE_TABLE_BASE] = {u'e', u'4'};
        t[0xE9 - TONE_TABLE_BASE] = {u'e', u'2'};
        t[0xEC - TONE_TABLE_BASE] = {u'i', u'4'};
        t[0xED - TONE_TABLE_BASE] = {u'i', u'2'};
        t[0xF2 - TONE_TABLE_BASE] = {u'o', u'4'};
        t[0xF3 - TONE_TABLE_BASE] = {u'o', u'2'};
        t[0xF9 - TONE_TABLE_BASE] = {u'u', u'4'};
        t[0xFA - TONE_TABLE_BASE] = {u'u', u'2'};
        // ā(101) ē(113) ě(11B) ī(12B) ń(144) ň(148) ō(14D) ū(16B)
        t[0x101 - TONE_TABLE_BASE] = {u'a', u'1'};
        t[0x113 - TONE_TABLE_BASE] = {u'e', u'1'};
        t[0x11B - TONE_TABLE_BASE] = {u'e', u'3'};
        t[0x12B - TONE_TABLE_BASE] = {u'i', u'1'};
        t[0x144 - TONE_TABLE_BASE] = {u'n', u'2'};
        t[0x148 - TONE_TABLE_BASE] = {u'n', u'3'};
        t[0x14D - TONE_TABLE_BASE] = {u'o', u'1'};
        t[0x16B - TONE_TABLE_BASE] = {u'u', u'1'};
        // ǎ(1CE) ǐ(1D0) ǒ(1D2) ǔ(1D4) ǖ(1D6) ǘ(1D8) ǚ(1DA) ǜ(1DC)
        t[0x1CE - TONE_TABLE_BASE] = {u'a', u'3'};
        t[0x1D0 - TONE_TABLE_BASE] = {u'i', u'3'};
        t[0x1D2 - TONE_TABLE_BASE] = {u'o', u'3'};
        t[0x1D4 - TONE_TABLE_BASE] = {u'u', u'3'};
        t[0x1D6 - TONE_TABLE_BASE] = {u'v', u'1'};
        t[0x1D8 - TONE_TABLE_BASE] = {u'v', u'2'};
        t[0x1DA - TONE_TABLE_BASE] = {u'v', u'3'};
        t[0x1DC - TONE_TABLE_BASE] = {u'v', u'4'};
        // ǹ(1F9) is outside the table range, handled inline with ḿ(1E3F)
        return t;
    }

    static constexpr auto toneTable = buildToneTable();

    // Lookup tone diacritic -> (base, digit). Returns {0,0} if not a diacritic.
    static inline ToneEntry lookupTone(const char16_t ch) {
        // Fast path: most chars are ASCII letters, skip immediately
        if (ch < TONE_TABLE_BASE)
            return {0, 0};
        const auto idx = static_cast<size_t>(ch - TONE_TABLE_BASE);
        if (idx < TONE_TABLE_SIZE)
            return toneTable[idx];
        // Outliers beyond table range
        if (ch == 0x1F9)
            return {u'n', u'4'};  // ǹ
        if (ch == 0x1E3F)
            return {u'm', u'2'};  // ḿ
        return {0, 0};
    }

    // Unicode has no precomposed m with macron/grave, so pypinyin stores m1/m4 as m plus a combining
    // mark. Recognise the two-code-unit syllable at its base character instead of mistaking an unrelated
    // precomposed letter for it. (U+1E0F is d-with-line-below, not m.)
    static inline bool combiningNasalTone(const std::u16string &pinyin, const size_t at, char16_t &base,
                                          char16_t &digit) {
        if (at + 1 >= pinyin.size() || (pinyin[at] != u'm' && pinyin[at] != u'n'))
            return false;
        switch (pinyin[at + 1]) {
        case 0x0304:
            digit = u'1';
            break;  // combining macron
        case 0x0301:
            digit = u'2';
            break;  // combining acute
        case 0x030C:
            digit = u'3';
            break;  // combining caron
        case 0x0300:
            digit = u'4';
            break;  // combining grave
        default:
            return false;
        }
        base = pinyin[at];
        return true;
    }

    namespace detail
    {
        bool containsManToneDiacritic(const std::u16string &pinyin) {
            for (size_t i = 0; i < pinyin.size(); ++i) {
                char16_t base = 0;
                char16_t digit = 0;
                if (combiningNasalTone(pinyin, i, base, digit) || lookupTone(pinyin[i]).base != 0)
                    return true;
            }
            return false;
        }
    }  // namespace detail

    // A toneless style does not use neutral_tone_with_five (a neutral tone has no mark to write), and
    // the parameter is left unnamed to say so.
    std::u16string ManTone::toneToNormal(const std::u16string &pinyin, const bool v_to_u,
                                         bool /*neutral_tone_with_five*/) {
        std::u16string result;
        result.reserve(pinyin.size());

        for (size_t i = 0; i < pinyin.size(); ++i) {
            const char16_t ch = pinyin[i];
            char16_t base = 0;
            char16_t digit = 0;
            if (combiningNasalTone(pinyin, i, base, digit)) {
                result += base;
                ++i;
                continue;
            }
            if (isAsciiLetter(ch)) {
                result += ch;
            } else {
                const auto entry = lookupTone(ch);
                result += entry.base != 0 ? entry.base : ch;
            }
        }

        if (!v_to_u)
            std::replace(result.begin(), result.end(), u'ü', u'v');

        return result;
    }

    // A style that keeps the tone mark does not use neutral_tone_with_five (a neutral tone carries no
    // mark in the dictionary either).
    std::u16string ManTone::toneToTone(const std::u16string &pinyin, const bool v_to_u,
                                       bool /*neutral_tone_with_five*/) {
        if (v_to_u)
            return pinyin;

        std::u16string result;
        result.reserve(pinyin.size());

        for (const char16_t &ch : pinyin) {
            if (isAsciiLetter(ch)) {
                result += ch;
            } else {
                result += ch == u'ü' ? u'v' : ch;
            }
        }

        return result;
    }

    std::u16string ManTone::toneToFirstLetter(const std::u16string &pinyin, const bool v_to_u,
                                              bool neutral_tone_with_five) {
        const auto normal = toneToNormal(pinyin, v_to_u, neutral_tone_with_five);
        if (normal.empty())
            return normal;
        return std::u16string(1, normal[0]);
    }

    // The bopomofo style always uses the toned form; neither v_to_u nor neutral_tone_with_five takes part.
    // A neutral reading has no trailing tone digit after neutral_tone_with_five=false; the converter's own
    // final rule then attaches its neutral dot, exactly as pypinyin's BOPOMOFO converter does.
    std::u16string ManTone::toneToBopomofo(const std::u16string &pinyin, bool /*v_to_u*/,
                                           bool /*neutral_tone_with_five*/) {
        return pinyinToBopomofo(toneToTone3(pinyin, false, false));
    }

    // INITIALS / FINALS / FINALS_TONE3: ported from pypinyin 0.55.0 (style/_utils.py, style/_constants.py,
    // standard.py); 113 of the 115 reference syllables are byte-identical, the two exceptions being the ê
    // interjections the tables below have no entry for (no data/dialects file carries ê, so the frozen dump
    // is unaffected; the per-case evidence is tests/cpp/test_style_convert.cpp). Tables and
    // their order copied verbatim: that scan order is what makes zh/ch/sh win over z/c/s.
    // kPinyinInitials is DEFINED ABOVE, next to kInitialTable: that table is the one place the scan
    // order is written, and the array is derived from it.
    // pypinyin _INITIALS_NOT_STRICT: used only by the retry pass in splitFinals().
    static constexpr std::array<const char16_t *, 23> kPinyinInitialsLoose = {
        u"b", u"p", u"m",  u"f",  u"d",  u"t", u"n", u"l", u"g", u"k", u"h", u"j",
        u"q", u"x", u"zh", u"ch", u"sh", u"r", u"z", u"c", u"s", u"y", u"w",
    };
    // pypinyin _FINALS (37 entries, in file order).
    static const char16_t *const kPinyinFinals[] = {
        u"i",  u"u",   u"ü",    u"a",    u"ia",  u"ua",  u"o",    u"uo",  u"e",    u"ie",  u"üe", u"ai", u"uai",
        u"ei", u"uei", u"ao",   u"iao",  u"ou",  u"iou", u"an",   u"ian", u"uan",  u"üan", u"en", u"in", u"uen",
        u"ün", u"ang", u"iang", u"uang", u"eng", u"ing", u"ueng", u"ong", u"iong", u"er",  u"ê",
    };

    static inline size_t u16len(const char16_t *s) { return std::char_traits<char16_t>::length(s); }

    static inline bool startsWith(const std::u16string &s, const char16_t *prefix) {
        const size_t len = u16len(prefix);
        return s.size() >= len && s.compare(0, len, prefix, len) == 0;
    }

    // pypinyin _utils.get_initials(): the first table entry that prefixes the reading.
    template <size_t N>
    static std::u16string matchInitial(const std::u16string &reading, const std::array<const char16_t *, N> &table) {
        for (const char16_t *candidate : table)
            if (startsWith(reading, candidate))
                return candidate;
        return {};
    }

    static bool isKnownFinal(const std::u16string &finals) {
        for (const char16_t *candidate : kPinyinFinals)
            if (finals == candidate)
                return true;
        return false;
    }

    // "iu" -> "iou" and friends. pypinyin standard.convert_iou/uei/uen() use the regexes
    // ^([a-z]+)iu$ / ([a-z]+)ui$ / ([a-z]+)un$, i.e. a non-empty ASCII-letter prefix.
    static void restoreContraction(std::u16string &pinyin, const char16_t *suffix, const char16_t *replacement) {
        const size_t len = u16len(suffix);
        if (pinyin.size() <= len || pinyin.compare(pinyin.size() - len, len, suffix, len) != 0)
            return;
        for (size_t i = 0; i + len < pinyin.size(); ++i)
            if (!isAsciiLetter(pinyin[i]))
                return;
        pinyin.replace(pinyin.size() - len, len, replacement, u16len(replacement));
    }

    // pypinyin standard.convert_finals(): restore the canonical final before splitting it off.
    static std::u16string canonicalFinals(const std::u16string &toneless) {
        std::u16string converted = toneless;
        if (!converted.empty() && (converted[0] == u'y' || converted[0] == u'w')) {
            const std::u16string rest = converted.substr(1);
            const char16_t first = rest.empty() ? char16_t{0} : rest[0];
            if (converted[0] == u'y') {
                if (first == u'u' || first == u'ü')  // yu -> ü, yue -> üe, yuan -> üan, yun -> ün
                    converted = u"ü" + rest.substr(1);
                else if (first == u'i')  // yi -> i, yin -> in, ying -> ing
                    converted = rest;
                else  // ya -> ia, you -> iou, yang -> iang
                    converted = u"i" + rest;
            } else {
                if (first == u'u')  // wu -> u
                    converted = rest;
                else  // wa -> ua, wen -> uen, weng -> ueng
                    converted = u"u" + rest;
            }
            // pypinyin keeps the input when the rewrite is not a legal final ("yo" -> "yo").
            if (!isKnownFinal(converted))
                converted = toneless;
        }

        // ü after j/q/x: ju -> jü (pypinyin standard.convert_uv()).
        if (converted.size() >= 2 && (converted[0] == u'j' || converted[0] == u'q' || converted[0] == u'x') &&
            converted[1] == u'u')
            converted[1] = u'ü';

        restoreContraction(converted, u"iu", u"iou");
        restoreContraction(converted, u"ui", u"uei");
        restoreContraction(converted, u"un", u"uen");
        return converted;
    }

    // pypinyin _utils.get_finals(reading, strict=True) on a toneless, ü-spelled reading.
    static std::u16string splitFinals(const std::u16string &toneless) {
        const std::u16string converted = canonicalFinals(toneless);
        const std::u16string initial = matchInitial(converted, kPinyinInitials);
        std::u16string finals = converted.substr(initial.size());
        if (isKnownFinal(finals))
            return finals;
        // Retry with y/w counted as initials; this is what maps "yo" to "o".
        const std::u16string loose = matchInitial(converted, kPinyinInitialsLoose);
        finals = converted.substr(loose.size());
        return isKnownFinal(finals) ? finals : std::u16string();
    }

    std::u16string ManTone::toneToInitials(const std::u16string &pinyin, bool, bool) {
        // pypinyin runs this scan on the reading as given (not tone-stripped): an accented
        // letter such as ń (U+0144) therefore never matches the ASCII "n" -- reproduced here.
        return matchInitial(pinyin, kPinyinInitials);
    }

    std::u16string ManTone::toneToFinals(const std::u16string &pinyin, const bool v_to_u, bool) {
        std::u16string toneless;
        toneless.reserve(pinyin.size());
        for (size_t i = 0; i < pinyin.size(); ++i) {
            const char16_t ch = pinyin[i];
            char16_t base = 0;
            char16_t digit = 0;
            if (combiningNasalTone(pinyin, i, base, digit)) {
                toneless += base;
                ++i;
                continue;
            }
            const auto entry = lookupTone(ch);
            toneless += entry.base != 0 ? entry.base : ch;
        }
        // pypinyin: replace_symbol_to_no_symbol(pinyin).replace('v', 'ü')
        std::replace(toneless.begin(), toneless.end(), u'v', u'ü');

        std::u16string finals = splitFinals(toneless);
        if (finals.empty())
            return finals;
        if (!v_to_u)
            std::replace(finals.begin(), finals.end(), u'ü', u'v');
        return finals;
    }

    std::u16string ManTone::toneToFinals3(const std::u16string &pinyin, const bool v_to_u,
                                          const bool neutral_tone_with_five) {
        std::u16string finals = toneToFinals(pinyin, v_to_u, neutral_tone_with_five);
        if (finals.empty())
            return finals;

        char16_t digit = 0;
        for (size_t i = 0; i < pinyin.size(); ++i) {
            const char16_t ch = pinyin[i];
            char16_t base = 0;
            char16_t combinedDigit = 0;
            if (combiningNasalTone(pinyin, i, base, combinedDigit)) {
                digit = combinedDigit;
                break;
            }
            const auto entry = lookupTone(ch);
            if (entry.base != 0) {
                digit = entry.digit;
                break;
            }
        }
        if (digit == 0) {
            if (!neutral_tone_with_five)
                return finals;
            digit = u'5';
        }
        finals += digit;
        return finals;
    }

    std::u16string ManTone::toneToTone2(const std::u16string &pinyin, const bool v_to_u,
                                        const bool neutral_tone_with_five) {
        // Move a raw tone3 suffix after its vowel first (hao3 -> ha3o), while leaving already-TONE2 and
        // numeric spellings alone. Stored tone-marked readings pass through this unchanged.
        const std::u16string prepared = tone2DigitsAfterVowel(pinyin);
        std::u16string result;
        // No reserve(): a 3-5 character reading fits the string's small buffer (7 char16_t on
        // libstdc++, 8 on MSVC), so reserving was a no-op call on every conversion. Omitting a
        // reserve can only ever cost a reallocation, never change the result.
        // A neutral reading has no marked vowel at all. pypinyin's TONE2 with neutral_tone_with_five
        // writes its 5 after the main vowel (men -> me5n, shang -> sha5ng, hng -> hn5g), not at the end.
        // The old branch that tried to recognise a literal '5' from lookupTone was unreachable because
        // that table only holds tones 1..4, so the option silently did nothing for TONE2.
        bool hasExplicitTone = false;

        for (size_t i = 0; i < prepared.size(); ++i) {
            const char16_t ch = prepared[i];
            char16_t base = 0;
            char16_t nasalDigit = 0;
            if (combiningNasalTone(prepared, i, base, nasalDigit)) {
                result += base;
                result += nasalDigit;
                hasExplicitTone = true;
                ++i;
                continue;
            }
            if (isAsciiLetter(ch)) {
                result += ch;
            } else {
                const auto entry = lookupTone(ch);
                if (entry.base != 0) {
                    result += entry.base;
                    result += entry.digit;
                    hasExplicitTone = true;
                } else {
                    if (!v_to_u && ch == u'ü') {
                        result += u'v';
                        continue;
                    }
                    result += ch;
                    // Any ASCII decimal digit is already a tone marker; never append another 5 after it.
                    if (ch >= u'0' && ch <= u'9')
                        hasExplicitTone = true;
                }
            }
        }
        if (!hasExplicitTone && neutral_tone_with_five)
            return placeNeutralTone2Five(result);
        return result;
    }


    std::u16string ManTone::toneToTone3(const std::u16string &pinyin, const bool v_to_u,
                                        const bool neutral_tone_with_five) {
        if (pinyin.empty())
            return {};
        std::u16string result;
        // No reserve(): a 3-5 character reading fits the string's small buffer (7 char16_t on
        // libstdc++, 8 on MSVC), so reserving was a no-op call on every conversion. Omitting a
        // reserve can only ever cost a reallocation, never change the result.

        char16_t toneNumber = u'5';

        for (size_t i = 0; i < pinyin.size(); ++i) {
            const char16_t ch = pinyin[i];
            char16_t base = 0;
            char16_t nasalDigit = 0;
            if (combiningNasalTone(pinyin, i, base, nasalDigit)) {
                result += base;
                toneNumber = nasalDigit;
                ++i;
                continue;
            }
            if (isAsciiLetter(ch)) {
                result += ch;
            } else {
                const auto entry = lookupTone(ch);
                if (entry.base != 0) {
                    result += entry.base;
                    toneNumber = entry.digit;
                } else {
                    if (!v_to_u && ch == u'ü') {
                        result += u'v';
                        continue;
                    }
                    result += ch;
                }
            }
        }

        result += toneNumber;

        if (!neutral_tone_with_five && toneNumber == u'5')
            result.pop_back();
        return result;
    }

    // External readings are tone3 ("zhi4"); everything the engine stores and converts is
    // tone-marked ("zhì"), which is what tone3ToTone produces.
    //
    // This used to be hard-coded and shared by both dialects (EngineImpl passed tone3ToTone directly),
    // so a Cantonese user dictionary was rewritten by the Mandarin rules:
    // `jyut6` -> `jyu6t6` and `gwong2` -> `gwóng` (measured). The fix registers the hook per dialect
    // into ToneConverter::m_normalize -- Cantonese overrides nothing and so is the identity map.
    std::u16string ManTone::normalizeReading(const std::u16string &pinyin) { return tone3ToTone(pinyin); }
}  // namespace cpp_pinyin::v2
