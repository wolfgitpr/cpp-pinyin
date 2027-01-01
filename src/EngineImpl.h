#pragma once

#include "dict/PhraseIndex.h"
#include "dict/PhraseLayers.h"

#include <algorithm>
#include <array>
#include <bitset>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <cpp-pinyin2/core/ToneConverter.h>
#include <cpp-pinyin2/core/Types.h>
#include <cpp-pinyin2/core/U16Str.h>

#include "dict/DictUtil.h"
#include "toneUtil/ReadingCodec.h"

namespace cpp_pinyin::v2
{
    class EngineImpl {
    public:
        /// toneConverter is copied into the engine (sliced to ToneConverter, so hooks are function pointers).
        /// It must be supplied at construction because dictionaries are loaded there.
        EngineImpl(std::filesystem::path dictDir, ToneConverter toneConverter);
        ~EngineImpl();

        EngineImpl(const EngineImpl &) = delete;
        EngineImpl &operator=(const EngineImpl &) = delete;
        EngineImpl(EngineImpl &&) noexcept = default;
        EngineImpl &operator=(EngineImpl &&) noexcept = default;

        bool isReady() const noexcept;
        /// Resolved table-reading codec used by PreparedReading/structured results. The C renderer asks the
        /// engine instead of re-deriving it from the converter type (which misclassified identity plugins).
        [[nodiscard]] detail::ToneNotation notation() const noexcept { return m_notation; }

        /// Empty when ready; otherwise names the failing dictionary path or reason.
        [[nodiscard]] const std::string &lastError() const noexcept { return m_lastError; }

        // ---- Core query with raw UTF-8 string ----
        std::vector<Segment> query(std::string_view text, int style, ErrorHandling onError, bool includeCandidates,
                                   bool includeReading, bool v_to_u, bool neutralTone5) const;

        // ---- Core query with pre-segmented strings ----
        std::vector<Segment> query(const std::vector<std::string> &chars, int style, ErrorHandling onError,
                                   bool includeCandidates, bool includeReading, bool v_to_u, bool neutralTone5) const;

        // ---- Single character helpers ----
        Outcome<std::vector<std::string>> readings(std::string_view hanzi, int style, bool v_to_u,
                                                   bool neutralTone5) const;

        /// `Code::NotReady` (this impl is not ready) on failure -- the facade adds the moved-from case.
        Outcome<std::string> toSimplified(std::string_view hanzi) const;
        bool isPolyphonic(std::string_view hanzi) const;

        // ---- Customization ----
        void setDisambiguationCallback(DisambiguationCallback callback);
        bool loadUserDict(const std::filesystem::path &path, bool clear = true);
        bool loadTraditionalDict(const std::filesystem::path &path, bool clear = true);

    private:
        // ---- Dictionary data ----
        detail::PhraseLayers m_phrases;

        std::array<char16_t, CHAR16_TABLE_SIZE> m_transTable{};
        std::array<uint16_t, CHAR16_TABLE_SIZE> m_wordIndex{};
        std::vector<std::vector<std::u16string>> m_wordValues;
        /// Prepared structures parallel to m_wordValues, built once by prepareWordReadings().
        std::vector<const detail::PreparedReading *> m_wordPreparedCells;
        std::vector<const detail::PreparedReading *const *> m_wordBucketCells;

        /// Prepared structures parallel to m_phrases.values. replacePhrases() swaps them for a committed
        /// runtime reload; rebuildPhraseIndex() builds them during init(). The hash-index fallback still
        /// prepares every phrase reading even though these indexed cell arrays stay empty.
        std::vector<const detail::PreparedReading *> m_phrasePreparedCells;
        std::vector<const detail::PreparedReading *const *> m_phraseBucketCells;

        std::filesystem::path m_dictDir;
        ToneConverter m_toneConverter;
        /// Table notation. toneConverter's normalization probe is the starting answer; init() may refine an
        /// identity-normalized dialect to toneMarked when its loaded word table actually contains tone
        /// diacritics. Resolved once before any reading is prepared; the C renderer reads this same value.
        detail::ToneNotation m_notation = detail::ToneNotation::toneMarked;
        /// Distinct readings' prepared structures, built at load; only consulted when structured readings are
        /// requested. The query hot path renders stored spellings directly (see applyTone).
        detail::ReadingTable m_readings{detail::ToneNotation::toneMarked};
        bool m_ready = false;
        /// Why the last load failed; empty when ready.
        std::string m_lastError;

        DisambiguationCallback m_disambiguationCallback;

        // ---- Internal helpers ----
        bool init();

        /// Loads into the USER layer only, then re-merges both layers.
        bool loadUserDictLayer(const std::filesystem::path &path, bool clear);

        /// Builds and commits every derived phrase structure for a completed candidate. All throwing work
        /// happens before the first observable phrase member changes; only the append-only m_readings cache
        /// may grow first (extra entries are harmless). The visible commit itself is noexcept. Load-path only.
        void replacePhrases(detail::PhraseLayers &candidate);

        /// Rebuilds the derived phrase index from m_phrases.merged and verifies reachability. init() only.
        void rebuildPhraseIndex();

        /// Exact phrase lookup through the direct index: the length bit rejects
        /// (first character, length) pairs the dictionary never contains, the second-character
        /// bitmap rejects the pairs it does contain but with a different second character, and
        /// only then is the bucket scanned key by key. Returns nullptr when the phrase is absent.
        [[nodiscard]] const std::vector<std::u16string> *
        findPhrase(uint64_t key, const char16_t *phrase, size_t len,
                   const detail::PreparedReading *const **cells = nullptr) const {
            const detail::PhraseGate &gate = m_phrases.gates[static_cast<uint16_t>(phrase[0])];
            if ((gate.desc & (1u << (len - 2))) == 0)
                return nullptr;
            if ((gate.secondBits & (1ull << (phrase[1] & 63))) == 0)
                return nullptr;
            const uint32_t begin = gate.desc >> 16;
            const uint32_t count = (gate.desc >> 8) & 0xFFu;
            for (uint32_t i = begin; i < begin + count; ++i) {
                if (m_phrases.keys[i] == key) {
                    // Optional out-parameter: prepared cells for this bucket, parallel to its values.
                    if (cells != nullptr)
                        *cells = m_phraseBucketCells[i];
                    return m_phrases.values[i];
                }
            }
            return nullptr;
        }

        [[nodiscard]] const std::vector<std::u16string> *wordLookup(char16_t ch) const {
            const uint16_t idx = m_wordIndex[static_cast<uint16_t>(ch)];
            return idx != 0 ? &m_wordValues[idx] : nullptr;
        }

        /// Prepared structure of the first reading of ch, or nullptr if the bucket is empty.
        [[nodiscard]] const detail::PreparedReading *wordPreparedLookup(char16_t ch) const {
            const uint16_t idx = m_wordIndex[static_cast<uint16_t>(ch)];
            const auto *cells = idx != 0 ? m_wordBucketCells[idx] : nullptr;
            return cells != nullptr ? cells[0] : nullptr;
        }

        /// Attach a prepared reading when present; otherwise the row keeps a default Syllable.
        static void attachReading(Segment &row, const detail::PreparedReading *prepared) {
            if (prepared != nullptr)
                row.reading = prepared->data;
        }

        /// With includeReading false, skip both lookup and copy.
        void attachWordReading(Segment &row, char16_t ch, bool includeReading) const {
            if (!includeReading)
                return;
            attachReading(row, wordPreparedLookup(ch));
        }

        [[nodiscard]] bool hasPolyphonic(char16_t ch) const {
            // A character must open the phrase window if EITHER layer says a phrase may
            // start here. Checking only the built-in layer is the gate defect.
            const auto c = static_cast<uint16_t>(ch);
            return m_phrases.builtinStart.test(c) || m_phrases.userStart.test(c);
        }

        [[nodiscard]] char16_t toSimp(char16_t ch) const {
            const char16_t mapped = m_transTable[static_cast<uint16_t>(ch)];
            return mapped != 0 ? mapped : ch;
        }

        /// Build prepared structures for the word table (load path only).
        void prepareWordReadings();
        /// The phrase layer alone. Called after every rebuild of that layer, which is what keeps the
        /// load-time structures in step with a user dictionary loaded at runtime.
        void preparePhraseReadings();

        /// Render one stored table reading (no per-query parsing or projection).
        std::u16string applyTone(const std::u16string &pinyin, int style, bool v_to_u, bool neutralTone5) const;

        std::vector<std::u16string> applyTone(const std::vector<std::u16string> &pinyins, int style, bool v_to_u,
                                              bool neutralTone5) const;

        std::vector<std::string> defaultReadings(char16_t ch, int style, bool v_to_u, bool neutralTone5) const;
        /// Convert all candidates to style, dropping duplicates by converted string (first wins); empty when
        /// the bucket is empty.
        [[nodiscard]] std::vector<std::string> convertCandidates(const std::vector<std::u16string> &candidates,
                                                                 int style, bool v_to_u, bool neutralTone5) const;
        /// First reading converted, or ch itself when the bucket is empty; avoids building unused candidates.
        [[nodiscard]] std::string renderFirstReading(const std::vector<std::u16string> &candidates, char16_t ch,
                                                     int style, bool v_to_u, bool neutralTone5) const;

        /// One-pass result assembly: encode each token once and let the window fill output rows directly.
        std::vector<Segment> assemble(std::vector<std::u16string> &&tokens, std::string_view fullText, int style,
                                      ErrorHandling onError, bool includeCandidates, bool includeReading, bool v_to_u,
                                      bool neutralTone5, const std::vector<std::size_t> *tokenByteOffsets) const;

        /// Sliding-window matching that writes rows in order. chars are simplified hanzi; tokenOf[k] names the
        /// output row for hanzi k. tokenByteOffsets (present when callbacks are installed) maps token i to its
        /// starting byte in the caller's original UTF-8 fullText.
        void queryRawInto(const std::vector<char16_t> &chars, const std::vector<uint32_t> &tokenOf,
                          const std::vector<size_t> *tokenByteOffsets, std::string_view fullText, int style,
                          bool includeCandidates, bool includeReading, bool v_to_u, bool neutralTone5,
                          std::vector<Segment> &out) const;

        /// Number of (first, second) pair gates shared by the phrase attempts (rel -3..0).
        static constexpr size_t kPhraseGateCount = 4;
        /// A `rel` start maps to its gate slot by this offset: slot = rel + kPhraseGateSlotOffset, which is
        /// why the table's `rel` range is -3..0.
        static constexpr size_t kPhraseGateSlotOffset = 3;

        /// Per-query rendering switches, passed by const reference and never stored.
        struct QuerySpec {
            int style;
            bool includeCandidates;
            bool includeReading;
            bool v_to_u;
            bool neutralTone5;
        };

        /// Marks row `zhIndex` decided and returns it. `text` is already filled in by `assemble()` from
        /// the ORIGINAL token; callers still write rendered/reading/candidates/failure_kind.
        Segment &commitRow(size_t zhIndex, size_t &decided, std::vector<Segment> &out,
                           const std::vector<uint32_t> &tokenOf) const;

        /// The four (first, second) pair gates the 12 attempts share, fetched once per cursor position.
        /// With the index disabled every gate passes (the arrays keep their all-ones initialisers).
        void prefetchGates(const std::vector<char16_t> &chars, size_t cursor, uint32_t (&firstBits)[kPhraseGateCount],
                           uint64_t (&secondBits)[4], uint8_t (&secondShift)[4]) const;

        /// Writes the rows of one phrase hit. False when nothing was written (no bucket, or a bucket whose
        /// reading count does not equal the phrase length). Does NOT move the cursor: only the caller
        /// knows which attempt matched, and its `advance` belongs to that attempt.
        [[nodiscard]] bool emitPhraseAt(const char16_t *phrase, size_t phraseLen, size_t offset, const QuerySpec &spec,
                                        size_t &decided, std::vector<Segment> &out,
                                        const std::vector<uint32_t> &tokenOf,
                                        std::vector<uint8_t> *phraseDecided) const;

        /// The 12 attempts in the frozen order (length 4 -> 2, then dir(1)..dir(4)). Returns true and
        /// advances `cursor` on a hit.
        [[nodiscard]] bool tryPhraseAt(const std::vector<char16_t> &chars,
                                       const uint32_t (&firstBits)[kPhraseGateCount],
                                       const uint64_t (&secondBits)[kPhraseGateCount],
                                       const uint8_t (&secondShift)[kPhraseGateCount], const QuerySpec &spec,
                                       size_t &decided, size_t &cursor, std::vector<Segment> &out,
                                       const std::vector<uint32_t> &tokenOf, std::vector<uint8_t> *phraseDecided) const;

        /// When `tokenByteOffsets` is non-null, receives each token's starting byte offset in the original UTF-8.
        std::vector<std::u16string> splitInput(std::string_view utf8,
                                               std::vector<std::size_t> *tokenByteOffsets = nullptr) const;
    };
}  // namespace cpp_pinyin::v2
