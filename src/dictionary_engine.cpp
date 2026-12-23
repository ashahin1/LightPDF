/**
 * @file dictionary_engine.cpp
 * @brief Binary memory-mapped offline dictionary lookup engine and custom user terms parser.
 */

#include "dictionary_engine.hpp"
#include "common_utils.hpp"
#include <algorithm>
#include <fstream>
#include <sstream>
#include <cstring>
#include <cwctype>

DictionaryEngine::DictionaryEngine() = default;

DictionaryEngine::~DictionaryEngine() {
    Close();
}

void DictionaryEngine::Close() {
    if (m_mappedData) {
        UnmapViewOfFile(m_mappedData);
        m_mappedData = nullptr;
    }
    if (m_mapHandle) {
        CloseHandle(m_mapHandle);
        m_mapHandle = nullptr;
    }
    if (m_fileHandle != INVALID_HANDLE_VALUE) {
        CloseHandle(m_fileHandle);
        m_fileHandle = INVALID_HANDLE_VALUE;
    }
    m_entryCount = 0;
    m_indexRecords = nullptr;
    m_textPool = nullptr;
    m_fileSize = 0;
    m_initialized = false;
}

static std::wstring FindDictAsset(const wchar_t* subPath, bool checkExeRoot = false) {
    wchar_t exePath[MAX_PATH] = { 0 };
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    std::wstring exeDir = PathUtils::GetDirectory(exePath);
    if (exeDir.empty()) exeDir = L".";

    std::wstring cand1 = exeDir + L"\\" + subPath;
    if (GetFileAttributesW(cand1.c_str()) != INVALID_FILE_ATTRIBUTES) return cand1;

    std::wstring cand2 = exeDir + L"\\..\\" + subPath;
    if (GetFileAttributesW(cand2.c_str()) != INVALID_FILE_ATTRIBUTES) return cand2;

    if (checkExeRoot) {
        std::wstring fileName = PathUtils::GetFileName(subPath);
        std::wstring cand4 = exeDir + L"\\" + fileName;
        if (GetFileAttributesW(cand4.c_str()) != INVALID_FILE_ATTRIBUTES) return cand4;
    }
    return L"";
}

std::wstring DictionaryEngine::FindDictionaryFile() {
    return FindDictAsset(L"dict\\en-ar.dat", true);
}

std::wstring DictionaryEngine::FindUserTermsFile() {
    return FindDictAsset(L"dict\\user_terms.txt", false);
}

std::wstring DictionaryEngine::GetDefaultUserTermsPath() {
    wchar_t exePath[MAX_PATH] = { 0 };
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    std::wstring exeDir = PathUtils::GetDirectory(exePath);
    if (exeDir.empty()) exeDir = L".";
    return exeDir + L"\\dict\\user_terms.txt";
}

bool DictionaryEngine::ReloadUserTerms() {
    m_customUserTerms.clear();
    std::wstring path = FindUserTermsFile();
    if (path.empty()) return false;
    LoadUserTerms(path);
    return true;
}

static DictionaryCategory ParseUserCategoryTag(const std::string& rawTag) {
    std::string tag = rawTag;
    while (!tag.empty() && (tag.front() == ' ' || tag.front() == '\t')) tag.erase(tag.begin());
    while (!tag.empty() && (tag.back() == ' ' || tag.back() == '\t')) tag.pop_back();
    std::transform(tag.begin(), tag.end(), tag.begin(), [](unsigned char c) {
        return (char)std::tolower(c);
    });

    if (tag == "0" || tag == "general" || tag == "gen") return DictionaryCategory::General;
    if (tag == "1" || tag == "arch" || tag == "architecture" || tag == "hw") return DictionaryCategory::Architecture;
    if (tag == "2" || tag == "net" || tag == "network" || tag == "networks" || tag == "iot" || tag == "wsn") return DictionaryCategory::NetworksIoT;
    if (tag == "3" || tag == "ai" || tag == "ml" || tag == "dl" || tag == "vision") return DictionaryCategory::AIMachineLearning;
    if (tag == "4" || tag == "sec" || tag == "security" || tag == "cyber" || tag == "cybersecurity" || tag == "crypto") return DictionaryCategory::Cybersecurity;
    if (tag == "5" || tag == "academic" || tag == "abet" || tag == "ncaaa") return DictionaryCategory::AcademicAccreditation;
    if (tag == "6" || tag == "qa" || tag == "test" || tag == "testing") return DictionaryCategory::QualityAssurance;
    if (tag == "7" || tag == "algo" || tag == "algorithms" || tag == "opt" || tag == "optimization") return DictionaryCategory::AlgorithmsOptimization;
    return DictionaryCategory::AcademicAccreditation;
}

static std::string ToAsciiLower(const char* ptr, size_t len) {
    std::string out(ptr, len);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
        return (char)std::tolower(c);
    });
    return out;
}

void DictionaryEngine::LoadUserTerms(const std::wstring& userTermsPath) {
    if (userTermsPath.empty()) return;
    std::ifstream file(userTermsPath);
    if (!file.is_open()) return;

    std::string line;
    bool firstLine = true;
    while (std::getline(file, line)) {
        // Strip UTF-8 BOM on the first line
        if (firstLine && line.size() >= 3 && (unsigned char)line[0] == 0xEF && (unsigned char)line[1] == 0xBB && (unsigned char)line[2] == 0xBF) {
            line = line.substr(3);
        }
        firstLine = false;

        // Trim leading/trailing whitespace
        auto trimStr = [](std::string& s) {
            while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.erase(s.begin());
            while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n')) s.pop_back();
        };
        trimStr(line);

        // Ignore full-line comments only so terms like "C#" or "F#" are preserved
        if (line.empty() || line.front() == '#') continue;

        size_t eqPos = line.find('=');
        if (eqPos == std::string::npos) continue;

        std::string rawTerm = line.substr(0, eqPos);
        std::string rawVal = line.substr(eqPos + 1);
        DictionaryCategory category = DictionaryCategory::AcademicAccreditation;

        // Support optional "| category" suffix (e.g. "Term = Definition | ai")
        size_t pipePos = rawVal.rfind('|');
        if (pipePos != std::string::npos) {
            std::string possibleTag = rawVal.substr(pipePos + 1);
            trimStr(possibleTag);
            if (!possibleTag.empty()) {
                category = ParseUserCategoryTag(possibleTag);
                rawVal = rawVal.substr(0, pipePos);
            }
        }

        trimStr(rawTerm);
        trimStr(rawVal);
        if (rawTerm.empty() || rawVal.empty()) continue;

        std::wstring wTerm = Utf8ToUtf16(rawTerm.c_str(), rawTerm.size());
        std::wstring wVal = Utf8ToUtf16(rawVal.c_str(), rawVal.size());

        std::wstring lowerKey = wTerm;
        std::transform(lowerKey.begin(), lowerKey.end(), lowerKey.begin(), ::towlower);

        DictionaryResult res;
        res.word = wTerm;
        res.definition = wVal;
        res.category = category;

        m_customUserTerms[lowerKey] = std::move(res);
    }
}

bool DictionaryEngine::Initialize(const std::wstring& explicitPath) {
    if (m_initialized && m_mappedData) return true;
    m_initialized = true;

    std::wstring path = explicitPath.empty() ? FindDictionaryFile() : explicitPath;
    if (path.empty()) return false;

    m_fileHandle = CreateFileW(
        path.c_str(),
        GENERIC_READ,
        FILE_SHARE_READ,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        nullptr
    );

    if (m_fileHandle == INVALID_HANDLE_VALUE) return false;

    LARGE_INTEGER size = {};
    if (!GetFileSizeEx(m_fileHandle, &size) || size.QuadPart < sizeof(DictHeader)) {
        Close();
        return false;
    }
    m_fileSize = (uint64_t)size.QuadPart;

    m_mapHandle = CreateFileMappingW(m_fileHandle, nullptr, PAGE_READONLY, 0, 0, nullptr);
    if (!m_mapHandle) {
        Close();
        return false;
    }

    m_mappedData = (const uint8_t*)MapViewOfFile(m_mapHandle, FILE_MAP_READ, 0, 0, 0);
    if (!m_mappedData) {
        Close();
        return false;
    }

    const auto* header = (const DictHeader*)m_mappedData;
    if (memcmp(header->magic, "LPDICT01", 8) != 0) {
        Close();
        return false;
    }

    m_entryCount = header->entryCount;
    if (m_entryCount == 0 ||
        header->indexOffset + (uint64_t)m_entryCount * sizeof(DictRecord) > m_fileSize ||
        header->textOffset > m_fileSize) {
        Close();
        return false;
    }

    m_indexRecords = (const DictRecord*)(m_mappedData + header->indexOffset);
    m_textPool = (const char*)(m_mappedData + header->textOffset);

    // SEC-05: Single-pass validation of record offsets to prevent OOB reads
    uint64_t textPoolSize = m_fileSize - header->textOffset;
    for (uint32_t i = 0; i < m_entryCount; ++i) {
        const auto& rec = m_indexRecords[i];
        if ((uint64_t)rec.wordOffset + rec.wordLen > textPoolSize ||
            (uint64_t)rec.defOffset + rec.defLen > textPoolSize) {
            Close();
            return false;
        }
    }

    // Load custom user terms
    LoadUserTerms(FindUserTermsFile());

    m_initialized = true;
    return true;
}

std::wstring DictionaryEngine::CleanQuery(const std::wstring& rawQuery) const {
    // Normalize common PDF typographic artifacts (ligatures, soft hyphens, smart quotes, dashes)
    std::wstring result;
    result.reserve(rawQuery.size());
    for (wchar_t c : rawQuery) {
        switch (c) {
        case L'\u00AD': break; // Soft hyphen
        case L'\u00A0': result.push_back(L' '); break;
        case L'\u2018':
        case L'\u2019': result.push_back(L'\''); break;
        case L'\u2013':
        case L'\u2014': result.push_back(L'-'); break;
        case L'\uFB00': result += L"ff"; break;
        case L'\uFB01': result += L"fi"; break;
        case L'\uFB02': result += L"fl"; break;
        case L'\uFB03': result += L"ffi"; break;
        case L'\uFB04': result += L"ffl"; break;
        case L'\uFB05':
        case L'\uFB06': result += L"st"; break;
        default: result.push_back(c); break;
        }
    }

    // Strip leading punctuation and whitespace
    while (!result.empty()) {
        wchar_t c = result.front();
        if (std::iswspace(c) || c == L'"' || c == L'\'' || c == L'(' || c == L'[' || c == L'{' || c == L'«' || c == L'“' || c == L'`') {
            result.erase(result.begin());
        } else {
            break;
        }
    }

    // Strip trailing punctuation and whitespace
    while (!result.empty()) {
        wchar_t c = result.back();
        if (std::iswspace(c) || c == L'"' || c == L'\'' || c == L')' || c == L']' || c == L'}' ||
            c == L',' || c == L'.' || c == L';' || c == L':' || c == L'!' || c == L'?' ||
            c == L'»' || c == L'”' || c == L'\'') {
            result.pop_back();
        } else {
            break;
        }
    }

    return result;
}

std::string DictionaryEngine::Utf16ToUtf8(const std::wstring& wstr) const {
    return StringUtils::ToUtf8(wstr);
}

std::wstring DictionaryEngine::Utf8ToUtf16(const char* utf8, size_t len) const {
    if (!utf8 || len == 0) return L"";
    return StringUtils::ToUtf16(std::string_view(utf8, len));
}

bool DictionaryEngine::BinarySearch(const std::string& targetLower, DictionaryResult& outResult) {
    if (!m_indexRecords || !m_textPool || m_entryCount == 0) return false;

    size_t left = 0;
    size_t right = m_entryCount - 1;

    while (left <= right) {
        size_t mid = left + (right - left) / 2;
        const auto& rec = m_indexRecords[mid];

        const char* wordPtr = m_textPool + rec.wordOffset;
        size_t wordLen = rec.wordLen;

        // Compare case-insensitively using standard lowercase ASCII comparison
        std::string midWordLower = ToAsciiLower(wordPtr, wordLen);

        int cmp = targetLower.compare(midWordLower);
        if (cmp == 0) {
            outResult.word = Utf8ToUtf16(wordPtr, wordLen);
            const char* defPtr = m_textPool + rec.defOffset;
            outResult.definition = Utf8ToUtf16(defPtr, rec.defLen);
            outResult.category = (DictionaryCategory)rec.category;
            return true;
        } else if (cmp < 0) {
            if (mid == 0) break;
            right = mid - 1;
        } else {
            left = mid + 1;
        }
    }

    return false;
}

bool DictionaryEngine::Lookup(const std::wstring& rawQuery, DictionaryResult& outResult) {
    if (!m_initialized) {
        Initialize();
    }

    std::wstring cleaned = CleanQuery(rawQuery);
    if (cleaned.empty()) return false;

    std::wstring lowerKey = cleaned;
    std::transform(lowerKey.begin(), lowerKey.end(), lowerKey.begin(), ::towlower);

    // 1. Check custom user terms first (immediate priority, including space/hyphen variants)
    auto itUser = m_customUserTerms.find(lowerKey);
    if (itUser != m_customUserTerms.end()) {
        outResult = itUser->second;
        return true;
    }
    if (lowerKey.find(L' ') != std::wstring::npos) {
        std::wstring hyphenated = lowerKey;
        std::replace(hyphenated.begin(), hyphenated.end(), L' ', L'-');
        itUser = m_customUserTerms.find(hyphenated);
        if (itUser != m_customUserTerms.end()) { outResult = itUser->second; return true; }
    } else if (lowerKey.find(L'-') != std::wstring::npos) {
        std::wstring spaced = lowerKey;
        std::replace(spaced.begin(), spaced.end(), L'-', L' ');
        itUser = m_customUserTerms.find(spaced);
        if (itUser != m_customUserTerms.end()) { outResult = itUser->second; return true; }
    }

    if (!IsLoaded()) return false;

    auto tryExactAndVariant = [&](const std::wstring& candidate) -> bool {
        if (candidate.empty()) return false;
        if (BinarySearch(Utf16ToUtf8(candidate), outResult)) return true;
        if (candidate.find(L' ') != std::wstring::npos) {
            std::wstring alt = candidate;
            std::replace(alt.begin(), alt.end(), L' ', L'-');
            if (BinarySearch(Utf16ToUtf8(alt), outResult)) return true;
        } else if (candidate.find(L'-') != std::wstring::npos) {
            std::wstring alt = candidate;
            std::replace(alt.begin(), alt.end(), L'-', L' ');
            if (BinarySearch(Utf16ToUtf8(alt), outResult)) return true;
        }
        return false;
    };

    // 2. Exact match & hyphen/space interchangeability check
    if (tryExactAndVariant(lowerKey)) {
        return true;
    }

    // Helper: morphological stem candidates for a single token (or suffix token of a phrase)
    auto tryStemToken = [&](const std::wstring& token, const std::wstring& prefix) -> bool {
        auto tryStem = [&](const std::wstring& stem) -> bool {
            return !stem.empty() && tryExactAndVariant(prefix + stem);
        };

        // (a) Possessive: term's -> term
        if (token.size() > 2 && token.ends_with(L"'s")) {
            if (tryStem(token.substr(0, token.size() - 2))) return true;
        }

        // (b) Irregular academic & technical plurals
        static const struct { const wchar_t* plural; const wchar_t* singular; } kIrregularPlurals[] = {
            { L"indices",    L"index" },
            { L"vertices",   L"vertex" },
            { L"matrices",   L"matrix" },
            { L"appendices", L"appendix" },
            { L"cortices",   L"cortex" },
            { L"axes",       L"axis" },
            { L"analyses",   L"analysis" },
            { L"hypotheses", L"hypothesis" },
            { L"theses",     L"thesis" },
            { L"bases",      L"basis" },
            { L"diagnoses",  L"diagnosis" },
            { L"criteria",   L"criterion" },
            { L"phenomena",  L"phenomenon" },
            { L"strata",     L"stratum" },
            { L"automata",   L"automaton" },
            { L"schemata",   L"schema" },
            { L"formulae",   L"formula" },
            { L"foci",       L"focus" },
            { L"radii",      L"radius" },
            { L"stimuli",    L"stimulus" },
            { L"alumni",     L"alumnus" },
            { L"halves",     L"half" },
            { L"leaves",     L"leaf" },
            { L"shelves",    L"shelf" },
            { L"data",       L"datum" }
        };
        for (const auto& entry : kIrregularPlurals) {
            if (token == entry.plural && tryStem(entry.singular)) return true;
        }

        // (c) Plural: -ies -> -y (e.g. technologies -> technology)
        if (token.size() > 4 && token.ends_with(L"ies")) {
            if (tryStem(token.substr(0, token.size() - 3) + L"y")) return true;
        }

        // (d) Plural: -ices -> -ix (e.g. matrices -> matrix)
        if (token.size() > 5 && token.ends_with(L"ices")) {
            if (tryStem(token.substr(0, token.size() - 4) + L"ix")) return true;
        }

        // (e) Plural: -ves -> -f / -fe (e.g. leaves -> leaf, knives -> knife)
        if (token.size() > 4 && token.ends_with(L"ves")) {
            if (tryStem(token.substr(0, token.size() - 3) + L"f")) return true;
            if (tryStem(token.substr(0, token.size() - 3) + L"fe")) return true;
        }

        // (f) Plural: -es -> strip es or s (e.g. processes -> process, branches -> branch)
        if (token.size() > 4 && token.ends_with(L"es")) {
            if (tryStem(token.substr(0, token.size() - 2))) return true;
            if (tryStem(token.substr(0, token.size() - 1))) return true;
        }

        // (g) Plural: -s (e.g. pipelines -> pipeline, registers -> register)
        if (token.size() > 3 && token.ends_with(L"s")) {
            if (tryStem(token.substr(0, token.size() - 1))) return true;
        }

        // (h) Verb: -ied -> -y (e.g. classified -> classify, verified -> verify)
        if (token.size() > 4 && token.ends_with(L"ied")) {
            if (tryStem(token.substr(0, token.size() - 3) + L"y")) return true;
        }

        // (i) Verb: -ing (e.g. pipelining -> pipeline, running -> run, mapping -> map)
        if (token.size() > 5 && token.ends_with(L"ing")) {
            std::wstring base = token.substr(0, token.size() - 3);
            if (tryStem(base)) return true;
            if (tryStem(base + L"e")) return true;
            if (base.size() >= 2 && base.back() == base[base.size() - 2] &&
                base.back() >= L'a' && base.back() <= L'z') {
                if (tryStem(base.substr(0, base.size() - 1))) return true;
            }
        }

        // (j) Verb: -ed (e.g. compiled -> compile, mapped -> map, logged -> log)
        if (token.size() > 4 && token.ends_with(L"ed")) {
            std::wstring base = token.substr(0, token.size() - 2);
            if (tryStem(base)) return true;
            if (tryStem(token.substr(0, token.size() - 1))) return true;
            if (base.size() >= 2 && base.back() == base[base.size() - 2] &&
                base.back() >= L'a' && base.back() <= L'z') {
                if (tryStem(base.substr(0, base.size() - 1))) return true;
            }
        }

        return false;
    };

    // 3. Multi-word phrase stemming (apply stem rules to the final token)
    size_t lastSpace = lowerKey.rfind(L' ');
    if (lastSpace != std::wstring::npos && lastSpace + 1 < lowerKey.size()) {
        std::wstring phrasePrefix = lowerKey.substr(0, lastSpace + 1);
        std::wstring lastToken = lowerKey.substr(lastSpace + 1);
        if (tryStemToken(lastToken, phrasePrefix)) return true;
        return false;
    }

    // 4. Single-word morphological stemming fallbacks
    return tryStemToken(lowerKey, L"");
}

std::vector<std::wstring> DictionaryEngine::Suggest(const std::wstring& rawQuery, size_t maxResults) const {
    std::vector<std::wstring> suggestions;
    if (!IsLoaded() || !m_indexRecords || !m_textPool || m_entryCount == 0 || maxResults == 0) {
        return suggestions;
    }

    std::wstring cleaned = CleanQuery(rawQuery);
    if (cleaned.size() < 2) return suggestions;

    std::wstring lowerKey = cleaned;
    std::transform(lowerKey.begin(), lowerKey.end(), lowerKey.begin(), ::towlower);
    std::string prefix = Utf16ToUtf8(lowerKey);
    if (prefix.size() < 2) return suggestions;

    auto collectPrefixMatches = [&](const std::string& pfx, const std::string& excludeExact) {
        size_t left = 0;
        size_t right = m_entryCount;
        while (left < right) {
            size_t mid = left + (right - left) / 2;
            const auto& rec = m_indexRecords[mid];
            std::string midLower = ToAsciiLower(m_textPool + rec.wordOffset, rec.wordLen);
            if (midLower.compare(pfx) < 0) {
                left = mid + 1;
            } else {
                right = mid;
            }
        }

        for (size_t i = left; i < m_entryCount && suggestions.size() < maxResults; ++i) {
            const auto& rec = m_indexRecords[i];
            std::string candLower = ToAsciiLower(m_textPool + rec.wordOffset, rec.wordLen);
            if (!candLower.starts_with(pfx)) break;
            if (candLower == excludeExact) continue;
            std::wstring wCand = Utf8ToUtf16(m_textPool + rec.wordOffset, rec.wordLen);
            bool dup = false;
            for (const auto& existing : suggestions) {
                if (_wcsicmp(existing.c_str(), wCand.c_str()) == 0) { dup = true; break; }
            }
            if (!dup) suggestions.push_back(std::move(wCand));
        }
    };

    collectPrefixMatches(prefix, prefix);
    if (suggestions.empty() && prefix.size() >= 4) {
        collectPrefixMatches(prefix.substr(0, prefix.size() - 1), prefix);
    }
    return suggestions;
}
