// R13 (docs/STABILITY.md section 4.5): a dialect directory states the data format it was written in, and the
// engine checks that marker BEFORE it reads any table. The load-bearing case is the third: a directory with
// no marker is v1 heritage plain text and must still load -- hand-built dictionaries are not expected to
// grow one.
//
// The channel is this repository's usual one (test_engine_dialect.cpp): `open` returns an `Outcome`, and a
// refusal is `has_value() == false` with `error().code` / `error().detail`. Nothing here relies on an
// exception and nothing loads a full dictionary -- a directory with a marker but no tables fails later, in
// the layer that reads tables. The two refusal cases REQUIRE the marker wording, not merely "an error
// happened": an earlier draft asserted on exceptions, this path threw none, and the cases measured nothing.
// A directory the engine never opens fails loudly.

#include <catch_amalgamated.hpp>

#include <cpp-pinyin2/core/Engine.h>
#include <cpp-pinyin2/core/Types.h>
#include <cpp-pinyin2/ext/Registry.h>

#include <filesystem>
#include <fstream>
#include <string>

namespace
{

    /// The engine resolves the dialect subdirectory as `effectiveSubdir` -- the dialect id when the dialect
    /// declares no `dictSubDir` -- so the fixtures below live under `mandarin/`.
    struct Scratch {
        std::filesystem::path root;

        Scratch() {
            static int counter = 0;
            root = std::filesystem::temp_directory_path() / ("cpp-pinyin2-format-" + std::to_string(++counter));
            std::error_code ec;
            std::filesystem::remove_all(root, ec);
            std::filesystem::create_directories(root / "mandarin");
        }

        ~Scratch() {
            std::error_code ec;
            std::filesystem::remove_all(root, ec);
        }

        void marker(const std::string &text) const { std::ofstream(root / "mandarin" / "format.txt") << text; }

        void dialectJson() const { std::ofstream(root / "mandarin" / "dialect.json") << "{}\n"; }

        /// A manifest that declares a library floor, as the generator writes it.
        void dialectJsonMin(const std::string &version) const {
            std::ofstream(root / "mandarin" / "dialect.json")
                << "{\n    \"id\":  \"mandarin\",\n    \"min_library\":  \"" << version << "\"\n}\n";
        }

        void dialectJsonRaw(const std::string &text) const {
            std::ofstream(root / "mandarin" / "dialect.json") << text;
        }

        /// The `detail` of a refusal, or an empty string when `open` succeeded.
        std::string detail() const {
            const cpp_pinyin::v2::Registry registry;
            const cpp_pinyin::v2::Outcome<cpp_pinyin::v2::Engine> opened =
                cpp_pinyin::v2::Engine::open(registry, root, "mandarin");
            return opened.has_value() ? std::string{} : opened.error().detail;
        }

        /// The `Code` of a refusal, or `Code::Ok` when `open` succeeded.
        cpp_pinyin::v2::Code code() const {
            const cpp_pinyin::v2::Registry registry;
            const cpp_pinyin::v2::Outcome<cpp_pinyin::v2::Engine> opened =
                cpp_pinyin::v2::Engine::open(registry, root, "mandarin");
            return opened.has_value() ? cpp_pinyin::v2::Code::Ok : opened.error().code;
        }
    };

    constexpr const char *kMarkerWording = "format marker";

}  // namespace

TEST_CASE("R13: the dialect directory states the data format it was written in", "[dict-format]") {
    SECTION("a supported marker is accepted by the check") {
        Scratch scratch;
        scratch.marker("2\n");
        CHECK(scratch.detail().find(kMarkerWording) == std::string::npos);
    }

    SECTION("a marker newer than the supported one is refused, naming value and limit") {
        Scratch scratch;
        scratch.marker("3\n");
        const std::string detail = scratch.detail();
        REQUIRE(detail.find(kMarkerWording) != std::string::npos);
        CHECK(detail.find("mandarin") != std::string::npos);  // which directory
        CHECK(detail.find("3") != std::string::npos);  // what it found
        CHECK(detail.find("2") != std::string::npos);  // what this library supports
    }

    SECTION("a marker that is not a number is refused") {
        Scratch scratch;
        scratch.marker("v2\n");
        const std::string detail = scratch.detail();
        REQUIRE(detail.find(kMarkerWording) != std::string::npos);
        CHECK(detail.find("not a number") != std::string::npos);
    }

    SECTION("a directory carrying dialect.json but no marker is refused") {
        Scratch scratch;
        scratch.dialectJson();
        const std::string detail = scratch.detail();
        REQUIRE(detail.find(kMarkerWording) != std::string::npos);
        CHECK(detail.find("dialect.json") != std::string::npos);
    }

    SECTION("a directory with neither marker nor dialect.json is v1 heritage and passes the check") {
        Scratch scratch;
        CHECK(scratch.detail().find(kMarkerWording) == std::string::npos);
    }
}

TEST_CASE("D4: a manifest may declare the library version its data needs", "[dict-format]") {
    // The code matters as much as the wording: a host reading `error().code` must be able to tell
    // "upgrade the library" from "the data is broken" without parsing English.
    SECTION("a floor at or below this library is accepted") {
        Scratch scratch;
        scratch.marker("2\n");
        scratch.dialectJsonMin("1.0.0");
        // Not `Code::Ok`: the fixture carries no tables, so the LOAD stage after this check still fails.
        // What is being asserted is that the floor added no refusal of its own.
        CHECK(scratch.code() != cpp_pinyin::v2::Code::DictIncompatible);
        CHECK(scratch.detail().find("requires library") == std::string::npos);
    }

    SECTION("a floor above this library is refused with its OWN code, naming both versions") {
        Scratch scratch;
        scratch.marker("2\n");
        scratch.dialectJsonMin("99.0.0");
        REQUIRE(scratch.code() == cpp_pinyin::v2::Code::DictIncompatible);
        const std::string detail = scratch.detail();
        CHECK(detail.find("99.0.0") != std::string::npos);  // what the data asks for
        CHECK(detail.find("requires library") != std::string::npos);
    }

    SECTION("a manifest with no floor makes no claim (hand-built directories stay usable)") {
        Scratch scratch;
        scratch.marker("2\n");
        scratch.dialectJson();  // "{}"
        CHECK(scratch.code() != cpp_pinyin::v2::Code::DictIncompatible);
        CHECK(scratch.detail().find("requires library") == std::string::npos);
    }

    SECTION("a floor that is not a version is a LOAD failure, not an incompatibility") {
        Scratch scratch;
        scratch.marker("2\n");
        scratch.dialectJsonMin("next release");
        REQUIRE(scratch.code() == cpp_pinyin::v2::Code::Load);
        CHECK(scratch.detail().find("not a version") != std::string::npos);
    }

    SECTION("a non-string min_library is malformed, not silently treated as no requirement") {
        for (const char *value : {"99.0", "null", "true", "[2]"}) {
            Scratch scratch;
            scratch.marker("2\n");
            scratch.dialectJsonRaw(std::string("{\"id\":\"mandarin\",\"min_library\":") + value + "}");
            INFO("min_library value=" << value);
            REQUIRE(scratch.code() == cpp_pinyin::v2::Code::Load);
            CHECK(scratch.detail().find("min_library") != std::string::npos);
            CHECK(scratch.detail().find("not a valid string") != std::string::npos);
        }
    }

    SECTION("the key name quoted inside another string is not the member") {
        Scratch scratch;
        scratch.marker("2\n");
        scratch.dialectJsonRaw("{\"id\":\"mandarin\",\"note\":\"see \\\"min_library\\\": \\\"99.0.0\\\"\"}");
        // The manifest check accepts this (no real member); only the later table open fails in this fixture.
        const std::string detail = scratch.detail();
        CHECK(detail.find("min_library") == std::string::npos);
        CHECK(detail.find("requires library") == std::string::npos);
    }

    SECTION("an escaped decoy string does not hide the real member") {
        Scratch scratch;
        scratch.marker("2\n");
        scratch.dialectJsonRaw(
            "{\"id\":\"mandarin\",\"note\":\"\\\"min_library\\\":\\\"1.0.0\\\"\",\"min_library\":\"99.0.0\"}");
        REQUIRE(scratch.code() == cpp_pinyin::v2::Code::DictIncompatible);
        CHECK(scratch.detail().find("99.0.0") != std::string::npos);
    }

    SECTION("JSON unicode escapes are decoded for the key and the version value") {
        {
            Scratch scratch;
            scratch.marker("2\n");
            // "\u006din_library" is the escaped spelling of min_library.
            scratch.dialectJsonRaw("{\"id\":\"mandarin\",\"\\u006din_library\":\"99.0.0\"}");
            REQUIRE(scratch.code() == cpp_pinyin::v2::Code::DictIncompatible);
            CHECK(scratch.detail().find("99.0.0") != std::string::npos);
        }
        {
            Scratch scratch;
            scratch.marker("2\n");
            // Escaped digits decode to 99.0.0 and must still trip the gate.
            scratch.dialectJsonRaw("{\"id\":\"mandarin\",\"min_library\":\"\\u00399.0.\\u0030\"}");
            REQUIRE(scratch.code() == cpp_pinyin::v2::Code::DictIncompatible);
            CHECK(scratch.detail().find("99.0.0") != std::string::npos);
        }
        {
            Scratch scratch;
            scratch.marker("2\n");
            // Escaped digits in an acceptable version decode to 2.0.0; the manifest check must accept it
            // (the fixture still fails later because it has no tables, but not because of min_library).
            scratch.dialectJsonRaw("{\"id\":\"mandarin\",\"min_library\":\"2.\\u0030.\\u0030\"}");
            const std::string detail = scratch.detail();
            CHECK(detail.find("min_library") == std::string::npos);
            CHECK(detail.find("requires library") == std::string::npos);
        }
    }

    SECTION("only a top-level min_library member participates") {
        {
            Scratch scratch;
            scratch.marker("2\n");
            // A nested object's same-named key is data, even if it is not a version.
            scratch.dialectJsonRaw(
                "{\"id\":\"mandarin\",\"meta\":{\"min_library\":\"not-a-version\"},\"list\":[1,true,null,\"x\"]}");
            const std::string detail = scratch.detail();
            CHECK(detail.find("min_library") == std::string::npos);
            CHECK(detail.find("requires library") == std::string::npos);
        }
        {
            Scratch scratch;
            scratch.marker("2\n");
            // A low decoy nested first must neither hide nor replace the real top-level high requirement.
            scratch.dialectJsonRaw(
                "{\"nested\":{\"min_library\":\"1.0.0\"},\"min_library\":\"99.0.0\",\"after\":[{\"x\":0}]}");
            REQUIRE(scratch.code() == cpp_pinyin::v2::Code::DictIncompatible);
            CHECK(scratch.detail().find("99.0.0") != std::string::npos);
        }
    }

    SECTION("malformed JSON and duplicate min_library are refused") {
        for (const char *bad : {
                 "{\"id\":\"mandarin\",\"min_library\":\"99.0.0\"",  // missing brace
                 "{\"id\":\"mandarin\" \"min_library\":\"99.0.0\"}",  // missing comma
                 "{\"id\":\"mandarin\",\"min_library\":\"99.0.0\"} trailing",  // trailing garbage
                 "{\"id\":\"mandarin\",\"min_library\":\"1.0.0\",\"min_library\":\"9.0\"}",  // duplicate
                 "{\"id\":\"mandarin\",\"min_library\":\"2.0.0\",}",  // trailing comma
                 "{\"id\":\"mandarin\",\"n\":01}",  // invalid number
                 "{\"id\":\"mandarin\",\"s\":\"\\uD800\"}",  // lone surrogate
             }) {
            Scratch scratch;
            scratch.marker("2\n");
            scratch.dialectJsonRaw(bad);
            INFO("manifest=" << bad);
            REQUIRE(scratch.code() == cpp_pinyin::v2::Code::Load);
            CHECK(scratch.detail().find("min_library") != std::string::npos);
        }
    }

    SECTION("legitimate nested JSON values are skipped without false positives") {
        Scratch scratch;
        scratch.marker("2\n");
        scratch.dialectJsonRaw(
            "{\"id\":\"mandarin\",\"note\":\"min_library \\\" 99.0.0\",\"meta\":{\"a\":[1,-2.5e+3,true,false,null],"
            "\"empty\":{},\"arr\":[]},\"min_library\":\"2.0.0\"}");
        const std::string detail = scratch.detail();
        CHECK(detail.find("min_library") == std::string::npos);
        CHECK(detail.find("requires library") == std::string::npos);
    }
}
