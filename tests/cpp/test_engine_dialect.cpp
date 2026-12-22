// Tests for the dialect plugin path: `Dialect` + caller-owned `Registry` + `Engine::open`. Three pins:
// (1) the old Mandarin/Cantonese facade classes are gone; these cases compare built-in `Engine::open`
//     against explicit style enumeration aliases byte for byte on a small sample (candidates included); the
//     frozen corpus numbers would show such drift only after a full run, and only in aggregate.
// (2) an out-of-repo dialect works: the probe dictionary is written into the temp directory (nothing
//     third-language enters `data/dialects`), and its converter WRAPS every reading -- "output == input" cannot
//     distinguish "the slot was read" from "the slot was empty and the reading passed through".
// (3) nothing is process-global: every case builds its own engines from its own roots and compares against
//     a single-threaded baseline; the concurrency case constructs engines (which resolves an id through the
//     registry) from four threads at once.

#include <catch_amalgamated.hpp>

#include <cpp-pinyin2/core/Engine.h>
#include <cpp-pinyin2/core/ToneConverter.h>
#include <cpp-pinyin2/core/Types.h>
#include <cpp-pinyin2/ext/Dialect.h>
#include <cpp-pinyin2/ext/Registry.h>
#include "dialect_fixtures.h"

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <fstream>
#if defined(_WIN32)
#include <process.h>
#else
#include <unistd.h>
#endif
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace
{
    /// A per-process tail for the scratch directories.
    ///
    /// ctest runs THIS binary twice at the same time -- the full entry and the `[isolation]` filter -- and the
    /// plugin fixtures call `remove_all` on their root before writing. With a fixed name one process therefore
    /// deleted the other's user dictionary between `create_directories` and `loadUserDict`, which is what
    /// "REQUIRE( a.loadUserDict(userDict) )" failing under `-j 8` actually meant (reproduced 2026-10-22 in a
    /// pristine clone; green when the suite runs serially, which is why it had never been seen).
    std::string processTag() {
#if defined(_WIN32)
        return std::to_string(::_getpid());
#else
        return std::to_string(::getpid());
#endif
    }
}  // namespace

namespace
{
    namespace fs = std::filesystem;

    /// Wraps every reading in angle brackets. Unmistakable on purpose: if the engine consulted
    /// some other converter (or none), the reading comes back unwrapped and the check fails.
    class WrapTone final : public cpp_pinyin::v2::ToneConverter {
    public:
        enum { NORMAL = 0 };

        WrapTone() { m_converts[NORMAL] = wrap; }

        static std::u16string wrap(const std::u16string &pinyin, bool, bool) {
            std::u16string out;
            out.reserve(pinyin.size() + 2);
            out += u'<';
            out += pinyin;
            out += u'>';
            return out;
        }
    };

    /// Echoes back which switches reached the converter, so a capability flag can be tested by
    /// observing whether the reading changed -- not by reading the flag back.
    class FlagTone final : public cpp_pinyin::v2::ToneConverter {
    public:
        enum { NORMAL = 0 };

        FlagTone() { m_converts[NORMAL] = echo; }

        static std::u16string echo(const std::u16string &pinyin, bool v_to_u, bool neutral_tone5) {
            std::u16string out = v_to_u ? u"V:" : u"v:";
            out += pinyin;
            out += neutral_tone5 ? u":n5" : u":plain";
            return out;
        }
    };

    /// A minimal but *legal* dictionary: four required files, each with at least one record that
    /// parses (`EngineImpl::init` treats an empty file as a load failure), the phrase key inside
    /// the image of `trans_word.txt`, and the phrase starting character present in
    /// `phrases_map.txt`, which is the gate that opens the sliding window at all.
    fs::path writeProbeDict() {
        const fs::path root = fs::temp_directory_path() / ("cpp_pinyin_plugin_tests-" + processTag());
        const fs::path dir = root / "probe";
        std::error_code ec;
        fs::remove_all(root, ec);
        fs::create_directories(dir);

        const auto put = [&dir](const char *name, const char *body)
        {
            std::ofstream out(dir / name, std::ios::binary);
            REQUIRE(out.good());
            out << body;
        };
        put("word.txt", u8"你:hau1,hau9\n好:hau2\n");
        put("phrases_dict.txt", u8"你好:hau3,hau4\n");
        put("phrases_map.txt", u8"你:2\n");
        put("trans_word.txt", u8"妳:你\n");
        return root;
    }

    cpp_pinyin::v2::Dialect probeDialect(bool supports_v_to_u) {
        cpp_pinyin::v2::Dialect dialect;
        dialect.id = "probe";
        dialect.dictSubDir = "probe";
        dialect.tone = WrapTone{};
        dialect.supportsVToU = supports_v_to_u;
        dialect.supportsNeutralTone5 = supports_v_to_u;
        return dialect;
    }

    /// Everything a caller can observe about a result, in one comparable string.
    std::string digest(const cpp_pinyin::v2::Result &result) {
        std::string out;
        for (const auto &syllable : result) {
            out += syllable.text;
            out += '\x1f';
            out += syllable.rendered;
            out += '\x1f';
            for (const auto &candidate : syllable.candidates) {
                out += candidate;
                out += '\x1e';
            }
            out += '\x1d';
            out += (syllable.failure_kind != cpp_pinyin::v2::Code::Ok) ? 'F' : 'O';
            out += '\n';
        }
        return out;
    }

    std::vector<std::string> sampleTexts() {
        return {u8"你好世界", u8"银行行长", u8"中国人民", u8"著", u8"行", u8"长", u8"hello 你好", u8"。【】", u8"𠀋"};
    }
}  // namespace

TEST_CASE("Engine by id reproduces the built-in facades", "[engine][builtin]") {
    const fs::path root = fs::current_path() / "dict";

    const cpp_pinyin::v2::Registry registry;
    cpp_pinyin::v2::Engine mandarin = cpp_pinyin::v2::Engine::open(registry, root, "mandarin").value();
    cpp_pinyin::v2::Engine cantonese = cpp_pinyin::v2::Engine::open(registry, root, "cantonese").value();

    // The descriptions the built-ins register must be the ones the facades use.
    CHECK(mandarin.dialect().id == "mandarin");
    CHECK(mandarin.dialect().dictSubDir == "mandarin");
    CHECK(cantonese.dialect().id == "cantonese");
    CHECK(cantonese.dialect().dictSubDir == "cantonese");

    SECTION("mandarin: every style, every sample, byte for byte") {
        cpp_pinyin::v2::Engine facade = cpp_test::openDialect("mandarin", root);

        for (int style = 0; style < 9; ++style) {
            cpp_pinyin::v2::EngineConfig engine_cfg;
            engine_cfg.style = style;
            cpp_pinyin::v2::EngineConfig facade_cfg;
            facade_cfg.style = static_cast<cpp_pinyin::v2::MandarinStyle>(style);

            for (const auto &text : sampleTexts()) {
                INFO("style=" << style << " text=" << text);
                CHECK(digest(mandarin.query(text, engine_cfg).value()) ==
                      digest(facade.query(text, facade_cfg).value()));
                CHECK(mandarin.readings(text, engine_cfg).value() == facade.readings(text, facade_cfg).value());
                CHECK(mandarin.toSimplified(text).value_or_throw() == facade.toSimplified(text).value_or_throw());
                CHECK(mandarin.isPolyphonic(text) == facade.isPolyphonic(text));
            }
        }
    }

    SECTION("cantonese: every style, every sample, byte for byte") {
        cpp_pinyin::v2::Engine facade = cpp_test::openDialect("cantonese", root);

        for (int style : {0, 3, 8}) {
            cpp_pinyin::v2::EngineConfig engine_cfg;
            engine_cfg.style = style;
            cpp_pinyin::v2::EngineConfig facade_cfg;
            facade_cfg.style = static_cast<cpp_pinyin::v2::CantoneseStyle>(style);

            for (const auto &text : sampleTexts()) {
                INFO("style=" << style << " text=" << text);
                CHECK(digest(cantonese.query(text, engine_cfg).value()) ==
                      digest(facade.query(text, facade_cfg).value()));
                CHECK(cantonese.readings(text, engine_cfg).value() == facade.readings(text, facade_cfg).value());
                CHECK(cantonese.toSimplified(text).value_or_throw() == facade.toSimplified(text).value_or_throw());
                CHECK(cantonese.isPolyphonic(text) == facade.isPolyphonic(text));
            }
        }
    }

    SECTION("vector and streaming overloads agree with the facades") {
        cpp_pinyin::v2::Engine facade = cpp_test::openDialect("mandarin", root);
        // Both are the same EngineConfig, but set TONE explicitly on both sides so the comparison
        // tests the overload rather than relying on how the default-style sentinel is resolved.
        cpp_pinyin::v2::EngineConfig engine_cfg;
        engine_cfg.style = static_cast<int>(cpp_pinyin::v2::MandarinStyle::TONE);
        cpp_pinyin::v2::EngineConfig facade_cfg;
        facade_cfg.style = cpp_pinyin::v2::MandarinStyle::TONE;

        const std::vector<std::string> chars{u8"你", u8"好", u8"w", u8"o", u8"r", u8"l", u8"d"};
        CHECK(digest(mandarin.query(chars, engine_cfg).value()) == digest(facade.query(chars, facade_cfg).value()));
    }
}

TEST_CASE("Engine reports an unknown dialect instead of falling back", "[engine][error]") {
    const fs::path root = fs::current_path() / "dict";
    const cpp_pinyin::v2::Registry registry;

    CHECK(registry.resolve("no_such_dialect") == nullptr);
    CHECK(registry.resolve("mandarin") != nullptr);

    // `open` CLASSIFIES the failure instead of handing back a dead object (S11a): the outcome holds
    // no value, `error().code` says which kind of failure it is, and `error().detail` names the id.
    // This is the strengthening of what used to be "isReady() is false and lastError() names it" --
    // same facts, now carried by the one error channel instead of a second query back into the
    // registry (which is exactly the judgement that has moved into `open`).
    const cpp_pinyin::v2::Outcome<cpp_pinyin::v2::Engine> opened =
        cpp_pinyin::v2::Engine::open(registry, root, "no_such_dialect");
    REQUIRE_FALSE(opened.has_value());
    CHECK(opened.error().code == cpp_pinyin::v2::Code::NotReady);
    CHECK(opened.error().detail.find("no_such_dialect") != std::string::npos);

    // The remaining state with no engine underneath is a moved-from object, and every accessor has
    // to stay usable there too: no silent Mandarin fallback, no crash. `query` says WHY it cannot
    // answer, instead of returning an empty result a caller cannot tell from a successful query
    // that matched nothing (that is the second negative case, strengthened).
    cpp_pinyin::v2::Engine engine = cpp_pinyin::v2::Engine::open(registry, root, "mandarin").value();
    cpp_pinyin::v2::Engine owner(std::move(engine));
    const auto textRows = engine.query(u8"你好");
    CHECK_FALSE(textRows.has_value());
    CHECK(textRows.error().code == cpp_pinyin::v2::Code::NotReady);
    const auto charRows = engine.query(std::vector<std::string>{u8"你"});
    CHECK_FALSE(charRows.has_value());
    CHECK(charRows.error().code == cpp_pinyin::v2::Code::NotReady);
    const auto singleReadings = engine.readings(u8"你");
    // N17: readings() has an error channel now, so the moved-from case is a NAMED failure rather than
    // an empty result -- the same treatment query() gets two lines up (S11a).
    CHECK_FALSE(singleReadings.has_value());
    CHECK(singleReadings.error().code == cpp_pinyin::v2::Code::NotReady);
    const auto simplified = engine.toSimplified(u8"你");
    CHECK_FALSE(simplified.has_value());
    CHECK(simplified.error().code == cpp_pinyin::v2::Code::NotReady);
    CHECK_FALSE(engine.isPolyphonic(u8"你"));
    CHECK(engine.dialect().id.empty());
    const auto loaded = engine.loadUserDict(root / "mandarin" / "user_dict.txt");
    CHECK_FALSE(loaded.has_value());
    CHECK(loaded.error().code == cpp_pinyin::v2::Code::NotReady);
    // The sibling entry point (Engine::loadTraditionalDict) has the same guard and had no moved-from case:
    // every other accessor above was covered, which made this the one hole left in the matrix.
    const auto traditional = engine.loadTraditionalDict(root / "mandarin" / "trans_word.txt");
    CHECK_FALSE(traditional.has_value());
    CHECK(traditional.error().code == cpp_pinyin::v2::Code::NotReady);
    // Documented as a no-op with nobody underneath; it must not dereference the missing impl.
    engine.setDisambiguationCallback(cpp_pinyin::v2::DisambiguationCallback{});
}

TEST_CASE("a failed dictionary load never exposes the constructed dialect id", "[engine][failure]") {
    const fs::path scratch = fs::temp_directory_path() / ("cpp-pinyin2-direct-fail-" + processTag());
    std::error_code ec;
    fs::remove_all(scratch, ec);
    fs::create_directories(scratch / "mandarin", ec);
    REQUIRE_FALSE(ec);
    {
        std::ofstream marker(scratch / "mandarin" / "format.txt", std::ios::binary | std::ios::trunc);
        REQUIRE(marker.is_open());
        marker << "2\n";
    }

    const cpp_pinyin::v2::Registry registry;
    const auto description = registry.resolve("mandarin");
    REQUIRE(description != nullptr);
    cpp_pinyin::v2::Engine engine(*description, scratch);
    CHECK(engine.dialect().id.empty());
    const auto rows = engine.query(u8"你");
    REQUIRE_FALSE(rows.has_value());
    CHECK(rows.error().code == cpp_pinyin::v2::Code::NotReady);
    CHECK_FALSE(engine.isPolyphonic(u8"你"));

    fs::remove_all(scratch, ec);
}

TEST_CASE("a dialect description drives the engine end to end", "[engine][plugin]") {
    const fs::path root = writeProbeDict();

    SECTION("the converter is consulted, not bypassed") {
        cpp_pinyin::v2::Engine engine(probeDialect(false), root);

        cpp_pinyin::v2::EngineConfig cfg;
        cfg.style = WrapTone::NORMAL;
        cfg.includeCandidates = false;

        // Two characters, one phrase entry: proves the phrase layer ran, and the wrapping proves
        // the phrase's readings went through this dialect's converter.
        const cpp_pinyin::v2::Result result = engine.query(u8"你好", cfg).value();
        REQUIRE(result.size() == 2);
        CHECK(result[0].text == u8"你");
        CHECK(result[0].rendered == "<hau3>");
        CHECK(result[1].text == u8"好");
        CHECK(result[1].rendered == "<hau4>");

        CHECK(engine.readings(u8"你", cfg).value() == std::vector<std::string>{"<hau1>", "<hau9>"});
    }

    SECTION("empty slots pass readings through -- the negative control") {
        cpp_pinyin::v2::Dialect plain = probeDialect(false);
        plain.tone = cpp_pinyin::v2::ToneConverter{};  // every style slot empty
        cpp_pinyin::v2::Engine engine(plain, root);

        cpp_pinyin::v2::EngineConfig cfg;
        cfg.style = WrapTone::NORMAL;
        cfg.includeCandidates = false;

        const cpp_pinyin::v2::Result result = engine.query(u8"你好", cfg).value();
        REQUIRE(result.size() == 2);
        CHECK(result[0].rendered == "hau3");
        CHECK(result[1].rendered == "hau4");
    }

    SECTION("candidates go through the converter as well") {
        cpp_pinyin::v2::Engine engine(probeDialect(false), root);
        cpp_pinyin::v2::EngineConfig cfg;
        cfg.style = WrapTone::NORMAL;
        cfg.includeCandidates = true;

        const cpp_pinyin::v2::Result result = engine.query(u8"你好", cfg).value();
        REQUIRE(result.size() == 2);
        CHECK(result[0].candidates == std::vector<std::string>{"<hau1>", "<hau9>"});
        CHECK(result[1].candidates == std::vector<std::string>{"<hau2>"});
    }

    SECTION("postProcess rewrites the finished result") {
        cpp_pinyin::v2::Dialect dialect = probeDialect(false);
        dialect.postProcess = [](cpp_pinyin::v2::Result &result)
        {
            for (size_t i = 0; i < result.size(); ++i)
                result[i].rendered += "!";
        };
        cpp_pinyin::v2::Engine engine(dialect, root);

        cpp_pinyin::v2::EngineConfig cfg;
        cfg.style = WrapTone::NORMAL;
        const cpp_pinyin::v2::Result result = engine.query(u8"你好", cfg).value();
        REQUIRE(result.size() == 2);
        CHECK(result[0].rendered == "<hau3>!");
        CHECK(result[1].rendered == "<hau4>!");
    }

    SECTION("the same dialect reads two different roots at once") {
        cpp_pinyin::v2::Engine a(probeDialect(false), root);
        cpp_pinyin::v2::Engine b(probeDialect(false), root, "probe");
        CHECK(digest(a.query(u8"你好").value()) == digest(b.query(u8"你好").value()));

        cpp_pinyin::v2::Engine missing(probeDialect(false), root, "not_probe");
        // After a description-construction failure the only usable probe is the query itself: the error
        // channel gives NotReady (its wording stays pinned to the `open` channel).
        CHECK_FALSE(missing.query(u8"你好").has_value());
        CHECK(missing.query(u8"你好").error().code == cpp_pinyin::v2::Code::NotReady);
    }

    SECTION("a registered dialect is reachable by id") {
        cpp_pinyin::v2::Registry registry;
        REQUIRE(registry.add(
            "probe_registered", [] { return std::make_shared<const cpp_pinyin::v2::Dialect>(probeDialect(false)); },
            true));

        cpp_pinyin::v2::Engine engine = cpp_pinyin::v2::Engine::open(registry, root, "probe_registered").value();
        REQUIRE(engine.dialect().id == "probe");

        cpp_pinyin::v2::EngineConfig cfg;
        cfg.style = WrapTone::NORMAL;
        cfg.includeCandidates = false;
        const cpp_pinyin::v2::Result result = engine.query(u8"你好", cfg).value();
        REQUIRE(result.size() == 2);
        CHECK(result[0].rendered == "<hau3>");

        // An id this registry does not know is an error that NAMES the id -- never a fallback to a
        // built-in dialect or to the last dialect that happened to be registered. The exact wording
        // is pinned on the error channel now (it used to be pinned on `lastError()`): the same
        // single producer, reached through `Outcome::error()` instead of a second accessor.
        const cpp_pinyin::v2::Outcome<cpp_pinyin::v2::Engine> unknown =
            cpp_pinyin::v2::Engine::open(registry, root, "definitely_not_registered");
        REQUIRE_FALSE(unknown.has_value());
        CHECK(unknown.error().code == cpp_pinyin::v2::Code::NotReady);
        CHECK(unknown.error().detail == "unknown dialect: definitely_not_registered");
    }
}

TEST_CASE("dialect capability flags gate the two switches", "[engine][plugin]") {
    const fs::path root = writeProbeDict();

    SECTION("vToU reaches the converter only when the dialect supports it") {
        cpp_pinyin::v2::Dialect on = probeDialect(true);
        on.tone = FlagTone{};
        cpp_pinyin::v2::Engine with_flag(on, root);

        cpp_pinyin::v2::EngineConfig cfg;
        cfg.style = FlagTone::NORMAL;
        cfg.includeCandidates = false;

        cfg.vToU = false;
        CHECK(with_flag.query(u8"你好", cfg).value()[0].rendered == "v:hau3:plain");
        cfg.vToU = true;
        CHECK(with_flag.query(u8"你好", cfg).value()[0].rendered == "V:hau3:plain");

        cpp_pinyin::v2::Dialect off = probeDialect(false);
        off.tone = FlagTone{};
        cpp_pinyin::v2::Engine without_flag(off, root);

        cfg.vToU = false;
        const std::string before = without_flag.query(u8"你好", cfg).value()[0].rendered;
        cfg.vToU = true;
        CHECK(without_flag.query(u8"你好", cfg).value()[0].rendered == before);
        CHECK(before == "v:hau3:plain");
    }

    SECTION("markNeutralAs5 is gated the same way") {
        cpp_pinyin::v2::Dialect on = probeDialect(true);
        on.tone = FlagTone{};
        cpp_pinyin::v2::Engine with_flag(on, root);
        cpp_pinyin::v2::EngineConfig cfg;
        cfg.style = FlagTone::NORMAL;
        cfg.includeCandidates = false;

        cfg.markNeutralAs5 = false;
        CHECK(with_flag.query(u8"你好", cfg).value()[0].rendered == "v:hau3:plain");
        cfg.markNeutralAs5 = true;
        CHECK(with_flag.query(u8"你好", cfg).value()[0].rendered == "v:hau3:n5");

        cpp_pinyin::v2::Dialect off = probeDialect(false);
        off.tone = FlagTone{};
        cpp_pinyin::v2::Engine without_flag(off, root);

        cfg.markNeutralAs5 = false;
        const std::string before = without_flag.query(u8"你好", cfg).value()[0].rendered;
        cfg.markNeutralAs5 = true;
        CHECK(without_flag.query(u8"你好", cfg).value()[0].rendered == before);
    }
}

TEST_CASE("registry semantics", "[engine][registry]") {
    // A registry the CALLER declares -- there is no process-level one, and constructing this object is
    // what puts the built-in dialects on board.
    cpp_pinyin::v2::Registry registry;

    const std::vector<std::string> ids = registry.ids();
    CHECK(std::find(ids.begin(), ids.end(), "mandarin") != ids.end());
    CHECK(std::find(ids.begin(), ids.end(), "cantonese") != ids.end());
    CHECK(std::is_sorted(ids.begin(), ids.end()));  // ids() order is a contract, not registration order

    // Two registries share nothing: an id added to one is invisible to the other, which is what
    // "no process-level registry" has to mean to be worth anything.
    cpp_pinyin::v2::Registry other;
    CHECK(other.resolve("registry_probe") == nullptr);

    CHECK(registry.resolve("definitely_not_registered") == nullptr);

    const auto original = []
    {
        auto dialect = std::make_shared<cpp_pinyin::v2::Dialect>();
        dialect->id = "registry_probe";
        return dialect;
    };
    const auto replacement = []
    {
        auto dialect = std::make_shared<cpp_pinyin::v2::Dialect>();
        dialect->id = "registry_probe_replaced";
        return dialect;
    };

    REQUIRE(registry.add("registry_probe", original, true));
    CHECK(registry.add("registry_probe", original, false) == false);  // id taken, replace not asked
    CHECK(registry.resolve("registry_probe")->id == "registry_probe");

    // A resolved description is a snapshot: replacing the registration must not mutate it, so an
    // engine built from it cannot change behaviour underneath its caller.
    const auto held = registry.resolve("registry_probe");
    REQUIRE(registry.add("registry_probe", replacement, true));
    CHECK(held->id == "registry_probe");
    CHECK(registry.resolve("registry_probe")->id == "registry_probe_replaced");

    CHECK(registry.add("", original, true) == false);
    CHECK(registry.add("registry_probe_empty_creator", cpp_pinyin::v2::DialectCreator{}, true) == false);
}

TEST_CASE("no shared state between instances, across threads", "[engine][thread]") {
    const fs::path root = writeProbeDict();
    const fs::path dictDir = fs::current_path() / "dict";
    const auto texts = sampleTexts();

    // Single-threaded baselines, one per engine each worker will build for itself.
    const cpp_pinyin::v2::Registry registry;
    auto mandarin =
        std::make_unique<cpp_pinyin::v2::Engine>(cpp_pinyin::v2::Engine::open(registry, dictDir, "mandarin").value());
    auto cantonese =
        std::make_unique<cpp_pinyin::v2::Engine>(cpp_pinyin::v2::Engine::open(registry, dictDir, "cantonese").value());
    auto probe = std::make_unique<cpp_pinyin::v2::Engine>(probeDialect(false), root);

    std::vector<std::string> mandarin_baseline;
    std::vector<std::string> cantonese_baseline;
    std::vector<std::string> probe_baseline;
    for (const auto &text : texts) {
        mandarin_baseline.push_back(digest(mandarin->query(text).value()));
        cantonese_baseline.push_back(digest(cantonese->query(text).value()));
        probe_baseline.push_back(digest(probe->query(text).value()));
    }

    constexpr int kThreads = 4;
    constexpr int kIters = 40;
    std::atomic<int> mismatches{0};
    std::atomic<int> exceptions{0};
    std::vector<std::thread> threads;
    threads.reserve(kThreads);

    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back(
            [&, t]
            {
                try {
                    // Constructing the engine is what resolves an id through the registry, so this
                    // also exercises concurrent lookups on one registry shared by four threads.
                    const bool useCantonese = (t % 2) == 1;
                    cpp_pinyin::v2::Engine own = useCantonese
                        ? cpp_pinyin::v2::Engine::open(registry, dictDir, "cantonese").value()
                        : cpp_pinyin::v2::Engine::open(registry, dictDir, "mandarin").value();
                    cpp_pinyin::v2::Engine ownProbe(probeDialect(false), root);
                    if (own.dialect().id.empty() || ownProbe.dialect().id.empty()) {
                        ++mismatches;
                        return;
                    }
                    for (int i = 0; i < kIters; ++i) {
                        const size_t k = static_cast<size_t>((i + t) % texts.size());
                        const std::string &expected = useCantonese ? cantonese_baseline[k] : mandarin_baseline[k];
                        if (digest(own.query(texts[k]).value()) != expected)
                            ++mismatches;
                        if (digest(ownProbe.query(texts[k]).value()) != probe_baseline[k])
                            ++mismatches;
                    }
                }
                catch (...) {
                    ++exceptions;
                }
            });
    }
    for (auto &thread : threads)
        thread.join();

    CHECK(mismatches.load() == 0);
    CHECK(exceptions.load() == 0);

    // The long-lived instances must be undamaged too.
    for (size_t k = 0; k < texts.size(); ++k) {
        CHECK(digest(mandarin->query(texts[k]).value()) == mandarin_baseline[k]);
        CHECK(digest(cantonese->query(texts[k]).value()) == cantonese_baseline[k]);
    }
}

TEST_CASE("instances do not share loaded user dictionaries", "[engine][isolation]") {
    const fs::path dictDir = fs::current_path() / "dict";
    const fs::path userDict = fs::temp_directory_path() / ("cpp_pinyin_plugin_tests-" + processTag()) / "user_dict.txt";
    fs::create_directories(userDict.parent_path());
    {
        std::ofstream out(userDict, std::ios::binary);
        REQUIRE(out.good());
        out << u8"陟罚臧否:zhi1 fa1 zang1 pi3\n";
    }

    const cpp_pinyin::v2::Registry registry;
    cpp_pinyin::v2::Engine a(cpp_pinyin::v2::Engine::open(registry, dictDir, "mandarin").value());
    cpp_pinyin::v2::Engine b(cpp_pinyin::v2::Engine::open(registry, dictDir, "mandarin").value());

    cpp_pinyin::v2::EngineConfig cfg;
    cfg.style = static_cast<int>(cpp_pinyin::v2::MandarinStyle::TONE3);
    cfg.includeCandidates = false;

    const std::string before = b.query(u8"陟罚臧否", cfg).value().join();
    REQUIRE(a.query(u8"陟罚臧否", cfg).value().join() == before);

    REQUIRE(a.loadUserDict(userDict));
    const std::string after = a.query(u8"陟罚臧否", cfg).value().join();
    CHECK(after != before);
    CHECK(after == "zhi1 fa1 zang1 pi3");
    CHECK(b.query(u8"陟罚臧否", cfg).value().join() == before);
}

// N14: `position` is the UTF-8 byte offset in the caller's original text, including skipped whitespace
// and malformed bytes before the character. The callback must always be able to slice its `hanzi` out
// of the exact `text` view it received.
TEST_CASE("The disambiguation callback indexes the caller's original UTF-8 bytes", "[engine][callback]") {
    cpp_pinyin::v2::Engine engine = cpp_test::mandarin();
    std::vector<std::size_t> offsets;
    std::vector<std::string> asked;
    std::vector<std::string> lastCandidates;

    engine.setDisambiguationCallback(
        [&](std::string_view t, std::size_t position, std::string_view hanzi,
            const std::vector<std::string> &candidates) -> std::string
        {
            offsets.push_back(position);
            asked.emplace_back(hanzi);
            lastCandidates = candidates;
            INFO("text.size=" << t.size() << " position=" << position << " hanzi=" << hanzi);
            REQUIRE(position < t.size());
            REQUIRE(t.substr(position, hanzi.size()) == hanzi);
            return {};
        });

    auto checkText = [&](const std::string &text, const std::vector<std::size_t> &expectedOffsets,
                         const std::vector<std::string> &expectedAsked)
    {
        offsets.clear();
        asked.clear();
        const auto rows = engine.query(text, cpp_pinyin::v2::EngineConfig{});
        REQUIRE(rows.has_value());
        CHECK(offsets == expectedOffsets);
        CHECK(asked == expectedAsked);
    };
    const std::vector<std::string> twoXing{u8"行", u8"行"};
    const std::vector<std::string> oneXing{u8"行"};

    SECTION("ASCII and Unicode whitespace count in the original byte offsets") {
        checkText(u8" \t行1\u3000行 \n", {2, 9}, twoXing);
    }
    SECTION("an astral character plus skipped whitespace preserves the offset") {
        checkText(std::string(u8"\U0001F600 行1行"), {5, 9}, twoXing);
    }
    SECTION("malformed UTF-8 before a hanzi is counted by its original bytes") {
        // Build the malformed bytes at runtime so compiler escape handling cannot turn them into valid UTF-8:
        // MSVC encoded "\x80" in the mixed u8 literal as the valid two-byte sequence C2 80 instead of a bare byte.
        checkText(std::string(1, static_cast<char>(0xFF)) + u8"行1行", {1, 5}, twoXing);
        checkText(std::string({static_cast<char>(0xF0), static_cast<char>(0x80), static_cast<char>(0x80),
                               static_cast<char>(0x80)}) +
                      u8"行",
                  {4}, oneXing);
        checkText(std::string(u8"行") + static_cast<char>(0x80) + u8"行", {0, 4}, twoXing);
    }
    SECTION("failed rows being dropped does not change callback coordinates") {
        offsets.clear();
        asked.clear();
        cpp_pinyin::v2::EngineConfig cfg;
        cfg.onError = cpp_pinyin::v2::ErrorHandling::Drop;
        const auto rows = engine.query(u8" 行 x 行", cfg);
        REQUIRE(rows.has_value());
        CHECK(rows.value().size() == 2);
        CHECK((offsets == std::vector<std::size_t>{1, 7}));
        CHECK(asked == twoXing);
    }
    SECTION("a traditional hanzi is handed back as the original slice, while candidates use the simplified char") {
        offsets.clear();
        asked.clear();
        lastCandidates.clear();
        const auto rows = engine.query(u8"發", cpp_pinyin::v2::EngineConfig{});
        REQUIRE(rows.has_value());
        CHECK((offsets == std::vector<std::size_t>{0}));
        CHECK((asked == std::vector<std::string>{u8"發"}));
        const auto candidates = engine.readings(u8"发", cpp_pinyin::v2::EngineConfig{});
        REQUIRE(candidates.has_value());
        CHECK(lastCandidates == candidates.value());
    }

    SECTION("the pre-segmented overload measures the concatenated caller strings") {
        offsets.clear();
        asked.clear();
        const auto rows =
            engine.query(std::vector<std::string>{u8"行", " ", "1", u8"行"}, cpp_pinyin::v2::EngineConfig{});
        REQUIRE(rows.has_value());
        CHECK((offsets == std::vector<std::size_t>{0, 5}));
        CHECK(asked == twoXing);

        offsets.clear();
        asked.clear();
        const auto malformed =
            engine.query(std::vector<std::string>{std::string("\xFF"), u8"行"}, cpp_pinyin::v2::EngineConfig{});
        REQUIRE(malformed.has_value());
        CHECK((offsets == std::vector<std::size_t>{1}));
        CHECK(asked == oneXing);

        for (const std::string &bad : {std::string("\xC0\xAF"), std::string("\xF0\x80\x80\x80")}) {
            offsets.clear();
            asked.clear();
            const auto rowsWithBad =
                engine.query(std::vector<std::string>{bad, u8"行"}, cpp_pinyin::v2::EngineConfig{});
            REQUIRE(rowsWithBad.has_value());
            CHECK((offsets == std::vector<std::size_t>{bad.size()}));
            CHECK(asked == oneXing);
        }

        offsets.clear();
        asked.clear();
        const auto badBetween =
            engine.query(std::vector<std::string>{u8"行", std::string("\x80"), u8"行"}, cpp_pinyin::v2::EngineConfig{});
        REQUIRE(badBetween.has_value());
        CHECK((offsets == std::vector<std::size_t>{0, 4}));
        CHECK(asked == twoXing);
    }
}

TEST_CASE("Phrase resolution runs before the disambiguation callback", "[engine][callback][phrase]") {
    cpp_pinyin::v2::Engine engine = cpp_test::mandarin();
    std::vector<std::string> asked;
    engine.setDisambiguationCallback(
        [&](std::string_view, std::size_t, std::string_view hanzi, const std::vector<std::string> &) -> std::string
        {
            asked.emplace_back(hanzi);
            if (hanzi == u8"行")
                return "CUSTOM";
            return {};
        });

    cpp_pinyin::v2::EngineConfig cfg;
    cfg.style = cpp_pinyin::v2::MandarinStyle::TONE3;

    SECTION("a phrase settles every row without asking the callback") {
        const auto bank = engine.query(u8"银行", cfg);
        REQUIRE(bank.has_value());
        CHECK(bank.value().join() == "yin2 hang2");
        CHECK(asked.empty());

        asked.clear();
        const auto hair = engine.query(u8"发型", cfg);
        REQUIRE(hair.has_value());
        CHECK(hair.value().join() == "fa4 xing2");
        CHECK(asked.empty());
    }

    SECTION("an unresolved multi-reading character reaches the callback once") {
        cfg.includeReading = true;
        const auto rows = engine.query(u8"行", cfg);
        REQUIRE(rows.has_value());
        REQUIRE(asked == std::vector<std::string>{u8"行"});
        REQUIRE(rows.value().size() == 1);
        CHECK(rows.value()[0].rendered == "CUSTOM");
        CHECK(rows.value()[0].candidates.size() > 1);
        CHECK(rows.value()[0].reading.spelling.empty());
    }

    SECTION("a single-reading character in a user phrase is not offered to the callback") {
        const fs::path scratch = fs::temp_directory_path() / ("cpp-pinyin2-callback-" + processTag() + ".txt");
        {
            std::ofstream out(scratch, std::ios::binary | std::ios::trunc);
            REQUIRE(out.is_open());
            out << u8"一旦:yi2 dan4\n";
        }
        REQUIRE(engine.loadUserDict(scratch));
        asked.clear();
        const auto phrase = engine.query(u8"一旦", cfg);
        REQUIRE(phrase.has_value());
        CHECK(phrase.value().join() == "yi2 dan4");
        CHECK(asked.empty());
        const auto single = engine.query(u8"一", cfg);
        REQUIRE(single.has_value());
        CHECK(single.value().join() == "yi1");
        CHECK(asked.empty());
        std::error_code ec;
        fs::remove(scratch, ec);
    }
}

// N16: this overload's elements are characters (the parameter is `chars` in both declarations), and a
// caller that hands it a word gets a refusal rather than a silent reshape. Measured before the check
// existed: exactly one call site in the tree passed a multi-character element, and it was this file's
// parity case above (an input choice, not a contract).
TEST_CASE("query(vector<string>) refuses an element that is not one character", "[engine][n16]") {
    const fs::path root = fs::current_path() / "dict";
    const cpp_pinyin::v2::Registry registry;
    const cpp_pinyin::v2::Engine engine = cpp_pinyin::v2::Engine::open(registry, root, "mandarin").value();

    const cpp_pinyin::v2::Outcome<cpp_pinyin::v2::Result> two =
        engine.query(std::vector<std::string>{u8"a", u8"bc"}, cpp_pinyin::v2::EngineConfig{});
    REQUIRE_FALSE(two.has_value());
    CHECK(two.error().code == cpp_pinyin::v2::Code::InvalidArgument);

    // The index is named, so a caller with a long vector does not have to guess which element it was.
    INFO("detail: " << two.error().detail);
    CHECK(two.error().detail.find("element 1") != std::string::npos);

    // And one character per element is still accepted: the refusal is about shape, not about content.
    const cpp_pinyin::v2::Outcome<cpp_pinyin::v2::Result> ok =
        engine.query(std::vector<std::string>{u8"你", u8"好"}, cpp_pinyin::v2::EngineConfig{});
    REQUIRE(ok.has_value());
}

// N15/C-13: the predicate is the union of the two phrase layers. The comment on
// EngineImpl::hasPolyphonic calls checking only the built-in layer "the gate defect", so a user-dict
// phrase start is exactly the case that separates the two readings of the predicate.
TEST_CASE("isPolyphonic counts a phrase start from the user layer too", "[engine][n15]") {
    const fs::path root = fs::current_path() / "dict";
    const cpp_pinyin::v2::Registry registry;
    cpp_pinyin::v2::Engine engine = cpp_pinyin::v2::Engine::open(registry, root, "mandarin").value();

    const fs::path scratch = fs::temp_directory_path() / "cpp-pinyin2-n15-userdict.txt";
    {
        std::ofstream out(scratch, std::ios::binary | std::ios::trunc);
        REQUIRE(out.is_open());
        out << "\u4e00\u65e6: yi2 dan4" << std::endl;
    }

    const bool before = engine.isPolyphonic("\u4e00");
    INFO("isPolyphonic(\u4e00) before the user layer: " << before);
    REQUIRE(engine.loadUserDict(scratch, true).has_value());
    CHECK(engine.isPolyphonic("\u4e00"));
    // Only the first character is examined: the rest of the argument is ignored either way.
    CHECK(engine.isPolyphonic("\u4e00\u65e6") == engine.isPolyphonic("\u4e00"));
    std::error_code ec;
    fs::remove(scratch, ec);
}

TEST_CASE("isPolyphonic is the permissive phrase-start gate, not an exact phrase query", "[engine][n15]") {
    const fs::path root = fs::current_path() / "dict";
    const cpp_pinyin::v2::Registry registry;
    const cpp_pinyin::v2::Engine engine = cpp_pinyin::v2::Engine::open(registry, root, "mandarin").value();

    // 行 is marked as a phrase start; 银 opens 银行 in phrases_dict but is not in phrases_map, so the
    // lookup gate says false even though the four-direction window still resolves 银行 (at cursor 行).
    CHECK(engine.isPolyphonic(u8"行"));
    CHECK_FALSE(engine.isPolyphonic(u8"银"));
    // The predicate tests the character as given: traditional 發 is not simplified to 发 here, while
    // query() normalizes characters before matching.
    CHECK(engine.isPolyphonic(u8"发"));
    CHECK_FALSE(engine.isPolyphonic(u8"發"));

    cpp_pinyin::v2::EngineConfig cfg;
    cfg.style = cpp_pinyin::v2::MandarinStyle::TONE3;
    const auto simplifiedPhrase = engine.query(u8"银行", cfg).value();
    REQUIRE(simplifiedPhrase.size() == 2);
    CHECK(simplifiedPhrase[0].rendered == "yin2");
    CHECK(simplifiedPhrase[1].rendered == "hang2");
    const auto traditionalPhrase = engine.query(u8"銀行", cfg).value();
    REQUIRE(traditionalPhrase.size() == 2);
    CHECK(traditionalPhrase[0].rendered == "yin2");
    CHECK(traditionalPhrase[1].rendered == "hang2");
    CHECK(engine.query(u8"發", cfg).value()[0].rendered == "fa1");
}
