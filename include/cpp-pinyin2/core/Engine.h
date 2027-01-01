#pragma once

#include <cpp-pinyin2/core/PinyinGlobal.h>
#include <cpp-pinyin2/core/Types.h>
#include <cpp-pinyin2/ext/Dialect.h>

#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace cpp_pinyin::v2
{
    class Registry;
    class Engine;

    namespace detail
    {
        /// Internal bridge for the C renderer: returns the enum value of EngineImpl::notation().
        int toneNotationForC(const Engine &engine) noexcept;
    }  // namespace detail

    /// Dialect-agnostic query facade. The dictionary root is a constructor argument with no setter, so engines
    /// with different roots or dialects coexist without interference.
    ///
    /// THREADS: after construction, concurrent read-only calls (query/readings/toSimplified/isPolyphonic) are
    /// safe on one instance. loadUserDict, loadTraditionalDict and setDisambiguationCallback mutate state and
    /// must not overlap a read on another thread (that data race can corrupt the heap).
    ///
    /// FAILURE: open returns an Outcome explaining construction failures. Constructors cannot, so an engine
    /// built from an unusable description reports only through its accessors: query/readings/toSimplified/load*
    /// return Code::NotReady, isPolyphonic returns false and dialect() has an empty id.
    class CPP_PINYIN2_EXPORT Engine {
    public:
        /// Resolve dialectId through the caller's registry (there is no global one) and load dictRoot/subdir,
        /// where subdir is the dialect's dictSubDir (its id when empty). An unknown id is Code::NotReady with
        /// detail "unknown dialect: <id>" and is never substituted; a failed dictionary is Code::Load with the
        /// failing files named in detail.
        [[nodiscard]] static Outcome<Engine> open(const Registry &registry, const std::filesystem::path &dictRoot,
                                                  std::string_view dialectId);

        /// Use the description as given, without consulting a registry (for unregistered dialects or immunity
        /// to later registrations under the same id).
        Engine(const Dialect &dialect, const std::filesystem::path &dictDir);
        Engine(const Dialect &dialect, const std::filesystem::path &dictDir, std::filesystem::path subdir);

        ~Engine();

        Engine(const Engine &) = delete;
        Engine &operator=(const Engine &) = delete;
        Engine(Engine &&) noexcept;
        Engine &operator=(Engine &&) noexcept;

        /// The description this engine was built from; empty-id when construction failed or after a move.
        [[nodiscard]] const Dialect &dialect() const;

        /// Rows for text (or an error when a not-ready/moved-from engine cannot answer: Code::NotReady, never
        /// an empty successful result). Failures of a running engine stay in Segment::failure_kind.
        /// The vector overload takes characters already split: each element must be exactly one character.
        /// query("x") is text; query(std::vector<std::string>{"x"}) is a character list.
        [[nodiscard]] Outcome<Result> query(std::string_view text, const EngineConfig &cfg = {}) const;
        [[nodiscard]] Outcome<Result> query(const std::vector<std::string> &chars, const EngineConfig &cfg = {}) const;
        [[nodiscard]] Outcome<std::vector<std::string>> readings(std::string_view hanzi,
                                                                 const EngineConfig &cfg = {}) const;

        /// Traditional -> simplified, first code point only. A moved-from or unusable engine returns
        /// Code::NotReady (the C face's CPPP2_ERR_NOT_READY).
        [[nodiscard]] Outcome<std::string> toSimplified(std::string_view hanzi) const;
        /// Whether the FIRST character of hanzi is marked as a possible phrase start by the dialect's lookup
        /// gate (the built-in phrase map bit OR a phrase-key start from the user layer). This is the same
        /// permissive gate the query window uses, not an exact "opens a phrase" test and not a reading count:
        /// a single-reading character marked as a phrase start answers true, a mark can exist without a real
        /// phrase, and characters that occur only later in phrases are not marked. The character is tested as
        /// given (no traditional-to-simplified mapping here). A moved-from engine returns false.
        [[nodiscard]] bool isPolyphonic(std::string_view hanzi) const;

        /// Replace (clear=true) or merge a user dictionary over the built-in tables. Returns Code::NotReady for
        /// a moved-from/unusable engine or Code::Load when the table is refused; a failed load leaves the
        /// previous layer intact. Outcome carries the library's detail.
        [[nodiscard]] Outcome<void> loadUserDict(const std::filesystem::path &path, bool clear = true);
        /// Same contract for the traditional/simplified table.
        [[nodiscard]] Outcome<void> loadTraditionalDict(const std::filesystem::path &path, bool clear = true);
        /// Install a disambiguation callback (see core/Types.h). It runs on the calling thread and invocations
        /// are NOT serialised across concurrent queries, so a shared callback must be thread-safe and capture
        /// no mutable state shared by those queries. Passing an empty function removes the callback. Mutates
        /// engine state: see THREADS above.
        void setDisambiguationCallback(DisambiguationCallback callback);

    private:
        friend int detail::toneNotationForC(const Engine &) noexcept;

        /// Shared by open and the description constructors; dialect is null when the id did not resolve.
        Engine(std::string_view dialectId, std::shared_ptr<const Dialect> dialect, const std::filesystem::path &dictDir,
               std::filesystem::path subdir);

        [[nodiscard]] bool usable() const noexcept;
        [[nodiscard]] const std::string &reason() const;
        class Impl;
        std::unique_ptr<Impl> impl_;
        /// Why construction failed; empty whenever impl_ is set.
        std::string m_error;
        /// Classification used by open when construction failed. Load, unless the dictionary manifest requires
        /// a newer library (then DictIncompatible). Description constructors expose this only via usable().
        Code m_errorCode = Code::Load;
    };

    /// Install-time dictionary root derived from the loaded module's location (never an environment override or
    /// host-executable guess; empty for static builds without an anchor). Cached after the first call; returns a
    /// copy. The C entry cppp2_dict_dir_candidate returns a pointer into the same cache.
    [[nodiscard]] CPP_PINYIN2_EXPORT std::string dictDirCandidate();

}  // namespace cpp_pinyin::v2
