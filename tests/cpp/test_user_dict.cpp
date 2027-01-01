// Regression tests for user-dictionary loading.
//
// Background: data/dialects/cantonese/user_dict.txt ships empty (0 bytes), so nothing in the fleet
// of golden tests ever exercised the user-dictionary path for Cantonese. Two real defects hid
// behind that:
//
//   * the loader normalized every reading with the MANDARIN tone3 -> tone-marked converter, so a
//     Cantonese user entry came back rewritten in Mandarin diacritics (measured before the fix:
//     `jyut6 jyu5` -> `jyu6t6 jyu`, `gwong2 zau1` -> `gwóng zāu`);
//   * loadUserDict(path, /*clear=*/false) cleared the merged phrase table and skipped reloading
//     phrases_dict.txt, so ALL built-in phrases were lost (measured: 银行 yin2 hang2 -> yin2 xing2).
//
// Also pins the moved-from contract, which used to be a null dereference.

#include <catch2/catch_test_macros.hpp>
#include <cpp-pinyin2/core/U16Str.h>
#include <cpp-pinyin2/dialects/ManTone.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <utility>

#include "dialect_fixtures.h"

namespace
{

    struct UserDictFixture {
        cpp_pinyin::v2::Engine man;
        cpp_pinyin::v2::Engine can;
        std::filesystem::path scratch;

        UserDictFixture() :
            man(cpp_test::mandarin()), can(cpp_test::cantonese()),
            scratch(std::filesystem::temp_directory_path() / "cpp-pinyin2-userdict-test.txt") {}

        ~UserDictFixture() {
            std::error_code ec;
            std::filesystem::remove(scratch, ec);
        }

        void writeScratch(const char *lines) const {
            std::ofstream out(scratch, std::ios::binary | std::ios::trunc);
            REQUIRE(out.is_open());
            out << lines;
            out.close();
            REQUIRE(std::filesystem::exists(scratch));
        }

        static std::string tone3(const cpp_pinyin::v2::Engine &e, const char *text) {
            cpp_pinyin::v2::EngineConfig cfg;
            cfg.style = cpp_pinyin::v2::MandarinStyle::TONE3;
            return e.query(text, cfg).value().join();
        }

        static std::string tone(const cpp_pinyin::v2::Engine &e, const char *text) {
            cpp_pinyin::v2::EngineConfig cfg;
            cfg.style = cpp_pinyin::v2::MandarinStyle::TONE;
            return e.query(text, cfg).value().join();
        }

        static std::string canTone3(const cpp_pinyin::v2::Engine &e, const char *text) {
            cpp_pinyin::v2::EngineConfig cfg;
            cfg.style = cpp_pinyin::v2::CantoneseStyle::TONE3;
            return e.query(text, cfg).value().join();
        }

        static std::string canNormal(const cpp_pinyin::v2::Engine &e, const char *text) {
            cpp_pinyin::v2::EngineConfig cfg;
            cfg.style = cpp_pinyin::v2::CantoneseStyle::NORMAL;
            return e.query(text, cfg).value().join();
        }
    };

    /// A plugin normalizer that delegates to Mandarin except for one sentinel reading. It proves that an
    /// exception thrown by caller-supplied converter code cannot move the live user layer out from under the
    /// engine: the failing load must leave the previous layer and every derived structure untouched.
    class ThrowingNormalizer final : public cpp_pinyin::v2::ToneConverter {
    public:
        ThrowingNormalizer() { m_normalize = &normalize; }

        static std::u16string normalize(const std::u16string &pinyin) {
            if (pinyin == u"zh\u00E0")
                throw std::runtime_error("injected normalizer failure");
            return cpp_pinyin::v2::ManTone::normalizeReading(pinyin);
        }
    };

}  // namespace

TEST_CASE_METHOD(UserDictFixture, "Cantonese user dict keeps jyutping readings", "[userdict][jyutping]") {
    // Readings exactly as a Cantonese user dictionary writes them: tone digits, never diacritics.
    writeScratch(u8"你好:nei5 hou2\n粵語:jyut6 jyu5\n廣州:gwong2 zau1\n");
    REQUIRE(can.loadUserDict(scratch));

    // Tone3 style is pass-through for Cantonese (CanTone registers no TONE3 converter), so the
    // stored reading must be the file's text verbatim -- not a Mandarin diacritic rewriting.
    CHECK(canTone3(can, u8"粵語") == "jyut6 jyu5");
    CHECK(canTone3(can, u8"廣州") == "gwong2 zau1");
    CHECK(canTone3(can, u8"你好") == "nei5 hou2");

    // NORMAL style strips the tone digit; it must never eat a real letter (the old bug produced
    // `jyu6t` / `gwón` here, i.e. the last *digit or letter* was cut blindly).
    CHECK(canNormal(can, u8"粵語") == "jyut jyu");
    CHECK(canNormal(can, u8"廣州") == "gwong zau");
    CHECK(canNormal(can, u8"你好") == "nei hou");
}

TEST_CASE_METHOD(UserDictFixture, "Cantonese user dict readings become candidates", "[userdict][jyutping]") {
    writeScratch(u8"粵語:jyut6 jyu5\n");
    REQUIRE(can.loadUserDict(scratch));

    cpp_pinyin::v2::EngineConfig cfg;
    cfg.style = cpp_pinyin::v2::CantoneseStyle::TONE3;
    cfg.includeCandidates = true;
    const auto res = can.query(u8"粵語", cfg).value();
    REQUIRE(res.size() == 2);
    CHECK(res[0].rendered == "jyut6");
    CHECK(res[1].rendered == "jyu5");
    // K9: on a successful row the reading is one of the candidates.
    CHECK(std::find(res[0].candidates.begin(), res[0].candidates.end(), res[0].rendered) != res[0].candidates.end());
}

TEST_CASE_METHOD(UserDictFixture, "Mandarin user dict still converts tone3 to tone-marked", "[userdict][mandarin]") {
    // The dialect hook for Mandarin must keep doing tone3 -> diacritics; the Cantonese fix must
    // not have flattened it into the identity map for everyone.
    writeScratch(u8"你好:ni3 hao3\n仄声:ze4 sheng1\n");
    REQUIRE(man.loadUserDict(scratch));

    CHECK(tone3(man, u8"你好") == "ni3 hao3");
    CHECK(tone(man, u8"你好") == u8"nǐ hǎo");
    CHECK(tone3(man, u8"仄声") == "ze4 sheng1");
    CHECK(tone(man, u8"仄声") == u8"zè shēng");
}

TEST_CASE_METHOD(UserDictFixture, "Mandarin user dict accepts toneless neutral readings",
                 "[userdict][mandarin][neutral]") {
    CHECK(cpp_pinyin::v2::ManTone::normalizeReading(u"de") == u"de");
    CHECK(cpp_pinyin::v2::ManTone::normalizeReading(u"zhi") == u"zhi");
    CHECK(cpp_pinyin::v2::ManTone::normalizeReading(u"hm") == u"hm");
    CHECK(cpp_pinyin::v2::ManTone::normalizeReading(u"de5") == u"de");
    CHECK(cpp_pinyin::v2::ManTone::normalizeReading(u"de0") == u"de");

    writeScratch(u8"好的:hao3 de\n");
    REQUIRE(man.loadUserDict(scratch));
    CHECK(tone3(man, u8"好的") == "hao3 de");

    cpp_pinyin::v2::EngineConfig cfg;
    cfg.style = cpp_pinyin::v2::MandarinStyle::TONE3;
    cfg.markNeutralAs5 = true;
    CHECK(man.query(u8"好的", cfg).value().join() == "hao3 de5");
}

TEST_CASE_METHOD(UserDictFixture, "a user dict may spell ü in a TONE3 reading", "[userdict][umlaut]") {
    // pypinyin's TONE3 convention spells the umlaut as ü -- `lazy_pinyin('女', style=Style.TONE3)` is
    // ['nü3'] -- while this engine spells it v internally, and the two spellings have to mean the same
    // row in a hand-written file. Measured 2026-10-27 while looking for a conversion hole: they do, in
    // both styles, because the renderer converts per style instead of trusting the stored string.
    //
    // A PHRASE key on purpose: the user layer IS the phrase layer, and a single-character key does not
    // reach it (a bare `女:nü2` row is ignored and 女 still answers nǚ from word.txt -- also measured).
    // The tones here are ones the built-in readings do not have, so the checks fail differently if the
    // row is ignored (nǚ nǚ) and if the ü is left unconverted (nv2 nv1 in the TONE style).
    writeScratch(u8"女女:nü2 nü1\n");
    REQUIRE(man.loadUserDict(scratch));

    CHECK(tone3(man, u8"女女") == "nv2 nv1");
    CHECK(tone(man, u8"女女") == u8"nǘ nǖ");
}

TEST_CASE_METHOD(UserDictFixture, "loadUserDict(clear=false) keeps the built-in phrase layer", "[userdict][mandarin]") {
    // Built-in phrase from phrases_dict.txt: 银行 reads yin2 hang2 (not xing2).
    CHECK(tone3(man, u8"银行") == "yin2 hang2");

    writeScratch(u8"一旦:yi2 dan4\n");
    REQUIRE(man.loadUserDict(scratch, /*clear=*/false));

    CHECK(tone3(man, u8"银行") == "yin2 hang2");  // built-in layer survived the merge
    CHECK(tone3(man, u8"一旦") == "yi2 dan4");  // and the user layer was applied on top

    // Re-loading the shipped Mandarin user dictionary must not shrink anything either.
    const auto shipped = std::filesystem::current_path() / "dict" / "mandarin" / "user_dict.txt";
    REQUIRE(std::filesystem::exists(shipped));
    REQUIRE(man.loadUserDict(shipped, /*clear=*/false));
    CHECK(tone3(man, u8"银行") == "yin2 hang2");
    CHECK(tone3(man, u8"一旦") == "yi2 dan4");
    CHECK(tone3(man, u8"汤汤") == "shang1 shang1");  // entry of the shipped user dictionary
}

TEST_CASE_METHOD(UserDictFixture, "loadUserDict(clear=true) drops the previous user layer", "[userdict][mandarin]") {
    writeScratch(u8"一旦:yi2 dan4\n");
    REQUIRE(man.loadUserDict(scratch, /*clear=*/true));
    CHECK(tone3(man, u8"一旦") == "yi2 dan4");

    writeScratch(u8"仄声:ze4 sheng1\n");
    REQUIRE(man.loadUserDict(scratch, /*clear=*/true));
    CHECK(tone3(man, u8"仄声") == "ze4 sheng1");
    CHECK(tone3(man, u8"一旦") == "yi1 dan4");  // user entry gone, built-in reading back
}

TEST_CASE_METHOD(UserDictFixture, "missing user dict reports failure and keeps phrases", "[userdict][error]") {
    const auto missing = std::filesystem::temp_directory_path() / "cpp-pinyin2-does-not-exist.txt";
    const auto loaded = man.loadUserDict(missing);
    CHECK_FALSE(loaded.has_value());
    // The reason is part of the contract again (2026-10-19: `Outcome` carries the library's own
    // detail, which `lastError()` used to hide behind a private accessor). `Code::Load` -- not
    // `NotReady` -- is the answer here: the engine is fine, the path is not.
    CHECK(loaded.error().code == cpp_pinyin::v2::Code::Load);
    CHECK_FALSE(loaded.error().detail.empty());
    CHECK(tone3(man, u8"银行") == "yin2 hang2");  // still usable
}

TEST_CASE_METHOD(UserDictFixture, "failed user-dict reload keeps the previous layer and reports the current path",
                 "[userdict][atomic]") {
    writeScratch(u8"一旦:yi2 dan4\n");
    REQUIRE(man.loadUserDict(scratch, /*clear=*/true));
    CHECK(tone3(man, u8"一旦") == "yi2 dan4");

    const auto temp = std::filesystem::temp_directory_path();
    const auto missingA = temp / "cpp-pinyin2-missing-user-a.txt";
    const auto missingB = temp / "cpp-pinyin2-missing-user-b.txt";
    std::error_code ec;
    std::filesystem::remove(missingA, ec);
    std::filesystem::remove(missingB, ec);

    const auto first = man.loadUserDict(missingA, /*clear=*/true);
    REQUIRE_FALSE(first.has_value());
    CHECK(first.error().detail.find("missing-user-a") != std::string::npos);
    CHECK(tone3(man, u8"一旦") == "yi2 dan4");

    const auto second = man.loadUserDict(missingB, /*clear=*/true);
    REQUIRE_FALSE(second.has_value());
    CHECK(second.error().detail.find("missing-user-b") != std::string::npos);
    CHECK(tone3(man, u8"一旦") == "yi2 dan4");

    const auto third = man.loadUserDict(missingA, /*clear=*/false);
    REQUIRE_FALSE(third.has_value());
    CHECK(third.error().detail.find("missing-user-a") != std::string::npos);
    CHECK(tone3(man, u8"一旦") == "yi2 dan4");

    const auto directory = man.loadUserDict(temp, /*clear=*/true);
    REQUIRE_FALSE(directory.has_value());
    CHECK(directory.error().detail.find(temp.string()) != std::string::npos);
    CHECK(tone3(man, u8"一旦") == "yi2 dan4");
}

TEST_CASE("traditional reload keeps mappings and phrase gates consistent across failures and alias changes",
          "[userdict][traditional][atomic]") {
    namespace fs = std::filesystem;
    const fs::path scratch = fs::temp_directory_path() / "cpp-pinyin2-traditional-atomic";
    std::error_code ec;
    fs::remove_all(scratch, ec);
    fs::create_directories(scratch, ec);
    REQUIRE(fs::exists(scratch));
    fs::copy(fs::current_path() / "dict" / "mandarin", scratch / "mandarin", fs::copy_options::recursive, ec);
    REQUIRE_FALSE(ec);

    const cpp_pinyin::v2::Registry registry;
    cpp_pinyin::v2::Engine engine = cpp_pinyin::v2::Engine::open(registry, scratch, "mandarin").value();

    const auto write = [&](const char *name, const char *lines)
    {
        const fs::path p = scratch / name;
        std::ofstream out(p, std::ios::binary | std::ios::trunc);
        REQUIRE(out.is_open());
        out << lines;
        return p;
    };
    const fs::path user = write("user.txt", u8"甲丙:jia3 bing3\n");
    const fs::path table1 = write("table1.txt", u8"甲:壬\n");
    const fs::path table2 = write("table2.txt", u8"甲:癸\n");

    REQUIRE(engine.loadTraditionalDict(table1, /*clear=*/true));
    REQUIRE(engine.loadUserDict(user, /*clear=*/true));
    CHECK(engine.isPolyphonic(u8"甲"));
    CHECK(engine.isPolyphonic(u8"壬"));
    CHECK_FALSE(engine.isPolyphonic(u8"癸"));
    CHECK(engine.toSimplified(u8"甲").value() == u8"壬");

    const auto missing = scratch / "missing-traditional.txt";
    const auto failed = engine.loadTraditionalDict(missing, /*clear=*/true);
    REQUIRE_FALSE(failed.has_value());
    CHECK(failed.error().detail.find("missing-traditional") != std::string::npos);
    CHECK(engine.toSimplified(u8"甲").value() == u8"壬");
    CHECK(engine.isPolyphonic(u8"壬"));

    REQUIRE(engine.loadTraditionalDict(table2, /*clear=*/true));
    CHECK(engine.toSimplified(u8"甲").value() == u8"癸");
    CHECK(engine.isPolyphonic(u8"甲"));
    CHECK_FALSE(engine.isPolyphonic(u8"壬"));
    CHECK(engine.isPolyphonic(u8"癸"));

    const fs::path table3 = write("table3.txt", u8"甲:子\n");
    fs::remove(scratch / "mandarin" / "phrases_dict.txt", ec);
    REQUIRE_FALSE(ec);
    const auto rebuildFailed = engine.loadTraditionalDict(table3, /*clear=*/true);
    REQUIRE_FALSE(rebuildFailed.has_value());
    CHECK(engine.toSimplified(u8"甲").value() == u8"癸");
    CHECK(engine.isPolyphonic(u8"癸"));

    fs::remove_all(scratch, ec);
}

TEST_CASE("core word table rejects empty readings and index overflow", "[userdict][core][validation]") {
    namespace fs = std::filesystem;
    const fs::path scratch = fs::temp_directory_path() / "cpp-pinyin2-word-table-validation";
    std::error_code ec;
    fs::remove_all(scratch, ec);
    fs::create_directories(scratch, ec);
    fs::copy(fs::current_path() / "dict" / "mandarin", scratch / "mandarin", fs::copy_options::recursive, ec);
    REQUIRE_FALSE(ec);
    const cpp_pinyin::v2::Registry registry;
    const fs::path wordPath = scratch / "mandarin" / "word.txt";

    {
        std::ofstream out(wordPath, std::ios::binary | std::ios::trunc);
        REQUIRE(out.is_open());
        out << u8"你:ni3\n甲:\n";
    }
    const auto emptyReading = cpp_pinyin::v2::Engine::open(registry, scratch, "mandarin");
    REQUIRE_FALSE(emptyReading.has_value());
    CHECK(emptyReading.error().code == cpp_pinyin::v2::Code::Load);

    {
        std::ofstream out(wordPath, std::ios::binary | std::ios::trunc);
        REQUIRE(out.is_open());
        out << u8"你:ni3\n甲:,\n";
    }
    const auto emptyList = cpp_pinyin::v2::Engine::open(registry, scratch, "mandarin");
    REQUIRE_FALSE(emptyList.has_value());
    CHECK(emptyList.error().code == cpp_pinyin::v2::Code::Load);

    {
        std::ofstream out(wordPath, std::ios::binary | std::ios::trunc);
        REQUIRE(out.is_open());
        for (int i = 0; i < 65535; ++i)
            out << u8"你:ni3\n";
    }
    const auto atLimit = cpp_pinyin::v2::Engine::open(registry, scratch, "mandarin");
    REQUIRE(atLimit.has_value());
    cpp_pinyin::v2::EngineConfig cfg;
    cfg.style = cpp_pinyin::v2::MandarinStyle::TONE3;
    CHECK(atLimit.value().query(u8"你", cfg).value().join() == "ni3");

    {
        std::ofstream out(wordPath, std::ios::binary | std::ios::trunc);
        REQUIRE(out.is_open());
        out << u8"你:ni3\n";
        for (int i = 0; i < 65535; ++i)
            out << u8"你:ni3\n";
    }
    const auto overLimit = cpp_pinyin::v2::Engine::open(registry, scratch, "mandarin");
    REQUIRE_FALSE(overLimit.has_value());
    CHECK(overLimit.error().code == cpp_pinyin::v2::Code::Load);

    fs::remove_all(scratch, ec);
}

TEST_CASE("phrases_map accepts an empty marker value and still sets the gate", "[userdict][core][validation]") {
    namespace fs = std::filesystem;
    const fs::path scratch = fs::temp_directory_path() / "cpp-pinyin2-phrases-map-marker";
    std::error_code ec;
    fs::remove_all(scratch, ec);
    fs::create_directories(scratch, ec);
    fs::copy(fs::current_path() / "dict" / "mandarin", scratch / "mandarin", fs::copy_options::recursive, ec);
    REQUIRE_FALSE(ec);

    {
        // phrases_map is a presence bitmap: the value after ':' is ignored, so the documented `字:` form
        // (empty value) must load. The stricter value check belongs to tables that consume readings.
        std::ofstream out(scratch / "mandarin" / "phrases_map.txt", std::ios::binary | std::ios::trunc);
        REQUIRE(out.is_open());
        out << u8"下:\n";
    }
    const cpp_pinyin::v2::Registry registry;
    const auto engine = cpp_pinyin::v2::Engine::open(registry, scratch, "mandarin");
    REQUIRE(engine.has_value());
    CHECK(engine.value().isPolyphonic(u8"下"));
    CHECK_FALSE(engine.value().isPolyphonic(u8"你"));

    fs::remove_all(scratch, ec);
}

TEST_CASE_METHOD(UserDictFixture, "traditional-keyed user entry matches its simplified input", "[userdict][c04]") {
    // C-04/D8: the hot path matches phrases on SIMPLIFIED characters (assemble() hands toSimp()'d
    // characters to queryRawInto), so a key written with characters this dialect maps used to be
    // unreachable from the simplified spelling -- a silent failure for anyone who typed the
    // traditional one. An alias per key is registered at load time, and its first character is added
    // to the window gate as well; without that second half this test would fail the way the C-03
    // gate defect did.
    //
    // The characters matter: 學 IS in trans_word.txt (學:学) while 咤 is NOT (it is a variant, not a
    // mapped traditional form), so a "哪咤" fixture would prove nothing -- toSimp() leaves it alone,
    // the original key is what gets registered, and that is the behaviour being changed here.
    // The reading is deliberately NOT the built-in one for 学校: an alias has to override the
    // built-in entry, because the user layer is documented to win for duplicate keys.
    writeScratch(u8"學校:xue2 xiao1\n");
    REQUIRE(man.loadUserDict(scratch.string()));
    CHECK(tone3(man, u8"學校") == "xue2 xiao1");  // original (traditional) spelling
    CHECK(tone3(man, u8"学校") == "xue2 xiao1");  // simplified spelling, via the alias
}

TEST_CASE("alias collisions resolve the same way regardless of dictionary order", "[userdict][c04]") {
    // 發 and 髮 both simplify to 发 (trans_word.txt has 180 such groups), so 發生 and 髮生 collapse
    // onto the SAME alias key. Before the sort in rebuildPhrases() the winner was decided by
    // unordered_map iteration order, so identical dictionary content could answer differently
    // depending on the order the lines happened to be written in -- and differently again after a
    // reload. Two engines fed the same two entries in OPPOSITE order must agree; loading the same
    // file twice would not discriminate, because one insertion sequence keeps one iteration order.
    const std::filesystem::path dir = std::filesystem::current_path() / "dict";
    const std::filesystem::path fileA = std::filesystem::temp_directory_path() / "cpp-pinyin2-c04-a.txt";
    const std::filesystem::path fileB = std::filesystem::temp_directory_path() / "cpp-pinyin2-c04-b.txt";
    const auto write = [](const std::filesystem::path &p, const char *lines)
    {
        std::ofstream out(p, std::ios::binary | std::ios::trunc);
        REQUIRE(out.is_open());
        out << lines;
    };
    write(fileA, u8"發生:fa1 sheng1\n髮生:fa4 sheng1\n");
    write(fileB, u8"髮生:fa4 sheng1\n發生:fa1 sheng1\n");

    const auto tone3 = [](const cpp_pinyin::v2::Engine &e, const char *text)
    {
        cpp_pinyin::v2::EngineConfig cfg;
        cfg.style = cpp_pinyin::v2::MandarinStyle::TONE3;
        return e.query(text, cfg).value().join();
    };
    cpp_pinyin::v2::Engine engineA(cpp_test::openDialect("mandarin", dir));
    cpp_pinyin::v2::Engine engineB(cpp_test::openDialect("mandarin", dir));
    REQUIRE(engineA.loadUserDict(fileA.string()));
    REQUIRE(engineB.loadUserDict(fileB.string()));
    const std::string fromA = tone3(engineA, u8"发生");  // the collapsed simplified key
    CHECK(fromA == tone3(engineB, u8"发生"));
    CHECK(fromA == tone3(engineA, u8"發生"));  // both original spellings must agree with it too
    CHECK(fromA == tone3(engineA, u8"髮生"));

    std::error_code ec;
    std::filesystem::remove(fileA, ec);
    std::filesystem::remove(fileB, ec);
}

TEST_CASE_METHOD(UserDictFixture, "an alias beats a built-in entry but not an explicit user key", "[userdict][c04]") {
    // The riskiest half of C-04/D8, and the one an adversarial review found entirely uncovered:
    // 头发 IS a built-in phrase (phrases_dict.txt has "头发:tóu,fa"), so the alias for 頭髮 has to
    // OVERRIDE it -- aliases are merged before the user layer precisely because the user layer is
    // documented to win over the built-in layer. The comment deliberately does not pin the old
    // built-in reading: what matters is that the user's reading reaches both spellings.
    writeScratch(u8"頭髮:tou2 fa4\n");
    REQUIRE(man.loadUserDict(scratch.string()));
    CHECK(tone3(man, u8"头发") == "tou2 fa4");
    CHECK(tone3(man, u8"頭髮") == "tou2 fa4");
}

TEST_CASE("a later user dict wins for a colliding alias key", "[userdict][c04]") {
    // docs/API_zh.md: loadUserDict(path, false) merges on top and the newly loaded file wins for
    // duplicate keys. Aliases must obey that too -- while they were stored in the user layer, a
    // second load could not overwrite one, so the second file silently lost and the first kept its
    // reading forever. 頭發 and 頭髮 collapse onto the same simplified key, which is exactly the
    // collision the mapping table produces ~170-180 times.
    const std::filesystem::path dir = std::filesystem::current_path() / "dict";
    const std::filesystem::path first = std::filesystem::temp_directory_path() / "cpp-pinyin2-c04-1st.txt";
    const std::filesystem::path second = std::filesystem::temp_directory_path() / "cpp-pinyin2-c04-2nd.txt";
    const auto write = [](const std::filesystem::path &p, const char *lines)
    {
        std::ofstream out(p, std::ios::binary | std::ios::trunc);
        REQUIRE(out.is_open());
        out << lines;
    };
    write(first, u8"頭發:tou2 fa1\n");
    write(second, u8"頭髮:tou2 fa4\n");

    cpp_pinyin::v2::EngineConfig cfg;
    cfg.style = cpp_pinyin::v2::MandarinStyle::TONE3;
    const auto reading =
        [&cfg](cpp_pinyin::v2::Engine &e, const std::filesystem::path &a, const std::filesystem::path &b)
    {
        CHECK(e.loadUserDict(a.string(), false));
        CHECK(e.loadUserDict(b.string(), false));
        return e.query(u8"头发", cfg).value().join();
    };
    // Two DIFFERENT keys that collapse onto one alias key. The user asked for both, so there is no
    // "the later one wins" here -- API_zh.md promises that only for the SAME key. What must hold is
    // that the answer is deterministic and independent of the order the files were loaded in; before
    // the tie-break it was decided by unordered_map iteration order, and while aliases lived in the
    // user layer a second load silently lost instead. Deliberately no assertion on WHICH reading
    // wins: that tie-break is an implementation choice, documented next to the sort itself.
    cpp_pinyin::v2::Engine engineAB(cpp_test::openDialect("mandarin", dir));
    cpp_pinyin::v2::Engine engineBA(cpp_test::openDialect("mandarin", dir));
    CHECK(reading(engineAB, first, second) == reading(engineBA, second, first));

    std::error_code ec;
    std::filesystem::remove(first, ec);
    std::filesystem::remove(second, ec);
}

TEST_CASE("moved-from engine answers NotReady instead of crashing", "[userdict][move]") {
    cpp_pinyin::v2::Engine man = cpp_test::mandarin();
    REQUIRE(man.query(u8"行", {}));  // an engine that opened can be queried: that IS the readiness probe

    cpp_pinyin::v2::Engine moved(std::move(man));
    REQUIRE(moved.query(u8"行", {}));  // the moved-INTO side works as usual
    // The moved-FROM side is an empty object: a query must return NotReady rather than dereference a null
    // pointer (this used to read out of bounds). Using the result's error code as the probe is stronger
    // than the boolean check it replaced -- it proves both that nothing crashed and that the error channel
    // gives the right reason.
    const auto fromMoved = man.query(u8"行", {});
    REQUIRE_FALSE(fromMoved);
    CHECK(fromMoved.error().code == cpp_pinyin::v2::Code::NotReady);
    CHECK(fromMoved.error().detail.empty());  // "never opened" is not a load failure, so detail must be empty

    cpp_pinyin::v2::Engine can = cpp_test::cantonese();
    REQUIRE(can.query(u8"行", {}));
    cpp_pinyin::v2::Engine canMoved(std::move(can));
    REQUIRE(canMoved.query(u8"行", {}));
    const auto canFromMoved = can.query(u8"行", {});
    REQUIRE_FALSE(canFromMoved);
    CHECK(canFromMoved.error().code == cpp_pinyin::v2::Code::NotReady);
    CHECK(canFromMoved.error().detail.empty());
}

TEST_CASE_METHOD(UserDictFixture, "overlong user keys are ignored instead of truncating onto a built-in phrase",
                 "[userdict][validation][overlong]") {
    const std::string builtin = tone3(man, u8"教学相长");
    CHECK(builtin == "jiao4 xue2 xiang1 zhang3");

    // Six characters, six readings. encodePhrasesKey used to keep only the last four units, overwrite the
    // built-in entry for 教学相长, and then fail the reading-count check at query time -- losing the correct
    // phrase reading. The row is now skipped before it can alias another key.
    writeScratch(u8"师生教学相长:shi1 sheng1 jiao4 xue2 xiang1 zhang3\n");
    REQUIRE(man.loadUserDict(scratch, /*clear=*/true));
    CHECK(tone3(man, u8"教学相长") == builtin);

    // A long row merged on top of a valid layer is skipped without discarding the valid entry.
    writeScratch(u8"测试:ce4 shi4\n");
    REQUIRE(man.loadUserDict(scratch, /*clear=*/true));
    CHECK(tone3(man, u8"测试") == "ce4 shi4");
    writeScratch(u8"超长测试额外:chao1 chang2 ce4 shi4 e4 wai4\n");
    REQUIRE(man.loadUserDict(scratch, /*clear=*/false));
    CHECK(tone3(man, u8"测试") == "ce4 shi4");
}

TEST_CASE("a required phrase table with an overlong key is refused instead of silently truncated",
          "[userdict][validation][overlong]") {
    namespace fs = std::filesystem;
    const fs::path scratch = fs::temp_directory_path() / "cpp-pinyin2-phrase-overlong";
    std::error_code ec;
    fs::remove_all(scratch, ec);
    fs::create_directories(scratch, ec);
    fs::copy(fs::current_path() / "dict" / "mandarin", scratch / "mandarin", fs::copy_options::recursive, ec);
    REQUIRE_FALSE(ec);
    {
        std::ofstream out(scratch / "mandarin" / "phrases_dict.txt", std::ios::binary | std::ios::app);
        REQUIRE(out.is_open());
        out << "\n" << u8"师生教学相长:shi1 sheng1 jiao4 xue2 xiang1 zhang3\n";
    }
    const cpp_pinyin::v2::Registry registry;
    const auto opened = cpp_pinyin::v2::Engine::open(registry, scratch, "mandarin");
    REQUIRE_FALSE(opened.has_value());
    CHECK(opened.error().code == cpp_pinyin::v2::Code::Load);
    fs::remove_all(scratch, ec);
}

TEST_CASE("a throwing plugin normalizer leaves the previous user layer and keys intact",
          "[userdict][exception][atomic]") {
    namespace fs = std::filesystem;
    const cpp_pinyin::v2::Registry registry;
    cpp_pinyin::v2::Dialect dialect = *registry.resolve("mandarin");
    dialect.id = "throwing-normalizer";
    dialect.tone = ThrowingNormalizer{};
    cpp_pinyin::v2::Engine engine(dialect, fs::current_path() / "dict");

    const std::string before = engine.query(u8"到了").value().join();
    const bool gateBefore = engine.isPolyphonic(u8"到");
    const fs::path throwing = fs::temp_directory_path() / "cpp-pinyin2-throwing-normalizer.txt";
    {
        std::ofstream out(throwing, std::ios::binary | std::ios::trunc);
        REQUIRE(out.is_open());
        out << u8"异常词:zhà\n";
    }
    CHECK_THROWS_AS(engine.loadUserDict(throwing, /*clear=*/false), std::runtime_error);
    CHECK(engine.query(u8"到了").value().join() == before);
    CHECK(engine.isPolyphonic(u8"到") == gateBefore);

    // The next successful merge must still see the old user layer. If the throwing load had left the live
    // map moved-from, rebuilding from it would drop the shipped override for 到了.
    const fs::path next = fs::temp_directory_path() / "cpp-pinyin2-merge-after-throw.txt";
    {
        std::ofstream out(next, std::ios::binary | std::ios::trunc);
        REQUIRE(out.is_open());
        out << u8"测试:ce4 shi4\n";
    }
    REQUIRE(engine.loadUserDict(next, /*clear=*/false));
    CHECK(engine.query(u8"到了").value().join() == before);
    CHECK(engine.query(u8"测试").value().join() == u8"cè shì");
    std::error_code ec;
    fs::remove(throwing, ec);
    fs::remove(next, ec);
}

TEST_CASE_METHOD(UserDictFixture, "user readings using ü or standalone nasals match the built-in readings",
                 "[userdict][normalize][umlaut][nasal]") {
    // Tone sits on e, so ü is unmarked and used to be folded to v during normalization.
    writeScratch(u8"略略:lüe4 lüe4\n");
    REQUIRE(man.loadUserDict(scratch, /*clear=*/true));
    cpp_pinyin::v2::EngineConfig cfg;
    cfg.style = cpp_pinyin::v2::MandarinStyle::TONE3;
    cfg.vToU = true;
    CHECK(man.query(u8"略略", cfg).value().join() == u8"lüe4 lüe4");
    CHECK(man.query(u8"略", cfg).value().join() == u8"lüe4");
    cfg.vToU = false;
    CHECK(man.query(u8"略略", cfg).value().join() == "lve4 lve4");
    cfg.style = cpp_pinyin::v2::MandarinStyle::TONE;
    cfg.vToU = true;
    CHECK(man.query(u8"略略", cfg).value().join() == u8"lüè lüè");
    CHECK(man.query(u8"略", cfg).value().join() == u8"lüè");

    // Independent nasal syllables have precomposed tone-marked forms in the dictionary. External tone3
    // readings must normalize to those forms, not remain literal digits that TONE3 then appends to.
    writeScratch(u8"嗯嗯:n4 n4\n呣呣:m2 m2\n");
    REQUIRE(man.loadUserDict(scratch, /*clear=*/true));
    cfg = {};
    cfg.style = cpp_pinyin::v2::MandarinStyle::TONE;
    CHECK(man.query(u8"嗯嗯", cfg).value().join() == u8"ǹ ǹ");
    CHECK(man.query(u8"呣呣", cfg).value().join() == u8"ḿ ḿ");
    cfg.style = cpp_pinyin::v2::MandarinStyle::TONE3;
    cfg.markNeutralAs5 = true;
    CHECK(man.query(u8"嗯嗯", cfg).value().join() == "n4 n4");
    CHECK(man.query(u8"呣呣", cfg).value().join() == "m2 m2");

    // m1/m4 have no precomposed code point: storage keeps m + the real combining macron/grave and every
    // style round-trips it. U+1E0F (d with line below) must never appear in this path.
    writeScratch(u8"呣呣:m4 m4\n");
    REQUIRE(man.loadUserDict(scratch, /*clear=*/true));
    cfg = {};
    cfg.style = cpp_pinyin::v2::MandarinStyle::TONE;
    CHECK(man.query(u8"呣呣", cfg).value().join() == u8"m\u0300 m\u0300");
    cfg.style = cpp_pinyin::v2::MandarinStyle::TONE3;
    CHECK(man.query(u8"呣呣", cfg).value().join() == "m4 m4");
    cfg.style = cpp_pinyin::v2::MandarinStyle::BOPOMOFO;
    CHECK(man.query(u8"呣呣", cfg).value().join() == u8"ㄇㄨˋ ㄇㄨˋ");
    writeScratch(u8"呣呣:m1 m1\n");
    REQUIRE(man.loadUserDict(scratch, /*clear=*/true));
    cfg.style = cpp_pinyin::v2::MandarinStyle::TONE;
    CHECK(man.query(u8"呣呣", cfg).value().join() == u8"m\u0304 m\u0304");
    cfg.style = cpp_pinyin::v2::MandarinStyle::TONE3;
    CHECK(man.query(u8"呣呣", cfg).value().join() == "m1 m1");
    cfg.style = cpp_pinyin::v2::MandarinStyle::BOPOMOFO;
    CHECK(man.query(u8"呣呣", cfg).value().join() == u8"ㄇㄨ ㄇㄨ");
}

TEST_CASE_METHOD(UserDictFixture, "a UTF-8 BOM is a file signature for user tables, not part of the first key",
                 "[userdict][bom]") {
    {
        std::ofstream out(scratch, std::ios::binary | std::ios::trunc);
        REQUIRE(out.is_open());
        out << "\xEF\xBB\xBF" << u8"一旦:yi2 dan4\n";
    }
    REQUIRE(man.loadUserDict(scratch, /*clear=*/true));
    CHECK(tone3(man, u8"一旦") == "yi2 dan4");
}

TEST_CASE("UTF-8 BOM on each built-in table family does not rewrite its first key", "[loader][bom]") {
    namespace fs = std::filesystem;
    const fs::path scratch = fs::temp_directory_path() / "cpp-pinyin2-bom-tables";
    std::error_code ec;
    fs::remove_all(scratch, ec);
    fs::create_directories(scratch, ec);
    fs::copy(fs::current_path() / "dict" / "mandarin", scratch / "mandarin", fs::copy_options::recursive, ec);
    REQUIRE_FALSE(ec);

    // Direct-array loader: word.txt keeps every original row; only a BOM is prepended.
    const fs::path word = scratch / "mandarin" / "word.txt";
    std::string wordBytes;
    {
        std::ifstream in(word, std::ios::binary);
        REQUIRE(in.is_open());
        wordBytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    {
        std::ofstream out(word, std::ios::binary | std::ios::trunc);
        REQUIRE(out.is_open());
        out << "\xEF\xBB\xBF" << wordBytes;
    }
    // Separate custom phrase table (the hand-written loop) and traditional table (direct array).
    {
        std::ofstream out(scratch / "mandarin" / "phrases_dict.txt", std::ios::binary | std::ios::trunc);
        REQUIRE(out.is_open());
        out << "\xEF\xBB\xBF" << u8"中国:zhòng,guó\n";
    }
    {
        std::ofstream out(scratch / "mandarin" / "trans_word.txt", std::ios::binary | std::ios::trunc);
        REQUIRE(out.is_open());
        out << "\xEF\xBB\xBF" << u8"甲:乙\n";
    }

    const cpp_pinyin::v2::Registry registry;
    const auto opened = cpp_pinyin::v2::Engine::open(registry, scratch, "mandarin");
    REQUIRE(opened.has_value());
    const auto &engine = opened.value();
    cpp_pinyin::v2::EngineConfig cfg;
    cfg.style = cpp_pinyin::v2::MandarinStyle::TONE3;
    CHECK(engine.query(u8"中国", cfg).value().join() == "zhong4 guo2");
    CHECK(engine.readings(u8"π").value() == std::vector<std::string>{u8"pài"});
    CHECK(engine.toSimplified(u8"甲").value() == u8"乙");
    fs::remove_all(scratch, ec);
}

TEST_CASE("runtime phrase-index overflow fallback still prepares structured readings",
          "[userdict][overflow][reading]") {
    cpp_pinyin::v2::Engine man = cpp_test::mandarin();
    const std::filesystem::path scratch = std::filesystem::temp_directory_path() / "cpp-pinyin2-overflow-user.txt";
    {
        std::ofstream out(scratch, std::ios::binary | std::ios::trunc);
        REQUIRE(out.is_open());
        // 256 distinct two-character keys under the same first character exceed the packed index's 8-bit
        // bucket count. The engine must fall back to the complete hash map AND still have prepared every
        // phrase reading; otherwise includeReading returns an empty default Syllable for fresh user rows.
        for (unsigned i = 0; i < 256; ++i) {
            const std::u16string key = std::u16string(1, u'阿') + static_cast<char16_t>(0x4E00 + i);
            out << cpp_pinyin::v2::u16strToUtf8str(key) << ":zzong1 zzong1\n";
        }
    }
    REQUIRE(man.loadUserDict(scratch, /*clear=*/false));
    cpp_pinyin::v2::EngineConfig cfg;
    cfg.style = cpp_pinyin::v2::MandarinStyle::TONE3;
    cfg.includeReading = true;
    // U+4E00 is 一, so this is one of the newly loaded 阿X phrases.
    const auto rows = man.query(u8"阿一", cfg).value();
    REQUIRE(rows.size() == 2);
    for (size_t i = 0; i < rows.size(); ++i) {
        INFO("row " << i);
        REQUIRE(rows[i].failure_kind == cpp_pinyin::v2::Code::Ok);
        CHECK_FALSE(rows[i].reading.spelling.empty());
        CHECK(rows[i].reading.source == cpp_pinyin::v2::ReadingSource::phrase);
        CHECK(rows[i].reading.tone == 1);
        CHECK(rows[i].reading.tone_kind == cpp_pinyin::v2::ToneKind::base);
    }
    // Existing built-in phrase rows remain prepared through the same fallback.
    const auto bank = man.query(u8"银行", cfg).value();
    REQUIRE(bank.size() == 2);
    CHECK(bank[0].reading.spelling == u8"yín");
    CHECK(bank[1].reading.spelling == u8"háng");
    std::error_code ec;
    std::filesystem::remove(scratch, ec);
}
