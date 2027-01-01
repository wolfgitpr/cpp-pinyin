#include "DictUtil.h"

#include "Utf8Conv.h"

#include <bitset>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <limits>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "cpp-pinyin2/core/U16Str.h"

#include "EmbeddedTables.h"

namespace cpp_pinyin::v2
{
    // Open a table from disk when the path exists (never shadowing it with an embedded copy), otherwise from
    // the embedded tables when the build has them. A non-regular path yields a failed stream.
    static std::unique_ptr<std::istream> openFile(const std::filesystem::path &dict_dir) {
        std::error_code ec;
        const std::filesystem::file_status status = std::filesystem::status(dict_dir, ec);
        const bool absent = ec == std::errc::no_such_file_or_directory || ec == std::errc::not_a_directory;
        if (ec && !absent) {
            // A metadata error (permission denied, I/O failure) is not "absent": never let an embedded
            // fallback hide an unreadable real path. A failed stream lets the caller report Load.
            auto failed = std::make_unique<std::ifstream>();
            failed->setstate(std::ios::failbit);
            return failed;
        }
        if (std::filesystem::exists(status)) {
            if (!std::filesystem::is_regular_file(status)) {
                auto failed = std::make_unique<std::ifstream>();
                failed->setstate(std::ios::failbit);
                return failed;
            }
            return std::make_unique<std::ifstream>(dict_dir);
        }
        const detail::EmbeddedTable embedded = detail::findEmbeddedTable(dict_dir);
        if (embedded.data != nullptr)
            return std::make_unique<std::istringstream>(std::string(embedded.data, embedded.size));
        return std::make_unique<std::ifstream>(dict_dir);
    }

    bool hasEmbeddedTable(const std::filesystem::path &requested) {
        return detail::findEmbeddedTable(requested).data != nullptr;
    }

    // Split line into key/value by separator, skipping leading/trailing whitespace.
    // Returns false if line is empty, has no separator, has an empty key, or (unless allowed) an empty value.
    static bool splitLine(const std::string &line, const char sep, std::string &key, std::string &value,
                          bool allowEmptyValue = false) {
        // Find first non-whitespace
        const size_t start = line.find_first_not_of(" \t\r\n");
        if (start == std::string::npos)
            return false;
        const size_t end = line.find_last_not_of(" \t\r\n") + 1;

        // Find separator within trimmed range
        const size_t sepPos = line.find(sep, start);
        if (sepPos == std::string::npos || sepPos >= end)
            return false;

        key = line.substr(start, sepPos - start);
        value = line.substr(sepPos + 1, end - sepPos - 1);
        return !key.empty() && (allowEmptyValue || !value.empty());
    }

    // A UTF-8 BOM is a file signature, not part of the first key. Only the very beginning is stripped:
    // U+FEFF elsewhere in a row is ordinary data. Without this, Notepad-saved user tables loaded with a
    // successful status while their first row was indexed under a key beginning with U+FEFF and never hit.
    static void stripUtf8BomFirstLine(std::string &line) {
        if (line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF &&
            static_cast<unsigned char>(line[1]) == 0xBB && static_cast<unsigned char>(line[2]) == 0xBF)
            line.erase(0, 3);
    }

    template <typename InsertFunc>
    static bool processFileGeneric(std::istream &file, const char &sep1, InsertFunc insertFunc,
                                   bool allowEmptyValue = false) {
        if (!file.good()) {
            return false;
        }

        std::string line, key, value;
        size_t parsed = 0;
        size_t skippedNonBlank = 0;
        bool firstLine = true;
        while (std::getline(file, line)) {
            if (firstLine) {
                stripUtf8BomFirstLine(line);
                firstLine = false;
            }
            if (splitLine(line, sep1, key, value, allowEmptyValue)) {
                insertFunc(key, value);
                parsed++;
            } else if (line.find_first_not_of(" \t\r\n") != std::string::npos) {
                // Any non-blank line that yields no key/value entry makes the table invalid.
                skippedNonBlank++;
            }
        }
        // A table must have at least one valid row and no malformed non-blank rows.
        return parsed > 0 && skippedNonBlank == 0;
    }

    static std::vector<std::string> split(const std::string &s, const std::string &delimiter) {
        std::vector<std::string> tokens;
        if (delimiter.empty()) {
            for (char c : s) {
                tokens.emplace_back(1, c);
            }
        } else {
            std::string::size_type start = 0;
            std::string::size_type end = s.find(delimiter);
            while (end != std::string::npos) {
                tokens.push_back(s.substr(start, end - start));
                start = end + delimiter.size();
                end = s.find(delimiter, start);
            }
            tokens.push_back(s.substr(start));
        }
        return tokens;
    }

    // --- Direct-indexed array loaders ---

    bool loadDict(const std::filesystem::path &dict_dir, std::array<char16_t, CHAR16_TABLE_SIZE> &table,
                  const char &sep1) {
        auto file = openFile(dict_dir);
        return processFileGeneric(*file, sep1,
                                  [&table](const std::string &key, const std::string &value)
                                  {
                                      const char16_t k = toU16(key)[0];
                                      const char16_t v = toU16(value)[0];
                                      table[static_cast<uint16_t>(k)] = v;
                                  });
    }

    bool loadDict(const std::filesystem::path &dict_dir, std::bitset<CHAR16_TABLE_SIZE> &bits, const char &sep1) {
        auto file = openFile(dict_dir);
        return processFileGeneric(
            *file, sep1,
            [&bits](const std::string &key, const std::string &)
            {
                const char16_t k = toU16(key)[0];
                bits.set(static_cast<uint16_t>(k));
            },
            /*allowEmptyValue=*/true);
    }

    bool loadDict(const std::filesystem::path &dict_dir, std::array<uint16_t, CHAR16_TABLE_SIZE> &index,
                  std::vector<std::vector<std::u16string>> &values, const char &sep1, const std::string &sep2) {
        auto file = openFile(dict_dir);
        if (values.empty()) {
            values.emplace_back();
            values.reserve(20000);
        }

        bool invalid = false;
        const bool parsed =
            processFileGeneric(*file, sep1,
                               [&index, &values, &sep2, &invalid](const std::string &key, const std::string &value)
                               {
                                   if (invalid)
                                       return;
                                   const char16_t k = toU16(key)[0];
                                   std::vector<std::u16string> u16list;
                                   for (const auto &str : split(value, sep2)) {
                                       if (!str.empty())
                                           u16list.emplace_back(toU16(str));
                                   }
                                   if (u16list.empty() || values.size() > std::numeric_limits<uint16_t>::max()) {
                                       invalid = true;
                                       return;
                                   }
                                   values.emplace_back(std::move(u16list));
                                   index[static_cast<uint16_t>(k)] = static_cast<uint16_t>(values.size() - 1);
                               });
        return parsed && !invalid;
    }

    // --- uint64_t-keyed loaders (for phrase dicts with 2-4 char keys) ---

    bool loadDict(const std::filesystem::path &dict_dir,
                  std::unordered_map<uint64_t, std::vector<std::u16string>> &resultMap, const char &sep1,
                  const std::string &sep2) {
        auto file = openFile(dict_dir);
        if (resultMap.empty())
            resultMap.reserve(7000);

        if (!file->good()) {
            return false;
        }

        std::string line, key, value;
        size_t parsed = 0;
        // Phrase tables reject malformed non-blank rows and empty readings just like processFileGeneric.
        size_t skippedNonBlank = 0;
        bool firstLine = true;
        while (std::getline(*file, line)) {
            if (firstLine) {
                stripUtf8BomFirstLine(line);
                firstLine = false;
            }
            if (splitLine(line, sep1, key, value)) {
                const auto u16key = toU16(key);
                // encodePhrasesKey packs at most four UTF-16 code units. Feeding a longer key to it shifts the
                // leading units out, so two different spellings alias and a built-in four-character entry can
                // be overwritten with a row the window can never accept. A required generated table carrying
                // such a row is malformed, not silently truncated.
                if (u16key.empty() || u16key.size() > 4) {
                    skippedNonBlank++;
                    continue;
                }
                std::vector<std::u16string> u8strlist;
                for (const auto &str : split(value, sep2)) {
                    if (!str.empty())
                        u8strlist.emplace_back(toU16(str));
                }
                if (u8strlist.empty()) {
                    skippedNonBlank++;
                    continue;
                }
                resultMap[encodePhrasesKey(u16key)] = std::move(u8strlist);
                parsed++;
            } else if (line.find_first_not_of(" \t\r\n") != std::string::npos) {
                skippedNonBlank++;
            }
        }
        // See processFileGeneric: "opened but parsed nothing" is a failure, not an empty success.
        return parsed > 0 && skippedNonBlank == 0;
    }

    bool loadAdditionalDict(const std::filesystem::path &dict_dir,
                            std::unordered_map<uint64_t, std::vector<std::u16string>> &resultMap,
                            const std::function<std::u16string(const std::u16string &pinyin)> &normalizeReading,
                            const char &sep1, const std::string &sep2, std::bitset<CHAR16_TABLE_SIZE> *phraseStartOut) {
        auto file = openFile(dict_dir);

        if (!file->good()) {
            return false;
        }

        std::string line, key, value;
        bool firstLine = true;
        while (std::getline(*file, line)) {
            if (firstLine) {
                stripUtf8BomFirstLine(line);
                firstLine = false;
            }
            if (splitLine(line, sep1, key, value)) {
                const auto u16key = toU16(key);
                // User layers are deliberately lenient about content (bad rows are skipped). They must still
                // not be truncated into a DIFFERENT key: a >4-unit key can never be probed by the window and
                // could overwrite an unrelated built-in phrase. Skip the row, keep parsing the rest.
                if (u16key.size() > 4)
                    continue;
                std::vector<std::u16string> u8strlist;
                for (const auto &str : split(value, sep2)) {
                    if (!str.empty())
                        u8strlist.emplace_back(normalizeReading(toU16(str)));
                }
                if (u8strlist.empty())
                    continue;
                if (phraseStartOut && !u16key.empty())
                    phraseStartOut->set(static_cast<uint16_t>(u16key[0]));
                resultMap[encodePhrasesKey(u16key)] = std::move(u8strlist);
            }
        }
        // Additional user layers may be empty (Cantonese ships a 0-byte user_dict.txt); callers that need a
        // non-empty layer validate the result after this merge.
        return true;
    }
}  // namespace cpp_pinyin::v2
