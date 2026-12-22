#pragma once

#include <array>

#include <cpp-pinyin2/core/PinyinGlobal.h>
#include <string>

namespace cpp_pinyin::v2
{
    /// Per-dialect reading converter. A dialect fills the converter slots it supports; an unset slot or an
    /// out-of-range style returns the input unchanged (never empty, never throwing). Shell layers separately
    /// reject explicit styles a dialect does not declare.
    class CPP_PINYIN2_EXPORT ToneConverter {
    public:
        using ConvertFunc = std::u16string(const std::u16string &pinyin, bool v_to_u, bool neutral_tone_with_five);

        /// Normalize an external table reading into this dialect's internal form. A function pointer, not a
        /// virtual: the engine stores a sliced value copy of the converter, so a virtual would fall back to
        /// the base implementation instead of the dialect's. The base hook is the identity map.
        using NormalizeFunc = std::u16string(const std::u16string &pinyin);

        static constexpr int MAX_STYLE = 9;  // styles 0..8

        ToneConverter() : m_normalize(&identityNormalize) { m_converts.fill(nullptr); }
        virtual ~ToneConverter() {}

        /// Convert one internal-form reading to style; unsupported styles and values outside [0, MAX_STYLE)
        /// pass through unchanged.
        std::u16string convert(std::u16string str, int style, bool v_to_u = false,
                               bool neutral_tone_with_five = false) const;

        /// Normalize one external reading (base implementation: identity).
        [[nodiscard]] std::u16string normalizeReading(const std::u16string &pinyin) const {
            return m_normalize(pinyin);
        }

    protected:
        std::array<ConvertFunc *, MAX_STYLE> m_converts;
        NormalizeFunc *m_normalize;

    private:
        static std::u16string identityNormalize(const std::u16string &pinyin) { return pinyin; }
    };
}  // namespace cpp_pinyin::v2
