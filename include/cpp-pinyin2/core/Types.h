#pragma once

#include <functional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include <cpp-pinyin2/core/PinyinGlobal.h>
#include <cpp-pinyin2/core/Syllable.h>

namespace cpp_pinyin::v2
{
    /// Style numbering is this library's single authority (ManTone/CanTone alias these enums and the C ABI
    /// carries the same numbers). These are not pypinyin's Style values.
    enum class MandarinStyle {
        NORMAL = 0,  // 中国 -> "zhong guo"
        TONE = 1,  // "zhōng guó" (Mandarin default)
        TONE2 = 2,  // tone number after the final's vowel: "zho1ng guo2"
        FIRST_LETTER = 3,  // "z g"
        BOPOMOFO = 4,  // "ㄓㄨㄥ ㄍㄨㄛˊ"
        INITIALS = 5,  // initial only; y/w/yu are not initials, so a zero-initial syllable yields ""
        FINALS = 6,  // canonical final (yi->i, you->iou, yu->v, gui->uei, zhi->i); ü written as v unless vToU
        FINALS_TONE3 = 7,  // final plus trailing tone number; neutral 5 follows markNeutralAs5
        TONE3 = 8  // tone number after the whole syllable: "zhong1 guo2"
    };

    enum class CantoneseStyle {
        NORMAL = 0,  // "zung gwok"
        FIRST_LETTER = 3,  // "z g"
        TONE3 = 8  // "zung1 gwok3"
    };

    /// One declared style of a dialect. Styles share one sparse number domain [0, ToneConverter::MAX_STYLE);
    /// Mandarin declares all nine, Cantonese only 0, 3 and 8.
    struct CPP_PINYIN2_EXPORT StyleDecl {
        /// Canonical lower-case name with hyphens: "tone2", "first-letter", "finals-tone3".
        std::string name;
        /// Value carried by EngineConfig::style; must index ToneConverter::m_converts.
        int alias = 0;
        /// The dialect's default style.
        bool isDefault = false;
    };

    /// Find a style by name in a dialect's table, or nullptr when this dialect does not declare it.
    [[nodiscard]] inline const StyleDecl *findStyle(const std::vector<StyleDecl> &styles,
                                                    std::string_view name) noexcept {
        for (const StyleDecl &decl : styles)
            if (decl.name == name)
                return &decl;
        return nullptr;
    }

    /// Alias of the entry marked isDefault, or -1 when none is marked. The single authority for the default;
    /// cppp2_style_list publishes the same flag. resolveStyle turns -1 into the fallback before use.
    [[nodiscard]] inline int defaultStyleOf(const std::vector<StyleDecl> &styles) noexcept {
        for (const StyleDecl &decl : styles)
            if (decl.isDefault)
                return decl.alias;
        return -1;
    }

    /// A style as a caller writes it: a dialect number, a dialect enum member, or -1 ("dialect default").
    struct CPP_PINYIN2_EXPORT Style {
        int alias = -1;

        Style() = default;
        // NOLINTNEXTLINE(google-explicit-constructor): implicit so enum spellings remain assignable.
        Style(int value) noexcept : alias(value) {}
        Style(MandarinStyle value) noexcept : alias(static_cast<int>(value)) {}
        Style(CantoneseStyle value) noexcept : alias(static_cast<int>(value)) {}

        operator int() const noexcept { return alias; }
    };

    /// Resolve the ONE sentinel "no style requested" (-1) to the dialect's default, or 0 when it declares
    /// no styles. Every other value is returned unchanged: other negative numbers are not aliases for the
    /// default, and ToneConverter::convert passes them (like positive undeclared styles) through untouched.
    [[nodiscard]] inline int resolveStyle(const Style &asked, int dialectDefault) noexcept {
        if (asked.alias != -1)
            return asked.alias;
        return dialectDefault >= 0 ? dialectDefault : 0;
    }

    enum class ErrorHandling { Default = 0, Drop = 1 };

    /// Failure classification, frozen at 0..5 (new codes append only); shared by Outcome and Segment.
    enum class Code {
        Ok = 0,
        InvalidArgument = 1,  // bad argument or malformed syllable; also a failed query span
        NotReady = 2,  // unresolved dialect or moved-from/unusable engine
        Load = 3,  // dictionary missing, unreadable or refused by the loader
        Internal = 4,  // unexpected failure, including an exception translated at the boundary
        DictIncompatible = 5  // dictionary manifest requires a newer library (missing min_library = no requirement)
    };

    /// Static wording for every Code value (single authority; bindings print it instead of inventing text).
    [[nodiscard]] CPP_PINYIN2_EXPORT const char *codeText(Code code) noexcept;

    /// Error kind plus a human-readable occurrence detail. Branch on code; detail may be empty.
    struct CPP_PINYIN2_EXPORT Error {
        Code code = Code::Ok;
        std::string detail;
    };

    /// Thrown by value accessors on failure; derives from std::runtime_error with what() = detail.
    class CPP_PINYIN2_EXPORT ErrorException : public std::runtime_error {
    public:
        explicit ErrorException(Error error);

        [[nodiscard]] const Error &error() const noexcept;

    private:
        Error m_error;
    };

    /// Either a T or an Error, never both. Check has_value()/operator bool first.
    /// value() on an error throws ErrorException; error() on success throws std::bad_variant_access
    /// (asking the wrong question is a caller bug, not a Code). Move-only T yields a move-only Outcome;
    /// value() on an rvalue moves out.
    template <class T>
    class Outcome {
        static_assert(!std::is_same<T, Error>::value,
                      "Outcome<Error> is ambiguous by construction; wrap it or use Outcome<void>");

    public:
        Outcome(T value) : m_value(std::move(value)) {}
        Outcome(Error error) : m_value(std::move(error)) {}

        [[nodiscard]] bool has_value() const noexcept { return std::holds_alternative<T>(m_value); }
        [[nodiscard]] explicit operator bool() const noexcept { return has_value(); }

        [[nodiscard]] const T &value() const & { return asValue(); }
        [[nodiscard]] T &&value() && {
            if (!has_value())
                throw ErrorException(std::get<Error>(m_value));
            return std::get<T>(std::move(m_value));
        }
        [[nodiscard]] T &value() & { return asValue(); }

        [[nodiscard]] const Error &error() const & { return std::get<Error>(m_value); }
        [[nodiscard]] Error &error() & { return std::get<Error>(m_value); }

        /// Same throw as value(); the name makes the possible throw visible at the call site.
        [[nodiscard]] const T &value_or_throw() const & { return asValue(); }
        [[nodiscard]] T &value_or_throw() & { return asValue(); }
        [[nodiscard]] T &&value_or_throw() && {
            if (!has_value())
                throw ErrorException(std::get<Error>(m_value));
            return std::get<T>(std::move(m_value));
        }

    private:
        T &asValue() {
            if (!has_value())
                throw ErrorException(std::get<Error>(m_value));
            return std::get<T>(m_value);
        }

        const T &asValue() const {
            if (!has_value())
                throw ErrorException(std::get<Error>(m_value));
            return std::get<T>(m_value);
        }

        std::variant<T, Error> m_value;
    };

    /// Outcome<void>: success carries no value. There is deliberately no value(); consume it with
    /// value_or_throw() (a no-op on success, ErrorException on failure). error() on success returns a default
    /// Error (Code::Ok) because there is no alternative to confuse.
    template <>
    class Outcome<void> {
    public:
        Outcome() noexcept = default;
        Outcome(Error error) : m_error(std::move(error)), m_ok(false) {}

        [[nodiscard]] bool has_value() const noexcept { return m_ok; }
        [[nodiscard]] explicit operator bool() const noexcept { return m_ok; }

        [[nodiscard]] const Error &error() const & { return m_error; }
        [[nodiscard]] Error &error() & { return m_error; }

        void value_or_throw() const {
            if (!m_ok)
                throw ErrorException(m_error);
        }

    private:
        Error m_error{};
        bool m_ok = true;
    };

    /// One input span and what the engine read for it. candidates stays an array of rendered strings:
    /// seven readings have an (initial, fin) projection that cannot be rebuilt (see Syllable.h); changing that
    /// would change both frozen output bytes and the C ABI layout.
    struct CPP_PINYIN2_EXPORT Segment {
        /// Input fragment (UTF-8); a run of ASCII letters/digits may be one fragment.
        std::string text;
        /// Structured reading selected for this fragment when includeReading is true. With it off the field is
        /// default-constructed except that Mandarin tone sandhi may write tone unconditionally; rendered still
        /// carries the spelling and failure_kind, not this field, classifies the row.
        Syllable reading;
        /// All readings of this fragment in word-table order, de-duplicated on the converted string (first
        /// wins) and rendered in cfg.style. Empty when includeCandidates is false, except failed rows hold
        /// {text}.
        std::vector<std::string> candidates;
        /// Code::Ok means the fragment has a reading; a failed row carries InvalidArgument.
        Code failure_kind = Code::Ok;
        /// The single rendered string for this row; equals text when the row failed.
        std::string rendered;
    };

    /// Rows of one query in input order. Indexing follows std::vector: operator[] unchecked, at() checks.
    class CPP_PINYIN2_EXPORT Result {
    public:
        using value_type = Segment;
        using const_iterator = std::vector<Segment>::const_iterator;

        Result() = default;
        explicit Result(std::vector<Segment> syllables);

        [[nodiscard]] bool empty() const noexcept;
        [[nodiscard]] size_t size() const noexcept;
        const Segment &operator[](size_t i) const noexcept;
        const Segment &at(size_t i) const;
        /// Mutable access for post-processing such as applyMandarinToneSandhi rewriting rendered.
        Segment &operator[](size_t i) noexcept;
        Segment &at(size_t i);

        [[nodiscard]] const_iterator begin() const noexcept;
        [[nodiscard]] const_iterator end() const noexcept;
        [[nodiscard]] const_iterator cbegin() const noexcept;
        [[nodiscard]] const_iterator cend() const noexcept;

        [[nodiscard]] std::string join(std::string_view delimiter = " ") const;
        [[nodiscard]] std::vector<std::string> toVector() const;

    private:
        std::vector<Segment> m_syllables;
    };

    /// One configuration for every dialect. style defaults to -1 ("dialect default"), resolved by resolveStyle.
    /// includeReading is independent of style and defaults to false (avoid paying per row unless requested).
    struct CPP_PINYIN2_EXPORT EngineConfig {
        Style style;
        ErrorHandling onError = ErrorHandling::Default;
        bool includeCandidates = true;
        bool includeReading = false;
        /// Ignored where Dialect::supportsVToU is false.
        bool vToU = false;
        /// Ignored where Dialect::supportsNeutralTone5 is false.
        bool markNeutralAs5 = false;
    };

    /// Called only for a character with several readings where phrase resolution did not settle the reading.
    /// Return the reading to use (non-empty) or "" to keep the engine's choice. Arguments: the original
    /// user text, the original UTF-8 BYTE offset of the token (not an index into the hanzi sequence), the
    /// original hanzi token, and its candidates in dialect order. All views live only for the call. The callback
    /// runs on the calling thread without serialisation (see Engine::setDisambiguationCallback). A distinct type,
    /// not a std::function alias, so generations cannot be mixed by type identity.
    class DisambiguationCallback {
    public:
        using Body = std::function<std::string(std::string_view text, size_t position, std::string_view hanzi,
                                               const std::vector<std::string> &candidates)>;

        DisambiguationCallback() = default;

        /// Any callable matching Body, except DisambiguationCallback itself (so copy/move still win).
        template <class Callable,
                  class = std::enable_if_t<!std::is_same_v<std::decay_t<Callable>, DisambiguationCallback> &&
                                           std::is_invocable_r_v<std::string, Callable &, std::string_view, size_t,
                                                                 std::string_view, const std::vector<std::string> &>>>
        DisambiguationCallback(Callable &&body) : m_body(std::forward<Callable>(body)) {}

        /// False when default-constructed; the engine then skips callbacks entirely.
        [[nodiscard]] explicit operator bool() const noexcept { return static_cast<bool>(m_body); }

        std::string operator()(std::string_view text, size_t position, std::string_view hanzi,
                               const std::vector<std::string> &candidates) const {
            return m_body(text, position, hanzi, candidates);
        }

    private:
        Body m_body;
    };
}  // namespace cpp_pinyin::v2
