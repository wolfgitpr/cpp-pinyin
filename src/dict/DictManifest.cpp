#include "dict/DictManifest.h"

#include "EmbeddedTables.h"

#include <array>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <string_view>

namespace cpp_pinyin::v2
{
    namespace detail
    {
        namespace
        {
            // "1.2.3" -> {1,2,3}. Missing trailing components count as 0, so "2" and "2.0.0" make the same
            // claim. Anything else (letters, an empty component, a fourth component) is not a version.
            bool parseVersion(std::string_view text, std::array<int, 3> &out) {
                out = {0, 0, 0};
                int index = 0;
                int value = -1;  // -1 = this component has no digit yet
                for (const char c : text) {
                    if (c == '.') {
                        if (value < 0 || index == 2)
                            return false;
                        out[static_cast<std::size_t>(index++)] = value;
                        value = -1;
                        continue;
                    }
                    if (c < '0' || c > '9')
                        return false;
                    value = (value < 0 ? 0 : value) * 10 + (c - '0');
                    if (value > 1000000)  // absurd component: refuse instead of overflowing
                        return false;
                }
                if (value < 0)
                    return false;
                out[static_cast<std::size_t>(index)] = value;
                return true;
            }

            enum class MinScan { absent, found, invalid };

            // A small strict JSON reader for dialect.json. The manifest is still produced by a generator,
            // but hand-written dialects are accepted too, and a substring scan got every one of these wrong:
            // escaped member names/digits, nested objects containing the same key, trailing commas and
            // truncated documents. Only the top-level "min_library" string is consumed; the rest is
            // validated and skipped. The grammar implemented is RFC 8259 minus the need to materialise
            // arbitrary Unicode text beyond decoding valid escapes for the one string we retain.
            struct JsonReader {
                const std::string &text;
                std::size_t i = 0;

                void ws() noexcept {
                    while (i < text.size() && (text[i] == ' ' || text[i] == '\t' || text[i] == '\r' || text[i] == '\n'))
                        ++i;
                }

                bool take(const char c) noexcept {
                    if (i < text.size() && text[i] == c) {
                        ++i;
                        return true;
                    }
                    return false;
                }

                static int hex(const char c) noexcept {
                    if (c >= '0' && c <= '9')
                        return c - '0';
                    if (c >= 'a' && c <= 'f')
                        return c - 'a' + 10;
                    if (c >= 'A' && c <= 'F')
                        return c - 'A' + 10;
                    return -1;
                }

                bool hex4(std::uint32_t &out) noexcept {
                    if (i + 4 > text.size())
                        return false;
                    out = 0;
                    for (std::size_t k = 0; k < 4; ++k) {
                        const int value = hex(text[i + k]);
                        if (value < 0)
                            return false;
                        out = (out << 4) | static_cast<std::uint32_t>(value);
                    }
                    i += 4;
                    return true;
                }

                static void appendUtf8(std::string &out, const std::uint32_t cp) {
                    if (cp <= 0x7F) {
                        out.push_back(static_cast<char>(cp));
                    } else if (cp <= 0x7FF) {
                        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
                        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                    } else if (cp <= 0xFFFF) {
                        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
                        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                    } else {
                        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
                        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
                        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                    }
                }

                bool parseString(std::string &out) {
                    out.clear();
                    if (!take('"'))
                        return false;
                    while (i < text.size()) {
                        const unsigned char c = static_cast<unsigned char>(text[i++]);
                        if (c == '"')
                            return true;
                        if (c < 0x20)
                            return false;
                        if (c != '\\') {
                            out.push_back(static_cast<char>(c));
                            continue;
                        }
                        if (i >= text.size())
                            return false;
                        const char esc = text[i++];
                        switch (esc) {
                        case '"':
                            out.push_back('"');
                            break;
                        case '\\':
                            out.push_back('\\');
                            break;
                        case '/':
                            out.push_back('/');
                            break;
                        case 'b':
                            out.push_back('\b');
                            break;
                        case 'f':
                            out.push_back('\f');
                            break;
                        case 'n':
                            out.push_back('\n');
                            break;
                        case 'r':
                            out.push_back('\r');
                            break;
                        case 't':
                            out.push_back('\t');
                            break;
                        case 'u':
                            {
                                std::uint32_t cp = 0;
                                if (!hex4(cp))
                                    return false;
                                if (cp >= 0xD800 && cp <= 0xDBFF) {
                                    if (i + 2 > text.size() || text[i] != '\\' || text[i + 1] != 'u')
                                        return false;
                                    i += 2;
                                    std::uint32_t low = 0;
                                    if (!hex4(low) || low < 0xDC00 || low > 0xDFFF)
                                        return false;
                                    cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                                } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                                    return false;
                                }
                                appendUtf8(out, cp);
                                break;
                            }
                        default:
                            return false;
                        }
                    }
                    return false;
                }

                bool skipNumber() noexcept {
                    if (take('-') && i >= text.size())
                        return false;
                    if (i >= text.size())
                        return false;
                    if (take('0')) {
                        // A leading zero cannot be followed by another integer digit.
                        if (i < text.size() && text[i] >= '0' && text[i] <= '9')
                            return false;
                    } else if (text[i] >= '1' && text[i] <= '9') {
                        while (i < text.size() && text[i] >= '0' && text[i] <= '9')
                            ++i;
                    } else {
                        return false;
                    }
                    if (take('.')) {
                        if (i >= text.size() || text[i] < '0' || text[i] > '9')
                            return false;
                        while (i < text.size() && text[i] >= '0' && text[i] <= '9')
                            ++i;
                    }
                    if (i < text.size() && (text[i] == 'e' || text[i] == 'E')) {
                        ++i;
                        if (i < text.size() && (text[i] == '+' || text[i] == '-'))
                            ++i;
                        if (i >= text.size() || text[i] < '0' || text[i] > '9')
                            return false;
                        while (i < text.size() && text[i] >= '0' && text[i] <= '9')
                            ++i;
                    }
                    return true;
                }

                bool skipValue(const unsigned depth) {
                    if (depth > 64)
                        return false;
                    ws();
                    if (i >= text.size())
                        return false;
                    const char c = text[i];
                    if (c == '"') {
                        std::string ignored;
                        return parseString(ignored);
                    }
                    if (c == '{') {
                        ++i;
                        ws();
                        if (take('}'))
                            return true;
                        for (;;) {
                            ws();
                            if (i >= text.size() || text[i] != '"')
                                return false;
                            std::string key;
                            if (!parseString(key))
                                return false;
                            ws();
                            if (!take(':') || !skipValue(depth + 1))
                                return false;
                            ws();
                            if (take(','))
                                continue;
                            return take('}');
                        }
                    }
                    if (c == '[') {
                        ++i;
                        ws();
                        if (take(']'))
                            return true;
                        for (;;) {
                            if (!skipValue(depth + 1))
                                return false;
                            ws();
                            if (take(','))
                                continue;
                            return take(']');
                        }
                    }
                    if (c == '-' || (c >= '0' && c <= '9'))
                        return skipNumber();
                    for (const std::string_view literal :
                         {std::string_view("true"), std::string_view("false"), std::string_view("null")}) {
                        if (text.compare(i, literal.size(), literal) == 0) {
                            i += literal.size();
                            return true;
                        }
                    }
                    return false;
                }
            };

            // Read exactly the top-level "min_library" member. Valid escaped keys/digits are decoded;
            // same-named members inside nested objects and string values are skipped as data.
            MinScan readMinLibraryText(const std::string &text, std::string &out) {
                JsonReader r{text};
                if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
                    static_cast<unsigned char>(text[1]) == 0xBB && static_cast<unsigned char>(text[2]) == 0xBF)
                    r.i = 3;
                r.ws();
                if (!r.take('{'))
                    return MinScan::invalid;
                r.ws();
                if (r.take('}')) {
                    r.ws();
                    return r.i == text.size() ? MinScan::absent : MinScan::invalid;
                }
                bool found = false;
                for (;;) {
                    r.ws();
                    if (r.i >= text.size() || text[r.i] != '"')
                        return MinScan::invalid;
                    std::string key;
                    if (!r.parseString(key))
                        return MinScan::invalid;
                    r.ws();
                    if (!r.take(':'))
                        return MinScan::invalid;
                    r.ws();
                    if (key == "min_library") {
                        if (found || r.i >= text.size() || text[r.i] != '"' || !r.parseString(out))
                            return MinScan::invalid;
                        found = true;
                    } else if (!r.skipValue(1)) {
                        return MinScan::invalid;
                    }
                    r.ws();
                    if (r.take(',')) {
                        r.ws();
                        if (r.i < text.size() && text[r.i] == '}')
                            return MinScan::invalid;  // trailing comma
                        continue;
                    }
                    if (r.take('}'))
                        break;
                    return MinScan::invalid;
                }
                r.ws();
                if (r.i != text.size())
                    return MinScan::invalid;
                return found ? MinScan::found : MinScan::absent;
            }

            ManifestCheck formatCheck(const std::string &rawFirstLine, const std::filesystem::path &dir,
                                      int supportedFormat) {
                std::string text = rawFirstLine;
                while (!text.empty() && (text.back() == '\r' || text.back() == ' ' || text.back() == '\t'))
                    text.pop_back();
                if (text.empty() || text.find_first_not_of("0123456789") != std::string::npos)
                    return {Code::Load,
                            "dictionary format marker in " + dir.string() + " is not a number: found '" + text +
                                "', supported data format: " + std::to_string(supportedFormat)};
                // Digits only, so "newer than supported" is decided without parsing: a single digit above the
                // supported one, or any multi-digit number.
                if (text.size() > 1 || text[0] > static_cast<char>('0' + supportedFormat))
                    return {Code::Load,
                            "dictionary format marker in " + dir.string() + " declares data format " + text +
                                ", newer than this library supports (" + std::to_string(supportedFormat) + ")"};
                return {};
            }

            std::string firstLine(std::string_view bytes) {
                const std::size_t newline = bytes.find('\n');
                return std::string(bytes.substr(0, newline == std::string_view::npos ? bytes.size() : newline));
            }
        }  // namespace

        ManifestCheck checkDictManifest(const std::filesystem::path &dictDir, const std::filesystem::path &subdir,
                                        int supportedFormat, std::string_view libraryVersion) {
            const std::filesystem::path dir = dictDir / subdir;
            std::error_code ec;
            const std::filesystem::file_status dirStatus = std::filesystem::status(dir, ec);
            const bool absentDir = ec == std::errc::no_such_file_or_directory || ec == std::errc::not_a_directory;
            if (ec && !absentDir)
                return {};  // let the table opener report the unreadable path; never fall back past a real error
            const bool onDiskDir = std::filesystem::is_directory(dirStatus);
            if (!onDiskDir && std::filesystem::exists(dirStatus))
                return {};  // a non-directory at this path is reported by the layer that opens the tables

            bool checkMinLibrary = !libraryVersion.empty();
            std::string minLibrary;
            bool haveMinLibrary = false;

            if (onDiskDir) {
                std::ifstream marker(dir / "format.txt");
                if (!marker.is_open()) {
                    std::error_code manifestEc;
                    const bool hasManifest = std::filesystem::exists(dir / "dialect.json", manifestEc);
                    if (manifestEc && manifestEc != std::errc::no_such_file_or_directory)
                        return {Code::Load, "cannot inspect dictionary manifest in " + dir.string()};
                    if (hasManifest)
                        return {Code::Load,
                                "dictionary format marker is missing in " + dir.string() +
                                    ": a directory carrying dialect.json is written by the generator and must carry "
                                    "format.txt (supported data format: " +
                                    std::to_string(supportedFormat) + ")"};
                    return {};
                }
                std::string first;
                std::getline(marker, first);
                if (ManifestCheck format = formatCheck(first, dir, supportedFormat); !format.detail.empty())
                    return format;

                // EMPTY TABLES ARE A LOAD FAILURE, NOT AN EMPTY DICTIONARY. Only word.txt is required to be
                // non-empty: it is the one table a usable dictionary cannot do without, while phrase tables
                // are legitimately small in a minimal dialect.
                {
                    const std::filesystem::path words = dir / "word.txt";
                    std::error_code sizeEc;
                    const auto bytes = std::filesystem::file_size(words, sizeEc);
                    if (!sizeEc && bytes == 0)
                        return {Code::Load,
                                "dictionary in " + dir.string() +
                                    " has a zero-byte word.txt: the marker says this generation is complete, so an "
                                    "empty table means the data was truncated, not that the dialect has no readings"};
                }

                if (checkMinLibrary) {
                    std::error_code manifestEc;
                    const bool hasManifest = std::filesystem::exists(dir / "dialect.json", manifestEc);
                    if (manifestEc && manifestEc != std::errc::no_such_file_or_directory)
                        return {Code::Load, "cannot inspect dictionary manifest in " + dir.string()};
                    if (hasManifest) {
                        std::ifstream in(dir / "dialect.json", std::ios::binary);
                        if (!in.is_open())
                            return {Code::Load, "cannot read dictionary manifest " + (dir / "dialect.json").string()};
                        const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
                        const MinScan scan = readMinLibraryText(text, minLibrary);
                        if (scan == MinScan::invalid)
                            return {Code::Load,
                                    "dialect.json's min_library in " + dir.string() +
                                        " is not a valid string member of the manifest"};
                        haveMinLibrary = scan == MinScan::found;
                    }
                }
            } else {
                // Embedded build with no real directory: the generated TU carries format.txt/dialect.json and
                // the same refusal rules must apply as when the identical bytes sit on disk. A non-embedded
                // build's stub returns nullptr here, preserving its old "nothing to check" answer.
                const EmbeddedTable marker = findEmbeddedTable(dir / "format.txt");
                if (marker.data == nullptr)
                    return {};
                if (ManifestCheck format =
                        formatCheck(firstLine(std::string_view(marker.data, marker.size)), dir, supportedFormat);
                    !format.detail.empty())
                    return format;
                const EmbeddedTable words = findEmbeddedTable(dir / "word.txt");
                if (words.data == nullptr)
                    return {Code::Load, "embedded dictionary in " + dir.string() + " has no word.txt"};
                if (words.size == 0)
                    return {Code::Load,
                            "embedded dictionary in " + dir.string() +
                                " has a zero-byte word.txt: the marker says this generation is complete"};
                if (checkMinLibrary) {
                    const EmbeddedTable manifest = findEmbeddedTable(dir / "dialect.json");
                    if (manifest.data != nullptr) {
                        const MinScan scan = readMinLibraryText(std::string(manifest.data, manifest.size), minLibrary);
                        if (scan == MinScan::invalid)
                            return {Code::Load,
                                    "embedded dialect.json's min_library in " + dir.string() +
                                        " is not a valid string member of the manifest"};
                        haveMinLibrary = scan == MinScan::found;
                    }
                }
            }

            if (!haveMinLibrary)
                return {};
            std::array<int, 3> need{};
            std::array<int, 3> have{};
            if (!parseVersion(minLibrary, need))
                return {Code::Load,
                        "dialect.json's min_library in " + dir.string() + " is not a version: found '" + minLibrary +
                            "'"};
            // THE LIBRARY'S OWN STRING IS HELD TO THE SAME RULE. A build that misdefined its version must not
            // skip the comparison; only an intentionally empty non-CMake version skips (handled above).
            if (!parseVersion(libraryVersion, have))
                return {Code::Load,
                        "this library's version string is not a version: found '" + std::string(libraryVersion) +
                            "', and " + dir.string() + " asks for min_library " + minLibrary +
                            " -- refusing to skip the comparison"};
            if (need > have)
                return {Code::DictIncompatible,
                        "dictionary in " + dir.string() + " requires library >= " + minLibrary + ", this library is " +
                            std::string(libraryVersion)};
            return {};
        }
    }  // namespace detail
}  // namespace cpp_pinyin::v2
