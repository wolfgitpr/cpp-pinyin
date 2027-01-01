#include <cpp-pinyin2/core/Engine.h>
#include <cpp-pinyin2/ext/Registry.h>

#include <cpp-pinyin2/core/U16Str.h>
#include "BuiltinDialects.h"

#include "Capabilities.h"
#include "EngineImpl.h"
#include "Utf8Conv.h"
#include "dict/DictManifest.h"

#include <algorithm>
#include <array>
#include <fstream>
#include <iterator>
#include <mutex>
#include <shared_mutex>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace cpp_pinyin::v2
{
    namespace
    {
        /// The subdirectory a dialect's tables live in: its explicit choice, or its id.
        std::string effectiveSubdir(const Dialect &dialect) {
            return dialect.dictSubDir.empty() ? dialect.id : dialect.dictSubDir;
        }

        /// Applies the dialect's optional post-pass. Kept free-standing because it needs only
        /// public types, and used by both `Result`-returning query overloads.
        Result withPostProcess(const Dialect &dialect, std::vector<Segment> syllables) {
            Result result(std::move(syllables));
            if (dialect.postProcess)
                dialect.postProcess(result);
            return result;
        }
    }  // namespace

    // Registry

    struct Registry::Impl {
        mutable std::shared_mutex mutex;
        std::unordered_map<std::string, DialectCreator> creators;
    };

    Registry::Registry() : impl_(std::make_unique<Impl>()) {
        // Built-ins are added through the same public add() path as third-party dialects.
        add("mandarin", [] { return std::make_shared<const Dialect>(detail::makeMandarinDialect()); });
        add("cantonese", [] { return std::make_shared<const Dialect>(detail::makeCantoneseDialect()); });
    }

    Registry::~Registry() = default;

    bool Registry::add(std::string id, DialectCreator creator, bool replace) {
        if (id.empty() || !creator)
            return false;

        const std::unique_lock lock(impl_->mutex);
        const auto existing = impl_->creators.find(id);
        if (existing != impl_->creators.end() && !replace)
            return false;
        impl_->creators.insert_or_assign(std::move(id), std::move(creator));
        return true;
    }

    std::shared_ptr<const Dialect> Registry::resolve(std::string_view id) const {
        DialectCreator creator;
        {
            const std::shared_lock lock(impl_->mutex);
            const auto it = impl_->creators.find(std::string(id));
            if (it == impl_->creators.end())
                return nullptr;
            creator = it->second;
        }
        // Called with the lock released: a creator is allowed to register another dialect.
        return creator();
    }

    std::vector<std::string> Registry::ids() const {
        const std::shared_lock lock(impl_->mutex);
        std::vector<std::string> out;
        out.reserve(impl_->creators.size());
        for (const auto &entry : impl_->creators)
            out.push_back(entry.first);
        std::sort(out.begin(), out.end());
        return out;
    }

    // Engine

    class Engine::Impl {
    public:
        Impl(Dialect description, std::filesystem::path dictDir, const std::filesystem::path &subdir)
            // `dialect` is declared first, so it is fully constructed before `engine` reads its
            // converter. The converter is copied into the engine -- which slices it to the
            // ToneConverter base, exactly as intended (all behaviour is in the function pointers).
            : dialect(std::move(description)), engine(dictDir / subdir, dialect.tone) {}

        Dialect dialect;
        EngineImpl engine;
    };

    namespace detail
    {
        int toneNotationForC(const Engine &engine) noexcept {
            return engine.impl_ ? static_cast<int>(engine.impl_->engine.notation()) : 0;
        }
    }  // namespace detail

    // The manifest is checked before any table is read (dict/DictManifest). kSupportedDictFormat is also
    // parsed by tools/check_bindings.py against every shipped format.txt. An empty version (non-CMake build)
    // skips the min_library check rather than guessing.
    constexpr int kSupportedDictFormat = 2;

    constexpr std::string_view kLibraryVersion =
#ifdef CPP_PINYIN2_VERSION_STRING
        CPP_PINYIN2_VERSION_STRING;
#else
        "";
#endif

    Engine::Engine(const std::string_view dialectId, std::shared_ptr<const Dialect> dialect,
                   const std::filesystem::path &dictDir, std::filesystem::path subdir) {
        if (!dialect) {
            m_error = "unknown dialect: " + std::string(dialectId);
            return;
        }
        if (subdir.empty())
            subdir = effectiveSubdir(*dialect);
        if (detail::ManifestCheck check =
                detail::checkDictManifest(dictDir, subdir, kSupportedDictFormat, kLibraryVersion);
            !check.detail.empty()) {
            m_errorCode = check.code;
            m_error = std::move(check.detail);
            return;
        }
        impl_ = std::make_unique<Impl>(*dialect, dictDir, subdir);
    }

    Outcome<Engine> Engine::open(const Registry &registry, const std::filesystem::path &dictRoot,
                                 std::string_view dialectId) {
        // Classification happens here (the C face forwards it). Exceptions from a caller's dialect creator
        // propagate unchanged; the C boundary translates them to Code::Internal.
        std::shared_ptr<const Dialect> resolved = registry.resolve(dialectId);
        if (!resolved)
            return Error{Code::NotReady, "unknown dialect: " + std::string(dialectId)};

        Engine engine(dialectId, std::move(resolved), dictRoot, {});
        if (!engine.usable())
            return Error{engine.m_errorCode, engine.reason()};
        return engine;
    }

    Engine::Engine(const Dialect &dialect, const std::filesystem::path &dictDir) :
        Engine(dialect.id, std::make_shared<const Dialect>(dialect), dictDir, {}) {}

    Engine::Engine(const Dialect &dialect, const std::filesystem::path &dictDir, std::filesystem::path subdir) :
        Engine(dialect.id, std::make_shared<const Dialect>(dialect), dictDir, std::move(subdir)) {}

    Engine::~Engine() = default;
    Engine::Engine(Engine &&) noexcept = default;
    Engine &Engine::operator=(Engine &&) noexcept = default;

    bool Engine::usable() const noexcept { return impl_ && impl_->engine.isReady(); }

    const std::string &Engine::reason() const { return impl_ ? impl_->engine.lastError() : m_error; }

    const Dialect &Engine::dialect() const {
        static const Dialect kEmpty;
        return usable() ? impl_->dialect : kEmpty;
    }

    Outcome<Result> Engine::query(std::string_view text, const EngineConfig &cfg) const {
        // Unusable and moved-from engines both answer NotReady with a reason.
        if (!usable())
            return Error{Code::NotReady, reason()};
        // One resolver for the default-style sentinel across C++, C and both shells.
        const int style = resolveStyle(cfg.style, defaultStyleOf(impl_->dialect.styles));
        const auto caps = detail::effectiveCaps(impl_->dialect, cfg);
        return withPostProcess(impl_->dialect,
                               impl_->engine.query(text, style, cfg.onError, cfg.includeCandidates, cfg.includeReading,
                                                   caps.vToU, caps.neutralTone5));
    }

    Outcome<Result> Engine::query(const std::vector<std::string> &chars, const EngineConfig &cfg) const {
        if (!usable())
            return Error{Code::NotReady, reason()};
        // Each vector element must be exactly one Unicode code point.
        for (std::size_t i = 0; i < chars.size(); ++i) {
            if (!isSingleCodePoint(toU16(chars[i])))
                return Error{Code::InvalidArgument,
                             "query(vector<string>): element " + std::to_string(i) + " is not exactly one character"};
        }
        const int style = resolveStyle(cfg.style, defaultStyleOf(impl_->dialect.styles));
        const auto caps = detail::effectiveCaps(impl_->dialect, cfg);
        return withPostProcess(impl_->dialect,
                               impl_->engine.query(chars, style, cfg.onError, cfg.includeCandidates, cfg.includeReading,
                                                   caps.vToU, caps.neutralTone5));
    }
    Outcome<std::vector<std::string>> Engine::readings(std::string_view hanzi, const EngineConfig &cfg) const {
        // `usable()` rather than `impl_`: a moved-from facade and an engine built from a description
        // that resolved to nothing are the same failure to the caller, and both now name their
        // reason through `reason()` (2026-10-19, F19b: this path used to hardcode "engine is not
        // usable" while `query` used the stored message -- one state, two sentences).
        if (!usable())
            return Error{Code::NotReady, reason()};
        const int style = resolveStyle(cfg.style, defaultStyleOf(impl_->dialect.styles));
        const auto caps = detail::effectiveCaps(impl_->dialect, cfg);
        return impl_->engine.readings(hanzi, style, caps.vToU, caps.neutralTone5);
    }

    Outcome<std::string> Engine::toSimplified(std::string_view hanzi) const {
        if (!impl_)
            return Error{Code::NotReady, reason()};  // moved-from facade: there is nobody to ask
        // A ready engine answers "" for empty input, which stays a legal empty answer; an impl that
        // exists but is not ready answers its own `Code::NotReady` (EngineImpl::toSimplified).
        return impl_->engine.toSimplified(hanzi);
    }

    bool Engine::isPolyphonic(std::string_view hanzi) const {
        return impl_ ? impl_->engine.isPolyphonic(hanzi) : false;
    }

    Outcome<void> Engine::loadUserDict(const std::filesystem::path &path, bool clear) {
        if (!usable())
            return Error{Code::NotReady, reason()};
        if (!impl_->engine.loadUserDict(path, clear))
            return Error{Code::Load, impl_->engine.lastError()};
        return {};
    }

    Outcome<void> Engine::loadTraditionalDict(const std::filesystem::path &path, bool clear) {
        if (!usable())
            return Error{Code::NotReady, reason()};
        if (!impl_->engine.loadTraditionalDict(path, clear))
            return Error{Code::Load, impl_->engine.lastError()};
        return {};
    }

    void Engine::setDisambiguationCallback(DisambiguationCallback callback) {
        if (impl_)
            impl_->engine.setDisambiguationCallback(std::move(callback));
    }
}  // namespace cpp_pinyin::v2
