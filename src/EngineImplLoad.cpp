// Load path for the engine.
//
// Loading is transactional: every candidate table is parsed and every derived structure is built in local
// objects first. Nothing observable is moved out of, swapped into or cleared on the live engine until all
// throwing work has succeeded. The append-only m_readings cache may gain entries before commit; existing
// entries keep stable addresses and extra entries are unreachable until committed, so they are harmless.
// A failed reload -- including a plugin normalizer throwing or an allocation failing -- keeps the previous
// user layer, traditional table, phrase index and published readings byte for byte intact.

#include "EngineImpl.h"

#include <utility>

namespace cpp_pinyin::v2
{
    namespace
    {
        using detail::PhraseGate;
        using detail::PreparedReading;

        // Every derived phrase structure, built off to the side and committed by noexcept swaps.
        struct PhraseIndexState {
            std::vector<PhraseGate> gates;
            std::vector<uint64_t> keys;
            std::vector<const std::vector<std::u16string> *> values;
            std::vector<const PreparedReading *> preparedCells;
            std::vector<const PreparedReading *const *> bucketCells;
            bool ready = false;
            size_t checked = 0;
        };

        // Builds the direct index, the prepared-reading cells and runs the reachability self-check without
        // touching any live member. A dictionary too large for the packed index is not an exception: it
        // returns a not-ready state and the query path keeps using the complete hash-map fallback.
        PhraseIndexState buildPhraseIndexState(const std::unordered_map<uint64_t, std::vector<std::u16string>> &merged,
                                               detail::ReadingTable &readings) {
            PhraseIndexState next;
            // Even when the packed direct index cannot represent the dictionary and queries will use the
            // complete hash-map fallback, every phrase reading still needs its PreparedReading entry: the
            // fallback path is a non-inserting find(), so skipping this step made includeReading return a
            // default empty Syllable for freshly loaded user phrases.
            const auto prepareFallback = [&merged, &readings]()
            {
                for (const auto &entry : merged)
                    for (const auto &reading : entry.second)
                        readings.prepare(reading, ReadingSource::phrase);
            };
            if (!detail::buildPhraseIndex(merged, next.gates, next.keys, next.values)) {
                prepareFallback();
                return PhraseIndexState{};
            }

            // Structures of those same readings, bucket for bucket. One block, one allocation; values are
            // pointers into the live unordered_map nodes, which the later member swap keeps in place.
            size_t phraseCells = 0;
            for (const auto *bucket : next.values)
                phraseCells += bucket->size();
            next.preparedCells.reserve(phraseCells);
            next.bucketCells.assign(next.values.size(), nullptr);
            for (size_t i = 0; i < next.values.size(); ++i) {
                const auto &bucket = *next.values[i];
                if (!bucket.empty())
                    next.bucketCells[i] = next.preparedCells.data() + next.preparedCells.size();
                for (const auto &reading : bucket)
                    next.preparedCells.push_back(&readings.prepare(reading, ReadingSource::phrase));
            }

            // The index is a correctness-relevant filter, not a hint. Check against the local arrays before
            // anything is published: every window-probeable key must be found, and every hit must point at
            // the very value node the merged map owns.
            const auto findLocal = [&next](uint64_t key, const char16_t *phrase,
                                           size_t len) -> const std::vector<std::u16string> *
            {
                const PhraseGate &gate = next.gates[static_cast<uint16_t>(phrase[0])];
                if ((gate.desc & (1u << (len - 2))) == 0)
                    return nullptr;
                if ((gate.secondBits & (1ull << (phrase[1] & 63))) == 0)
                    return nullptr;
                const uint32_t begin = gate.desc >> 16;
                const uint32_t count = (gate.desc >> 8) & 0xFFu;
                for (uint32_t i = begin; i < begin + count; ++i)
                    if (next.keys[i] == key)
                        return next.values[i];
                return nullptr;
            };
            size_t checked = 0;
            for (const auto &kv : merged) {
                const size_t len = detail::phraseKeyLength(kv.first);
                if (len < 2 || len > 4)
                    continue;
                char16_t phrase[4];
                for (size_t i = 0; i < len; ++i)
                    phrase[i] = static_cast<char16_t>(kv.first >> (16 * (len - 1 - i)));
                if (findLocal(kv.first, phrase, len) != &kv.second) {
                    prepareFallback();
                    return PhraseIndexState{};
                }
                ++checked;
            }
            next.checked = checked;
            next.ready = true;
            return next;
        }
    }  // namespace

    void EngineImpl::replacePhrases(detail::PhraseLayers &candidate) {
        // All throwing work happens here, before the first live member changes. If this throws, the
        // caller's catch sees the old engine exactly as it was.
        PhraseIndexState state = buildPhraseIndexState(candidate.merged, m_readings);

        // noexcept commit. Swapping unordered_maps keeps element addresses stable, so both the local
        // values[] pointers and the prepared cells still address the committed table afterwards.
        m_phrases.builtinStart = candidate.builtinStart;
        m_phrases.userStart = candidate.userStart;
        m_phrases.merged.swap(candidate.merged);
        m_phrases.user.swap(candidate.user);
        m_phrases.gates.swap(state.gates);
        m_phrases.keys.swap(state.keys);
        m_phrases.values.swap(state.values);
        m_phrases.indexReady = state.ready;
        m_phrases.indexChecked = state.checked;
        m_phrasePreparedCells.swap(state.preparedCells);
        m_phraseBucketCells.swap(state.bucketCells);
    }

    bool EngineImpl::loadUserDictLayer(const std::filesystem::path &path, bool clear) {
        // Merge into a candidate: the live user layer is copied, never moved out before the load succeeds.
        decltype(m_phrases.user) candidateUser;
        if (!clear)
            candidateUser = m_phrases.user;
        const auto normalize = [this](const std::u16string &pinyin)
        { return m_toneConverter.normalizeReading(pinyin); };
        if (!detail::loadUserDictLayer(candidateUser, path, normalize))
            return false;

        detail::PhraseLayers candidate;
        candidate.user = std::move(candidateUser);
        if (!detail::rebuildPhrases(candidate, m_dictDir, [this](char16_t ch) { return toSimp(ch); }))
            return false;
        replacePhrases(candidate);
        return true;
    }

    void EngineImpl::rebuildPhraseIndex() {
        // init() path: the tables in m_phrases are already final. Build every derived array locally and
        // publish only after the complete state exists, so indexReady can never expose a half-built view.
        PhraseIndexState state = buildPhraseIndexState(m_phrases.merged, m_readings);
        m_phrases.gates.swap(state.gates);
        m_phrases.keys.swap(state.keys);
        m_phrases.values.swap(state.values);
        m_phrases.indexReady = state.ready;
        m_phrases.indexChecked = state.checked;
        m_phrasePreparedCells.swap(state.preparedCells);
        m_phraseBucketCells.swap(state.bucketCells);
    }

    bool EngineImpl::loadUserDict(const std::filesystem::path &path, bool clear) {
        const bool ok = loadUserDictLayer(path, clear);
        if (!ok) {
            if (m_ready || m_lastError.empty())
                m_lastError = "failed to load user dict: " + path.string();
        } else if (m_ready) {
            m_lastError.clear();
        }
        return ok;
    }

    bool EngineImpl::loadTraditionalDict(const std::filesystem::path &path, bool clear) {
        // Parse into a copy. The live conversion table is not touched until the new phrase world built
        // against it is ready too; a thrown rebuild therefore cannot leave the two out of step.
        decltype(m_transTable) loaded = m_transTable;
        if (clear)
            loaded.fill(0);
        if (!loadDict(path, loaded)) {
            if (m_ready || m_lastError.empty())
                m_lastError = "failed to load traditional dict: " + path.string();
            return false;
        }

        detail::PhraseLayers candidate;
        candidate.user = m_phrases.user;
        const auto toSimpCandidate = [&loaded](char16_t ch)
        {
            const char16_t mapped = loaded[static_cast<uint16_t>(ch)];
            return mapped != 0 ? mapped : ch;
        };
        if (!detail::rebuildPhrases(candidate, m_dictDir, toSimpCandidate)) {
            if (m_ready || m_lastError.empty())
                m_lastError = "failed to rebuild phrases after loading traditional dict: " + path.string();
            return false;
        }

        // Both commits are noexcept: phrase tables first, then the plain array they were built against.
        replacePhrases(candidate);
        m_transTable = std::move(loaded);
        if (m_ready)
            m_lastError.clear();
        return true;
    }
}  // namespace cpp_pinyin::v2
