// Multi-dimensional Mandarin accuracy regressions.
//
// Three independent, data-driven layers complement the sentence-level corpus accuracy gate:
//   1. every stored Mandarin reading x every style x vToU/markNeutralAs5 (the 23-column oracle matrix);
//   2. a held-out complex-phrase golden set (polyphones, neutral/erhua, ü finals, long classical lines)
//      across TONE, NORMAL, TONE2+neutral5 and TONE3;
//   3. every BMP traditional->simplified mapping: both spellings must reach the same reading, readings
//      list and candidates.
// The fixtures are static TSV files in tests/data/verified, so the whole batch is a single file read per
// test and deterministic assertions (no Python/pypinyin at test runtime).
#include <catch2/catch_test_macros.hpp>

#include <cpp-pinyin2/core/Engine.h>
#include <cpp-pinyin2/core/U16Str.h>
#include <cpp-pinyin2/dialects/ManTone.h>

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

#include "dialect_fixtures.h"

namespace
{
    std::vector<std::string> splitTabs(const std::string &line) {
        std::vector<std::string> fields;
        std::size_t start = 0;
        for (;;) {
            const std::size_t tab = line.find('\t', start);
            fields.push_back(line.substr(start, tab == std::string::npos ? std::string::npos : tab - start));
            if (tab == std::string::npos)
                return fields;
            start = tab + 1;
        }
    }

    std::vector<std::string> readFixture(const char *relative) {
        std::ifstream in(std::filesystem::path("verified") / relative, std::ios::binary);
        REQUIRE(in.is_open());
        std::vector<std::string> rows;
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            if (line.empty() || line.front() == '#')
                continue;
            rows.push_back(std::move(line));
        }
        return rows;
    }
}  // namespace

TEST_CASE("Mandarin full inventory: 1561 readings x 23 style/flag outputs match the pypinyin oracle",
          "[accuracy][matrix][mandarin][batch]") {
    using cpp_pinyin::v2::ManTone;
    const std::vector<std::string> rows = readFixture("mandarin_style_matrix.tsv");
    REQUIRE(rows.size() == 1562);  // one column-name header + 1561 distinct stored readings
    CHECK(rows.front().rfind("reading\t", 0) == 0);

    std::size_t checked_rows = 0;
    for (std::size_t r = 1; r < rows.size(); ++r) {
        const std::vector<std::string> fields = splitTabs(rows[r]);
        REQUIRE(fields.size() == 24);
        const std::u16string p = cpp_pinyin::v2::utf8strToU16str(fields[0]);
        std::vector<std::string> got;
        got.reserve(23);
        const auto add = [&got](const std::u16string &value) { got.push_back(cpp_pinyin::v2::u16strToUtf8str(value)); };

        add(ManTone::toneToNormal(p, false, false));
        add(ManTone::toneToNormal(p, true, false));
        add(ManTone::toneToTone(p, false, false));
        add(ManTone::toneToTone(p, true, false));
        add(ManTone::toneToFirstLetter(p, false, false));
        add(ManTone::toneToFirstLetter(p, true, false));
        for (const bool v : {false, true})
            for (const bool n : {false, true})
                add(ManTone::toneToTone2(p, v, n));
        add(ManTone::toneToBopomofo(p));
        add(ManTone::toneToInitials(p, false, false));
        add(ManTone::toneToInitials(p, true, true));
        add(ManTone::toneToFinals(p, false, false));
        add(ManTone::toneToFinals(p, true, false));
        for (const bool v : {false, true})
            for (const bool n : {false, true})
                add(ManTone::toneToFinals3(p, v, n));
        for (const bool v : {false, true})
            for (const bool n : {false, true})
                add(ManTone::toneToTone3(p, v, n));
        REQUIRE(got.size() == 23);

        for (std::size_t col = 0; col < got.size(); ++col) {
            INFO("reading=" << fields[0] << " column=" << (col + 1) << " expected=" << fields[col + 1]
                            << " got=" << got[col]);
            CHECK(got[col] == fields[col + 1]);
        }
        ++checked_rows;
    }
    REQUIRE(checked_rows == 1561);
}

TEST_CASE("Held-out complex Mandarin phrases stay accurate across four rendering styles",
          "[accuracy][complex][mandarin][golden][batch]") {
    const std::vector<std::string> rows = readFixture("mandarin_complex_golden.tsv");
    REQUIRE(rows.size() == 332);
    cpp_pinyin::v2::Engine man = cpp_test::mandarin();

    struct StyleColumn {
        int style;
        bool neutral5;
        std::size_t column;
        const char *name;
    };
    const StyleColumn styles[] = {
        {1, false, 2, "TONE"},
        {0, false, 3, "NORMAL"},
        {2, true, 4, "TONE2+neutral5"},
        {8, false, 5, "TONE3"},
    };

    std::map<std::string, std::size_t> perCategory;
    for (const std::string &row : rows) {
        const std::vector<std::string> fields = splitTabs(row);
        REQUIRE(fields.size() == 6);
        const std::string &category = fields[0];
        const std::string &text = fields[1];
        const std::size_t characters = cpp_pinyin::v2::utf8strToU16str(text).size();
        ++perCategory[category];
        for (const StyleColumn &sc : styles) {
            cpp_pinyin::v2::EngineConfig cfg;
            cfg.style = sc.style;
            cfg.markNeutralAs5 = sc.neutral5;
            cfg.includeReading = sc.style == 8;
            const auto outcome = man.query(text, cfg);
            INFO("category=" << category << " text=" << text << " style=" << sc.name);
            REQUIRE(outcome.has_value());
            const cpp_pinyin::v2::Result &result = outcome.value();
            CHECK(result.size() == characters);
            for (std::size_t i = 0; i < result.size(); ++i) {
                INFO("row=" << i);
                CHECK(result[i].failure_kind == cpp_pinyin::v2::Code::Ok);
                if (sc.style == 8) {
                    CHECK_FALSE(result[i].reading.spelling.empty());
                    CHECK(result[i].reading.tone_kind == cpp_pinyin::v2::ToneKind::base);
                    CHECK((result[i].reading.source == cpp_pinyin::v2::ReadingSource::dictionary ||
                           result[i].reading.source == cpp_pinyin::v2::ReadingSource::phrase));
                }
            }
            CHECK(result.join(" ") == fields[sc.column]);
        }
    }
    CHECK(perCategory["polyphone"] == 192);
    CHECK(perCategory["neutral_erhua"] == 28);
    CHECK(perCategory["umlaut_finals"] == 70);
    CHECK(perCategory["classical_long"] == 42);
}

TEST_CASE("Adjudicated disagreements correct the pypinyin oracle without hiding engine defects",
          "[accuracy][complex][mandarin][adjudicated][batch]") {
    // The 110 curated items where pypinyin 0.55 initially disagreed were read one by one. Eighty are NOT
    // engine defects: 57 use standard neutral-tone readings absent from pypinyin's dictionary, 13 follow
    // the documented TONE+vToU=false spelling, 9 are pypinyin lexical/context mistakes and one checks the
    // deliberately lexical default before opt-in sandhi. This fixture freezes those corrected expectations;
    // the remaining 30 (library dictionary defects, genuinely optional neutral readings, erhua
    // representations, ambiguous contexts and accepted pronunciation variants) are intentionally not
    // asserted as single-valued goldens and are recorded in the adjudication report.
    const std::vector<std::string> rows = readFixture("mandarin_complex_adjudicated.tsv");
    REQUIRE(rows.size() == 80);
    cpp_pinyin::v2::Engine man = cpp_test::mandarin();
    std::map<std::string, std::size_t> perBasis;
    struct StyleColumn {
        int style;
        bool neutral5;
        std::size_t column;
    };
    const StyleColumn styles[] = {{1, false, 3}, {0, false, 4}, {2, true, 5}, {8, false, 6}};
    for (const std::string &row : rows) {
        const std::vector<std::string> fields = splitTabs(row);
        REQUIRE(fields.size() == 7);
        ++perBasis[fields[0]];
        for (const StyleColumn &sc : styles) {
            cpp_pinyin::v2::EngineConfig cfg;
            cfg.style = sc.style;
            cfg.markNeutralAs5 = sc.neutral5;
            const auto outcome = man.query(fields[2], cfg);
            INFO("basis=" << fields[0] << " text=" << fields[2] << " style=" << sc.style);
            REQUIRE(outcome.has_value());
            CHECK(outcome.value().size() == cpp_pinyin::v2::utf8strToU16str(fields[2]).size());
            CHECK(outcome.value().join(" ") == fields[sc.column]);
            for (const cpp_pinyin::v2::Segment &segment : outcome.value())
                CHECK(segment.failure_kind == cpp_pinyin::v2::Code::Ok);
        }
    }
    CHECK(perBasis["neutral_tone_lexicon"] == 57);
    CHECK(perBasis["contract_vToU"] == 13);
    CHECK(perBasis["oracle_wrong"] == 9);
    CHECK(perBasis["explicit_sandhi_mode"] == 1);
}

TEST_CASE("Every BMP traditional character follows its simplified spelling to identical readings",
          "[accuracy][traditional][mandarin][batch]") {
    const std::filesystem::path table = std::filesystem::current_path() / "dict" / "mandarin" / "trans_word.txt";
    std::ifstream in(table, std::ios::binary);
    REQUIRE(in.is_open());
    cpp_pinyin::v2::Engine man = cpp_test::mandarin();
    cpp_pinyin::v2::EngineConfig cfg;
    cfg.style = cpp_pinyin::v2::MandarinStyle::TONE3;

    // The source table contains alternative simplified forms for the same traditional character; the
    // direct-array loader assigns in file order, so the LAST row is the effective mapping. Collapse first
    // instead of asserting every historic alternative (doing that compared earlier rows with the final map).
    std::size_t mappings = 0;
    std::unordered_map<std::string, std::string> effective;
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (line.empty())
            continue;
        const std::size_t colon = line.find(':');
        REQUIRE(colon != std::string::npos);
        ++mappings;
        effective[line.substr(0, colon)] = line.substr(colon + 1);
    }
    CHECK(mappings == 6110);
    CHECK(effective.size() == 3476);

    std::size_t bmpPairs = 0;
    std::size_t supported = 0;
    for (const auto &[traditional, simplified] : effective) {
        if (cpp_pinyin::v2::utf8strToU16str(traditional).size() != 1 ||
            cpp_pinyin::v2::utf8strToU16str(simplified).size() != 1)
            continue;  // the direct-indexed trans table is BMP code-unit keyed by contract
        ++bmpPairs;
        const auto simplifiedOutcome = man.query(simplified, cfg);
        if (!simplifiedOutcome.has_value() || simplifiedOutcome.value().empty() ||
            simplifiedOutcome.value()[0].failure_kind != cpp_pinyin::v2::Code::Ok)
            continue;
        ++supported;
        const auto traditionalOutcome = man.query(traditional, cfg);
        INFO("traditional=" << traditional << " simplified=" << simplified);
        REQUIRE(traditionalOutcome.has_value());
        const cpp_pinyin::v2::Result &tradResult = traditionalOutcome.value();
        const cpp_pinyin::v2::Result &simpResult = simplifiedOutcome.value();
        REQUIRE(tradResult.size() == 1);
        CHECK(tradResult[0].failure_kind == cpp_pinyin::v2::Code::Ok);
        CHECK(tradResult[0].rendered == simpResult[0].rendered);
        CHECK(tradResult[0].candidates == simpResult[0].candidates);
        CHECK(man.readings(traditional, cfg).value() == man.readings(simplified, cfg).value());
        CHECK(man.toSimplified(traditional).value() == simplified);
    }
    // Frozen sizes reflect the shipped raw/effective tables; the supported subset may grow if word.txt
    // gains coverage, but must never silently collapse into a vacuous handful of rows.
    CHECK(bmpPairs == 2997);
    CHECK(supported > 2500);
}
