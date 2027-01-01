// D3 (docs/DECISIONS.md section 4.1): a build with CPP_PINYIN2_EMBED_DICTS carries the
// tables itself, so a host may pass a dictionary root that does not exist -- the single-file deployment case
// (one .exe, an AppImage, a Unity/UE plugin, a mobile bundle).
//
// Two halves, and both matter:
//   * the embedded build MUST work with no resource directory at all (otherwise the feature is decoration);
//   * a build without the tables MUST still refuse, so this test cannot quietly turn into "everything works".
// The preprocessor picks a half from the macro the library publishes; in a non-embedded build the second one
// is compiled and the first is not a test at all.

#include <catch_amalgamated.hpp>

#include <cpp-pinyin2/core/Engine.h>
#include <cpp-pinyin2/ext/Registry.h>

#include <filesystem>
#include <fstream>
#include <string>

namespace
{
    /// A root that cannot exist: the test must not depend on a path someone forgot to clean up.
    std::filesystem::path absentRoot() {
        std::error_code ec;
        const std::filesystem::path root =
            std::filesystem::temp_directory_path(ec) / "cpp-pinyin2-embedded-absent-root";
        if (!ec)
            std::filesystem::remove_all(root, ec);
        return root;
    }
}  // namespace

#ifdef CPP_PINYIN2_EMBED_DICTS

TEST_CASE("D3: an embedded build opens with no dictionary root on disk", "[embed][engine]") {
    const cpp_pinyin::v2::Registry registry;
    const std::filesystem::path root = absentRoot();
    REQUIRE_FALSE(std::filesystem::exists(root));

    const cpp_pinyin::v2::Outcome<cpp_pinyin::v2::Engine> opened =
        cpp_pinyin::v2::Engine::open(registry, root, "mandarin");
    REQUIRE(opened.has_value());

    const cpp_pinyin::v2::Outcome<cpp_pinyin::v2::Result> result = opened.value().query("中国");
    REQUIRE(result.has_value());
    CHECK(result.value().join() == "zhōng guó");
}

TEST_CASE("D3: the embedded build serves both dialects", "[embed][engine]") {
    const cpp_pinyin::v2::Registry registry;
    const std::filesystem::path root = absentRoot();
    for (const char *dialect : {"mandarin", "cantonese"}) {
        const cpp_pinyin::v2::Outcome<cpp_pinyin::v2::Engine> opened =
            cpp_pinyin::v2::Engine::open(registry, root, dialect);
        REQUIRE(opened.has_value());
        CHECK(opened.value().query("你好").has_value());
    }
}

TEST_CASE("D3: embedded build carries the shipped user-dictionary overrides", "[embed][engine][userdict]") {
    // 澄清, 汤汤 and 到了 are overridden by data/dialects/mandarin/user_dict.txt. The four required tables
    // always took the embedded fallback; the optional user table used to be probed on disk only, so an
    // embedded engine silently read 澄 as deng4 and 汤汤/到了 from the built-in layer instead of matching
    // the distributed data. Compare every case with an engine opened from the real disk tables.
    const cpp_pinyin::v2::Registry registry;
    const std::filesystem::path root = absentRoot();
    REQUIRE_FALSE(std::filesystem::exists(root));
    const auto embedded = cpp_pinyin::v2::Engine::open(registry, root, "mandarin").value();
    const auto onDisk =
        cpp_pinyin::v2::Engine::open(registry, std::filesystem::current_path() / "dict", "mandarin").value();
    cpp_pinyin::v2::EngineConfig cfg;
    cfg.style = cpp_pinyin::v2::MandarinStyle::TONE3;
    const char *const phrases[] = {u8"澄清", u8"汤汤", u8"到了"};
    for (const char *phrase : phrases) {
        const std::string expected = onDisk.query(phrase, cfg).value().join();
        INFO("phrase=" << phrase);
        CHECK(embedded.query(phrase, cfg).value().join() == expected);
    }
    CHECK(embedded.query(u8"澄清", cfg).value().join() == "cheng2 qing1");
    CHECK(embedded.query(u8"汤汤", cfg).value().join() == "shang1 shang1");
    CHECK(embedded.query(u8"到了", cfg).value().join() == "dao4 le1");
}

TEST_CASE("D3: a real on-disk dialect directory without user_dict stays an empty user layer",
          "[embed][engine][userdict]") {
    namespace fs = std::filesystem;
    const fs::path root = fs::temp_directory_path() / "cpp-pinyin2-embedded-real-dir";
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root, ec);
    fs::copy(fs::current_path() / "dict" / "mandarin", root / "mandarin", fs::copy_options::recursive, ec);
    REQUIRE_FALSE(ec);
    fs::remove(root / "mandarin" / "user_dict.txt", ec);
    REQUIRE_FALSE(ec);

    const cpp_pinyin::v2::Registry registry;
    cpp_pinyin::v2::EngineConfig cfg;
    cfg.style = cpp_pinyin::v2::MandarinStyle::TONE3;
    {
        const auto real = cpp_pinyin::v2::Engine::open(registry, root, "mandarin").value();
        // Required tables are the real disk ones; optional user_dict is absent, so no embedded user layer
        // from a possibly different generation may be mixed in.
        CHECK(real.query(u8"澄清", cfg).value().join() == "deng4 qing1");
        CHECK(real.query(u8"汤汤", cfg).value().join() == "tang1 tang1");
        CHECK(real.query(u8"到了", cfg).value().join() == "dao4 liao3");
    }
    {
        std::ofstream out(root / "mandarin" / "user_dict.txt", std::ios::binary | std::ios::trunc);
        REQUIRE(out.is_open());
        out << u8"澄清:ce4 qing1\n";
    }
    {
        const auto real = cpp_pinyin::v2::Engine::open(registry, root, "mandarin").value();
        CHECK(real.query(u8"澄清", cfg).value().join() == "ce4 qing1");
        CHECK(real.query(u8"汤汤", cfg).value().join() == "tang1 tang1");
        CHECK(real.query(u8"到了", cfg).value().join() == "dao4 liao3");
    }
    fs::remove_all(root, ec);
}

#else

TEST_CASE("D3: a build without embedded tables refuses a root that does not exist", "[embed][engine]") {
    // The counterpart of the case above. Without it, "an embedded build works" could be satisfied by a library
    // that silently invented dictionaries in every configuration.
    const cpp_pinyin::v2::Registry registry;
    const std::filesystem::path root = absentRoot();
    const cpp_pinyin::v2::Outcome<cpp_pinyin::v2::Engine> opened =
        cpp_pinyin::v2::Engine::open(registry, root, "mandarin");
    REQUIRE_FALSE(opened.has_value());
    CHECK(opened.error().code == cpp_pinyin::v2::Code::Load);
}

#endif
