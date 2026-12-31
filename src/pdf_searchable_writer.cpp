/**
 * @file pdf_searchable_writer.cpp
 * @brief Lossless incremental PDF updater and invisible searchable OCR text layer baker.
 */

#include "pdf_searchable_writer.hpp"
#include "pdf_parser.hpp"
#include "common_utils.hpp"
#include <fstream>
#include <sstream>
#include <set>
#include <map>
#include <vector>
#include <string>
#include <algorithm>
#include <cstdio>
#include <cmath>
#include <atomic>

// Generate unpredictable temporary path in same directory to prevent symlink attacks (SEC-03)
static std::wstring MakeUniqueTempPath(const std::wstring& targetPath) {
    static std::atomic<uint32_t> s_tempCounter{ 0 };
    uint32_t c = ++s_tempCounter;
    DWORD pid = GetCurrentProcessId();
    ULONGLONG ticks = GetTickCount64();
    return targetPath + L"." + std::to_wstring(pid) + L"_" + std::to_wstring(ticks) + L"_" + std::to_wstring(c) + L".tmp";
}

static bool ParseBoxHelper(const std::string& dict, const std::string& key, float& rx0, float& ry0, float& rx1, float& ry1) {
    size_t pos = dict.find(key);
    if (pos != std::string::npos) {
        size_t b1 = dict.find('[', pos);
        size_t b2 = dict.find(']', b1);
        if (b1 != std::string::npos && b2 != std::string::npos) {
            std::string mbStr = dict.substr(b1 + 1, b2 - b1 - 1);
            std::stringstream ss(mbStr);
            float a = 0, b = 0, c = 0, d = 0;
            if (ss >> a >> b >> c >> d) {
                rx0 = std::min(a, c);
                ry0 = std::min(b, d);
                rx1 = std::max(a, c);
                ry1 = std::max(b, d);
                return true;
            }
        }
    }
    return false;
}

static int ParseRotateHelper(const std::string& dict) {
    size_t pos = dict.find("/Rotate");
    if (pos != std::string::npos) {
        size_t valPos = pos + 7;
        while (valPos < dict.size() && (dict[valPos] == ' ' || dict[valPos] == '\t' || dict[valPos] == '\r' || dict[valPos] == '\n')) valPos++;
        if (valPos < dict.size()) {
            int rot = (int)strtol(dict.c_str() + valPos, nullptr, 10);
            return ((rot % 360) + 360) % 360;
        }
    }
    return 0;
}

static bool IsPdfDelimiterChar(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\0' ||
           c == '/' || c == '[' || c == ']' || c == '<' || c == '>' ||
           c == '(' || c == ')' || c == '{' || c == '}' || c == '%';
}

// Finds a top-level dictionary key (depth == 0 inside a dictionary body without outer << >>)
static bool FindTopLevelDictKey(const std::string& body, const std::string& key, size_t& outKeyPos, size_t& outValPos) {
    size_t i = 0;
    size_t n = body.size();
    int dictDepth = 0;
    int arrDepth = 0;
    while (i < n) {
        char c = body[i];
        if (c == '%') {
            while (i < n && body[i] != '\r' && body[i] != '\n') ++i;
            continue;
        }
        if (c == '(') {
            ++i;
            int pDepth = 1;
            while (i < n && pDepth > 0) {
                if (body[i] == '\\' && i + 1 < n) { i += 2; continue; }
                if (body[i] == '(') ++pDepth;
                else if (body[i] == ')') --pDepth;
                ++i;
            }
            continue;
        }
        if (i + 1 < n && c == '<' && body[i + 1] == '<') { ++dictDepth; i += 2; continue; }
        if (i + 1 < n && c == '>' && body[i + 1] == '>') { if (dictDepth > 0) --dictDepth; i += 2; continue; }
        if (c == '<') {
            ++i;
            while (i < n && body[i] != '>') ++i;
            if (i < n) ++i;
            continue;
        }
        if (c == '[') { ++arrDepth; ++i; continue; }
        if (c == ']') { if (arrDepth > 0) --arrDepth; ++i; continue; }
        if (dictDepth == 0 && arrDepth == 0 && c == '/') {
            if (i + key.size() <= n && body.compare(i, key.size(), key) == 0 &&
                (i + key.size() == n || IsPdfDelimiterChar(body[i + key.size()]))) {
                size_t vp = i + key.size();
                while (vp < n && (body[vp] == ' ' || body[vp] == '\t' || body[vp] == '\r' || body[vp] == '\n' || body[vp] == '\f')) ++vp;
                outKeyPos = i;
                outValPos = vp;
                return true;
            }
            ++i;
            while (i < n && !IsPdfDelimiterChar(body[i])) ++i;
            continue;
        }
        ++i;
    }
    return false;
}

// Finds the exclusive end index just past the matching '>>' starting at openPos ("<<")
static size_t FindMatchingDictEnd(const std::string& s, size_t openPos) {
    if (openPos + 1 >= s.size() || s[openPos] != '<' || s[openPos + 1] != '<') return std::string::npos;
    int depth = 1;
    size_t i = openPos + 2;
    size_t n = s.size();
    while (i < n && depth > 0) {
        if (s[i] == '%') {
            while (i < n && s[i] != '\r' && s[i] != '\n') ++i;
            continue;
        }
        if (s[i] == '(') {
            ++i;
            int pDepth = 1;
            while (i < n && pDepth > 0) {
                if (s[i] == '\\' && i + 1 < n) { i += 2; continue; }
                if (s[i] == '(') ++pDepth;
                else if (s[i] == ')') --pDepth;
                ++i;
            }
            continue;
        }
        if (i + 1 < n && s[i] == '<' && s[i + 1] == '<') { ++depth; i += 2; continue; }
        if (i + 1 < n && s[i] == '>' && s[i + 1] == '>') { --depth; i += 2; continue; }
        ++i;
    }
    return (depth == 0) ? i : std::string::npos;
}

// Extracts the outer dictionary body (between outer << and >>) from an indirect object string
static bool ExtractOuterDictBody(const std::string& objStr, std::string& outBody) {
    size_t dStart = objStr.find("<<");
    if (dStart == std::string::npos) return false;
    size_t dEndExcl = FindMatchingDictEnd(objStr, dStart);
    if (dEndExcl == std::string::npos || dEndExcl < dStart + 4) return false;
    outBody = objStr.substr(dStart + 2, dEndExcl - dStart - 4);
    return true;
}

// Strips leading "N G obj" and trailing "endobj" from an object string
static std::string StripObjWrapper(const std::string& raw) {
    size_t p = 0;
    while (p < raw.size() && (raw[p] == ' ' || raw[p] == '\t' || raw[p] == '\r' || raw[p] == '\n')) ++p;
    size_t start = p;
    if (p < raw.size() && raw[p] >= '0' && raw[p] <= '9') {
        while (p < raw.size() && raw[p] >= '0' && raw[p] <= '9') ++p;
        while (p < raw.size() && (raw[p] == ' ' || raw[p] == '\t' || raw[p] == '\r' || raw[p] == '\n')) ++p;
        if (p < raw.size() && raw[p] >= '0' && raw[p] <= '9') {
            while (p < raw.size() && raw[p] >= '0' && raw[p] <= '9') ++p;
            while (p < raw.size() && (raw[p] == ' ' || raw[p] == '\t' || raw[p] == '\r' || raw[p] == '\n')) ++p;
            if (p + 3 <= raw.size() && raw.compare(p, 3, "obj") == 0 &&
                (p + 3 == raw.size() || IsPdfDelimiterChar(raw[p + 3]))) {
                start = p + 3;
            }
        }
    }
    size_t end = raw.size();
    size_t eoPos = raw.rfind("endobj");
    if (eoPos != std::string::npos && eoPos >= start) end = eoPos;
    while (start < end && (raw[start] == ' ' || raw[start] == '\t' || raw[start] == '\r' || raw[start] == '\n')) ++start;
    while (end > start && (raw[end - 1] == ' ' || raw[end - 1] == '\t' || raw[end - 1] == '\r' || raw[end - 1] == '\n')) --end;
    return raw.substr(start, end - start);
}

// Parses an indirect reference "N G R" starting at valPos; returns true and sets outObjNum & outEndPos (exclusive)
static bool ParseIndirectRefAt(const std::string& s, size_t valPos, uint32_t& outObjNum, size_t& outEndPos) {
    size_t n = s.size();
    size_t p = valPos;
    if (p >= n || s[p] < '0' || s[p] > '9') return false;
    char* endPtr = nullptr;
    unsigned long objNum = strtoul(s.c_str() + p, &endPtr, 10);
    if (endPtr == s.c_str() + p || objNum == 0) return false;
    p = static_cast<size_t>(endPtr - s.c_str());
    while (p < n && (s[p] == ' ' || s[p] == '\t' || s[p] == '\r' || s[p] == '\n')) ++p;
    if (p >= n || s[p] < '0' || s[p] > '9') return false;
    strtoul(s.c_str() + p, &endPtr, 10);
    if (endPtr == s.c_str() + p) return false;
    p = static_cast<size_t>(endPtr - s.c_str());
    while (p < n && (s[p] == ' ' || s[p] == '\t' || s[p] == '\r' || s[p] == '\n')) ++p;
    if (p >= n || s[p] != 'R') return false;
    if (p + 1 < n && !IsPdfDelimiterChar(s[p + 1])) return false;
    outObjNum = static_cast<uint32_t>(objNum);
    outEndPos = p + 1;
    return true;
}

// Tracks net unclosed 'q' graphics-state save depth across a decompressed content stream
static int CountUnclosedQDepth(const std::vector<uint8_t>& bytes) {
    int depth = 0;
    size_t i = 0;
    size_t n = bytes.size();
    while (i < n) {
        char c = static_cast<char>(bytes[i]);
        if (c == '%') {
            while (i < n && bytes[i] != '\r' && bytes[i] != '\n') ++i;
            continue;
        }
        if (c == '(') {
            ++i;
            int pDepth = 1;
            while (i < n && pDepth > 0) {
                if (bytes[i] == '\\' && i + 1 < n) { i += 2; continue; }
                if (bytes[i] == '(') ++pDepth;
                else if (bytes[i] == ')') --pDepth;
                ++i;
            }
            continue;
        }
        if (c == '<') {
            if (i + 1 < n && bytes[i + 1] == '<') { i += 2; continue; }
            ++i;
            while (i < n && bytes[i] != '>') ++i;
            if (i < n) ++i;
            continue;
        }
        if (c == '/') {
            ++i;
            while (i < n && !IsPdfDelimiterChar(static_cast<char>(bytes[i]))) ++i;
            continue;
        }
        if ((c == 'q' || c == 'Q') &&
            (i == 0 || IsPdfDelimiterChar(static_cast<char>(bytes[i - 1]))) &&
            (i + 1 == n || IsPdfDelimiterChar(static_cast<char>(bytes[i + 1])))) {
            if (c == 'q') {
                if (depth < 32) ++depth;
            } else {
                if (depth > 0) --depth;
            }
            ++i;
            continue;
        }
        ++i;
    }
    return depth;
}

bool PdfSearchableWriter::WriteSearchablePdf(
    const std::wstring& srcPdfPath,
    const std::wstring& dstPdfPath,
    const std::vector<OcrPageItem>& ocrPages,
    std::function<void(float progress, const std::wstring& status)> progressCallback
) {
    if (srcPdfPath.empty() || dstPdfPath.empty()) return false;

    PdfParser parser;
    if (!parser.Load(srcPdfPath)) {
        return false;
    }

    if (parser.m_bufferView.empty() || parser.m_pageObjectNums.empty()) {
        return false;
    }

    if (progressCallback) progressCallback(0.1f, L"Analyzing PDF structure...");

    size_t origFileSize = parser.m_bufferView.size();
    size_t oldStartXref = parser.m_startXrefOffset;
    uint32_t rootObjNum = parser.m_rootObjNum;
    uint32_t infoObjNum = parser.m_infoObjNum;
    std::string idStr = parser.m_idString;

    // 1. Determine highest object number in existing xref
    uint32_t maxObjNum = 0;
    for (const auto& kv : parser.m_xref) {
        if (kv.first > maxObjNum) maxObjNum = kv.first;
    }
    if (maxObjNum == 0) maxObjNum = 1;

    // 2. Collect unique Unicode characters for /ToUnicode CMap
    std::set<wchar_t> uniqueChars;
    // Always include standard printable ASCII (0x0020 - 0x007E)
    for (wchar_t c = 0x20; c <= 0x7E; ++c) {
        uniqueChars.insert(c);
    }
    for (const auto& pg : ocrPages) {
        for (const auto& wd : pg.words) {
            for (wchar_t ch : wd.text) {
                if (ch >= 0x20) {
                    uniqueChars.insert(ch);
                }
            }
        }
    }

    // Group characters into consecutive runs of <= 95 characters for beginbfrange
    std::vector<std::pair<uint16_t, uint16_t>> ranges;
    auto itChar = uniqueChars.begin();
    while (itChar != uniqueChars.end()) {
        uint16_t startC = (uint16_t)*itChar;
        uint16_t endC = startC;
        ++itChar;
        while (itChar != uniqueChars.end() && (uint16_t)*itChar == endC + 1 && (endC - startC) < 95) {
            endC = (uint16_t)*itChar;
            ++itChar;
        }
        ranges.push_back({ startC, endC });
    }

    // 3. Build /ToUnicode CMap stream
    std::string toUnicodeStream;
    toUnicodeStream += "/CIDInit /ProcSet findresource begin\n";
    toUnicodeStream += "12 dict begin\n";
    toUnicodeStream += "begincmap\n";
    toUnicodeStream += "/CIDSystemInfo << /Registry (Adobe) /Ordering (UCS) /Supplement 0 >> def\n";
    toUnicodeStream += "/CMapName /LightPDF-Searchable-ToUnicode def\n";
    toUnicodeStream += "/CMapType 2 def\n";
    toUnicodeStream += "1 begincodespacerange\n";
    toUnicodeStream += "<0000> <FFFF>\n";
    toUnicodeStream += "endcodespacerange\n";

    for (size_t rIdx = 0; rIdx < ranges.size(); rIdx += 100) {
        size_t chunkCount = std::min((size_t)100, ranges.size() - rIdx);
        toUnicodeStream += std::to_string(chunkCount) + " beginbfrange\n";
        for (size_t k = 0; k < chunkCount; ++k) {
            char buf[64];
            snprintf(buf, sizeof(buf), "<%04X> <%04X> <%04X>\n",
                     ranges[rIdx + k].first, ranges[rIdx + k].second, ranges[rIdx + k].first);
            toUnicodeStream += buf;
        }
        toUnicodeStream += "endbfrange\n";
    }

    toUnicodeStream += "endcmap\n";
    toUnicodeStream += "CMapName currentdict /CMap defineresource pop\n";
    toUnicodeStream += "end\nend\n";

    // 4. Allocate font object numbers
    uint32_t objToUnicode = ++maxObjNum;
    uint32_t objFontDescriptor = ++maxObjNum;
    uint32_t objDescendantFont = ++maxObjNum;
    uint32_t objType0Font = ++maxObjNum;

    // Buffer to accumulate the incremental update
    std::string incUpdate;
    incUpdate.reserve(256 * 1024);
    if (origFileSize > 0 && parser.m_bufferView.back() != '\n' && parser.m_bufferView.back() != '\r') {
        incUpdate.push_back('\n');
    }

    // Map of object number -> byte offset in destination file
    std::map<uint32_t, size_t> newOffsets;

    auto appendObject = [&](uint32_t objNum, const std::string& objBody) {
        newOffsets[objNum] = origFileSize + incUpdate.size();
        incUpdate += std::to_string(objNum) + " 0 obj\n";
        incUpdate += objBody;
        if (!objBody.empty() && objBody.back() != '\n') incUpdate += "\n";
        incUpdate += "endobj\n";
    };

    // Serialize Font Descriptor
    appendObject(objFontDescriptor,
        "<<\n"
        "  /Type /FontDescriptor\n"
        "  /FontName /LightPDF-Searchable\n"
        "  /Flags 4\n"
        "  /FontBBox [ 0 -200 1000 800 ]\n"
        "  /Ascent 800\n"
        "  /Descent -200\n"
        "  /CapHeight 700\n"
        "  /StemV 80\n"
        ">>"
    );

    // Serialize Descendant CIDFontType2
    appendObject(objDescendantFont,
        "<<\n"
        "  /Type /Font\n"
        "  /Subtype /CIDFontType2\n"
        "  /BaseFont /LightPDF-Searchable\n"
        "  /CIDSystemInfo << /Registry (Adobe) /Ordering (Identity) /Supplement 0 >>\n"
        "  /FontDescriptor " + std::to_string(objFontDescriptor) + " 0 R\n"
        "  /DW 1000\n"
        ">>"
    );

    // Serialize Type0 Composite Font
    appendObject(objType0Font,
        "<<\n"
        "  /Type /Font\n"
        "  /Subtype /Type0\n"
        "  /BaseFont /LightPDF-Searchable\n"
        "  /Encoding /Identity-H\n"
        "  /DescendantFonts [ " + std::to_string(objDescendantFont) + " 0 R ]\n"
        "  /ToUnicode " + std::to_string(objToUnicode) + " 0 R\n"
        ">>"
    );

    // Serialize /ToUnicode stream
    appendObject(objToUnicode,
        "<< /Length " + std::to_string(toUnicodeStream.size()) + " >>\n"
        "stream\r\n" + toUnicodeStream + "\r\nendstream"
    );

    // 5. For each OCR page, build invisible text stream and update page dictionary
    std::map<uint32_t, std::string> updatedResourceDicts; // cache updated indirect /Resources
    std::map<uint32_t, std::string> updatedFontDicts;     // cache updated indirect /Font dicts
    uint32_t objSaveState = 0;                            // shared "q\n" stream to isolate original CTM

    auto ensureSaveStateObj = [&]() -> uint32_t {
        if (objSaveState == 0) {
            objSaveState = ++maxObjNum;
            const std::string qStream = "q\n";
            appendObject(objSaveState,
                "<< /Length " + std::to_string(qStream.size()) + " >>\n"
                "stream\r\n" + qStream + "\r\nendstream"
            );
        }
        return objSaveState;
    };

    auto hasFocrKey = [](const std::string& dictBody) -> bool {
        size_t kp = 0, vp = 0;
        return FindTopLevelDictKey(dictBody, "/F_OCR", kp, vp);
    };

    auto injectFocrIntoResBody = [&](std::string& resBody) {
        size_t fontKeyPos = 0, fontValPos = 0;
        if (FindTopLevelDictKey(resBody, "/Font", fontKeyPos, fontValPos)) {
            if (fontValPos + 1 < resBody.size() && resBody[fontValPos] == '<' && resBody[fontValPos + 1] == '<') {
                size_t fDictEndExcl = FindMatchingDictEnd(resBody, fontValPos);
                if (fDictEndExcl != std::string::npos && fDictEndExcl >= fontValPos + 4) {
                    std::string fBody = resBody.substr(fontValPos + 2, fDictEndExcl - fontValPos - 4);
                    if (!hasFocrKey(fBody)) {
                        resBody.insert(fontValPos + 2, " /F_OCR " + std::to_string(objType0Font) + " 0 R ");
                    }
                    return;
                }
            } else {
                uint32_t fObjNum = 0;
                size_t fRefEnd = 0;
                if (ParseIndirectRefAt(resBody, fontValPos, fObjNum, fRefEnd) && fObjNum > 0) {
                    if (updatedFontDicts.find(fObjNum) == updatedFontDicts.end()) {
                        std::string fObjStr = parser.GetObjectString(fObjNum);
                        std::string fBody;
                        if (ExtractOuterDictBody(fObjStr, fBody)) {
                            if (!hasFocrKey(fBody)) {
                                fBody = " /F_OCR " + std::to_string(objType0Font) + " 0 R " + fBody;
                            }
                            updatedFontDicts[fObjNum] = "<< " + fBody + " >>";
                        }
                    }
                    return;
                }
            }
        }
        resBody += " /Font << /F_OCR " + std::to_string(objType0Font) + " 0 R >> ";
    };

    for (size_t pIdx = 0; pIdx < ocrPages.size(); ++pIdx) {
        const auto& pg = ocrPages[pIdx];
        if (pg.pageIndex >= parser.m_pageObjectNums.size()) continue;

        uint32_t pageObjNum = parser.m_pageObjectNums[pg.pageIndex];
        std::string pageDict = parser.GetObjectString(pageObjNum);
        if (pageDict.empty()) continue;

        // Parse page geometry (inheriting across multi-level /Parent nodes)
        float x0 = 0.0f, y0 = 0.0f, x1 = 595.28f, y1 = 841.89f;
        parser.WalkPageHierarchy(pageDict, [&](const std::string& dict) {
            return ParseBoxHelper(dict, "/CropBox", x0, y0, x1, y1) ||
                   ParseBoxHelper(dict, "/MediaBox", x0, y0, x1, y1);
        });
        float cropH = (std::max)(1.0f, y1 - y0);

        int rotate = 0;
        parser.WalkPageHierarchy(pageDict, [&](const std::string& dict) {
            size_t kp = 0, vp = 0;
            std::string b;
            if (ExtractOuterDictBody(dict, b) && FindTopLevelDictKey(b, "/Rotate", kp, vp)) {
                rotate = ParseRotateHelper(dict);
                return true;
            }
            return false;
        });
        int deltaDeg = (int)RotationUtils::NormalizeQuarterTurns(pg.rotationTurns) * 90;
        int effectiveRotate = (((rotate + deltaDeg) % 360) + 360) % 360;

        // Inspect existing /Contents streams so we can isolate any leaked CTM/graphics state
        std::string updatedPage = pageDict;
        std::string body;
        bool hasBody = ExtractOuterDictBody(updatedPage, body);
        size_t origCKeyPos = 0, origCValPos = 0, origCEndPos = 0;
        bool hasOrigContents = false;
        std::string origContentRefs;
        std::vector<uint32_t> origContentIds;

        if (hasBody && FindTopLevelDictKey(body, "/Contents", origCKeyPos, origCValPos) && origCValPos < body.size()) {
            if (body[origCValPos] == '[') {
                size_t bClose = body.find(']', origCValPos);
                if (bClose != std::string::npos) {
                    hasOrigContents = true;
                    origCEndPos = bClose + 1;
                    origContentRefs = body.substr(origCValPos + 1, bClose - origCValPos - 1);
                }
            } else {
                uint32_t cObjNum = 0;
                size_t refEnd = 0;
                if (ParseIndirectRefAt(body, origCValPos, cObjNum, refEnd)) {
                    hasOrigContents = true;
                    origCEndPos = refEnd;
                    std::string cObjRaw = StripObjWrapper(parser.GetObjectString(cObjNum));
                    if (!cObjRaw.empty() && cObjRaw.front() == '[' && cObjRaw.back() == ']') {
                        origContentRefs = cObjRaw.substr(1, cObjRaw.size() - 2);
                    } else {
                        origContentRefs = body.substr(origCValPos, refEnd - origCValPos);
                    }
                }
            }
            if (!origContentRefs.empty()) {
                size_t scan = 0;
                while (scan < origContentRefs.size()) {
                    while (scan < origContentRefs.size() && (origContentRefs[scan] == ' ' || origContentRefs[scan] == '\t' || origContentRefs[scan] == '\r' || origContentRefs[scan] == '\n')) ++scan;
                    uint32_t cid = 0;
                    size_t cEnd = 0;
                    if (ParseIndirectRefAt(origContentRefs, scan, cid, cEnd)) {
                        origContentIds.push_back(cid);
                        scan = cEnd;
                    } else {
                        while (scan < origContentRefs.size() && origContentRefs[scan] != ' ' && origContentRefs[scan] != '\t' && origContentRefs[scan] != '\r' && origContentRefs[scan] != '\n') ++scan;
                    }
                }
            }
        }

        int extraUnclosedQ = 0;
        for (uint32_t cid : origContentIds) {
            std::vector<uint8_t> sBytes;
            if (parser.GetObjectStreamData(cid, sBytes) && !sBytes.empty()) {
                extraUnclosedQ += CountUnclosedQDepth(sBytes);
                if (extraUnclosedQ > 32) { extraUnclosedQ = 32; break; }
            }
        }

        // Build invisible text content stream in clean Identity user space
        std::string contentStream;
        if (!origContentIds.empty()) {
            // Pop any unclosed q's from original stream(s), plus the wrapper q we prepended
            for (int qi = 0; qi < 1 + extraUnclosedQ; ++qi) {
                contentStream += "Q\n";
            }
        }
        contentStream += "q\n";
        contentStream += "3 Tr\n"; // Invisible mode: neither fill nor stroke

        auto hasArabicLetters = [](const std::wstring& str) -> bool {
            for (wchar_t ch : str) {
                if ((ch >= 0x0621 && ch <= 0x064A) ||
                    (ch >= 0x066E && ch <= 0x06D3) ||
                    (ch >= 0xFB50 && ch <= 0xFDFF) ||
                    (ch >= 0xFE70 && ch <= 0xFEFF)) {
                    return true;
                }
            }
            return false;
        };

        const float ptScale = 72.0f / 96.0f;

        for (const auto& wd : pg.words) {
            if (wd.text.empty()) continue;

            float dipLeft = wd.dipRect.left;
            float dipTop = wd.dipRect.top;
            float dipRight = wd.dipRect.right;
            float dipBottom = wd.dipRect.bottom;
            float dipW = dipRight - dipLeft;
            float dipH = dipBottom - dipTop;
            if (dipW <= 0.5f || dipH <= 0.5f) continue;

            float pdfW = dipW * ptScale;
            float pdfH = dipH * ptScale;
            float fontSize = (std::max)(2.1f, pdfH / 1.10f);
            float dipBaseline = dipTop + dipH * 0.80f;

            // Emit properly oriented text matrix for each page rotation so reading advance matches dipW
            int tmA = 1, tmB = 0, tmC = 0, tmD = 1;
            float originX = 0.0f, originY = 0.0f;
            if (effectiveRotate == 90) {
                tmA = 0; tmB = 1; tmC = -1; tmD = 0;
                originX = x0 + dipBaseline * ptScale;
                originY = y0 + dipLeft * ptScale;
            } else if (effectiveRotate == 180) {
                tmA = -1; tmB = 0; tmC = 0; tmD = -1;
                originX = x1 - dipLeft * ptScale;
                originY = y0 + dipBaseline * ptScale;
            } else if (effectiveRotate == 270) {
                tmA = 0; tmB = -1; tmC = 1; tmD = 0;
                originX = x1 - dipBaseline * ptScale;
                originY = y1 - dipLeft * ptScale;
            } else {
                tmA = 1; tmB = 0; tmC = 0; tmD = 1;
                originX = x0 + dipLeft * ptScale;
                originY = y0 + (cropH - dipBaseline * ptScale);
            }

            if (hasArabicLetters(wd.text)) {
                // Arabic / RTL text:
                // Emit individual glyphs stepped right-to-left along the true reading direction
                float charW = (wd.text.size() > 0) ? (pdfW / (float)wd.text.size()) : pdfW;
                float charTz = (fontSize > 0.0f) ? (charW / fontSize) * 100.0f : 100.0f;
                if (charTz < 5.0f) charTz = 5.0f;
                if (charTz > 2000.0f) charTz = 2000.0f;

                char fBuf[128];
                snprintf(fBuf, sizeof(fBuf), "BT\n/F_OCR %.2f Tf\n%.2f Tz\n", fontSize, charTz);
                contentStream += fBuf;

                for (size_t ci = 0; ci < wd.text.size(); ++ci) {
                    float offset = (float)(wd.text.size() - 1 - ci) * charW;
                    float gx = originX + offset * (float)tmA;
                    float gy = originY + offset * (float)tmB;
                    char opBuf[128];
                    snprintf(opBuf, sizeof(opBuf), "%d %d %d %d %.2f %.2f Tm\n<%04X> Tj\n",
                             tmA, tmB, tmC, tmD, gx, gy, (uint16_t)wd.text[ci]);
                    contentStream += opBuf;
                }
                contentStream += "ET\n";
            } else {
                // LTR words (Latin, digits, symbols)
                float unscaledW = (float)wd.text.size() * fontSize;
                float tz = (unscaledW > 0.0f) ? (pdfW / unscaledW) * 100.0f : 100.0f;
                if (tz < 5.0f) tz = 5.0f;
                if (tz > 2000.0f) tz = 2000.0f;

                std::string hexText;
                for (wchar_t ch : wd.text) {
                    char hexBuf[8];
                    snprintf(hexBuf, sizeof(hexBuf), "%04X", (uint16_t)ch);
                    hexText += hexBuf;
                }

                char opBuf[256];
                snprintf(opBuf, sizeof(opBuf), "BT\n/F_OCR %.2f Tf\n%.2f Tz\n%d %d %d %d %.2f %.2f Tm\n<%s> Tj\nET\n",
                         fontSize, tz, tmA, tmB, tmC, tmD, originX, originY, hexText.c_str());
                contentStream += opBuf;
            }
        }

        contentStream += "Q\n";

        // Create new content stream object
        uint32_t objContent = ++maxObjNum;
        appendObject(objContent,
            "<< /Length " + std::to_string(contentStream.size()) + " >>\n"
            "stream\r\n" + contentStream + "\r\nendstream"
        );

        // Update Page dictionary cleanly using exact token-boundary & balanced-dict helpers
        if (hasBody) {
            // a. Wrap existing /Contents in q ... Q isolation so leaked CTMs never shift/flip OCR
            if (hasOrigContents && !origContentIds.empty()) {
                uint32_t saveObj = ensureSaveStateObj();
                std::string newArray = "[ " + std::to_string(saveObj) + " 0 R " + origContentRefs + " " + std::to_string(objContent) + " 0 R ]";
                body.replace(origCValPos, origCEndPos - origCValPos, newArray);
            } else if (hasOrigContents) {
                std::string newArray = "[ " + origContentRefs + " " + std::to_string(objContent) + " 0 R ]";
                body.replace(origCValPos, origCEndPos - origCValPos, newArray);
            } else {
                body += " /Contents " + std::to_string(objContent) + " 0 R ";
            }

            // b. Update /Resources (direct indirect, direct inline, or inherited from /Parent)
            size_t rKeyPos = 0, rValPos = 0;
            if (FindTopLevelDictKey(body, "/Resources", rKeyPos, rValPos) && rValPos < body.size()) {
                uint32_t resObjNum = 0;
                size_t resRefEnd = 0;
                if (ParseIndirectRefAt(body, rValPos, resObjNum, resRefEnd) && resObjNum > 0) {
                    if (updatedResourceDicts.find(resObjNum) == updatedResourceDicts.end()) {
                        std::string resStr = parser.GetObjectString(resObjNum);
                        std::string resBody;
                        if (ExtractOuterDictBody(resStr, resBody)) {
                            injectFocrIntoResBody(resBody);
                            updatedResourceDicts[resObjNum] = "<< " + resBody + " >>";
                        }
                    }
                } else if (rValPos + 1 < body.size() && body[rValPos] == '<' && body[rValPos + 1] == '<') {
                    size_t rDictEndExcl = FindMatchingDictEnd(body, rValPos);
                    if (rDictEndExcl != std::string::npos && rDictEndExcl >= rValPos + 4) {
                        std::string resBody = body.substr(rValPos + 2, rDictEndExcl - rValPos - 4);
                        injectFocrIntoResBody(resBody);
                        body.replace(rValPos, rDictEndExcl - rValPos, "<< " + resBody + " >>");
                    }
                }
            } else {
                bool handledInherited = false;
                uint32_t curParent = 0;
                if (parser.FindIndirectRef(pageDict, "/Parent", curParent)) {
                    for (int depth = 0; depth < 5 && curParent > 0; ++depth) {
                        std::string parentDict = parser.GetObjectString(curParent);
                        std::string parentBody;
                        if (ExtractOuterDictBody(parentDict, parentBody)) {
                            size_t prKeyPos = 0, prValPos = 0;
                            if (FindTopLevelDictKey(parentBody, "/Resources", prKeyPos, prValPos) && prValPos < parentBody.size()) {
                                uint32_t prObjNum = 0;
                                size_t prRefEnd = 0;
                                if (ParseIndirectRefAt(parentBody, prValPos, prObjNum, prRefEnd) && prObjNum > 0) {
                                    if (updatedResourceDicts.find(prObjNum) == updatedResourceDicts.end()) {
                                        std::string resStr = parser.GetObjectString(prObjNum);
                                        std::string resBody;
                                        if (ExtractOuterDictBody(resStr, resBody)) {
                                            injectFocrIntoResBody(resBody);
                                            updatedResourceDicts[prObjNum] = "<< " + resBody + " >>";
                                        }
                                    }
                                    handledInherited = true;
                                    break;
                                } else if (prValPos + 1 < parentBody.size() && parentBody[prValPos] == '<' && parentBody[prValPos + 1] == '<') {
                                    size_t prDictEndExcl = FindMatchingDictEnd(parentBody, prValPos);
                                    if (prDictEndExcl != std::string::npos && prDictEndExcl >= prValPos + 4) {
                                        std::string resBody = parentBody.substr(prValPos + 2, prDictEndExcl - prValPos - 4);
                                        injectFocrIntoResBody(resBody);
                                        body += " /Resources << " + resBody + " >> ";
                                        handledInherited = true;
                                        break;
                                    }
                                }
                            }
                        }
                        uint32_t nextParent = 0;
                        if (!parser.FindIndirectRef(parentDict, "/Parent", nextParent)) break;
                        curParent = nextParent;
                    }
                }
                if (!handledInherited) {
                    body += " /Resources << /Font << /F_OCR " + std::to_string(objType0Font) + " 0 R >> >> ";
                }
            }

            if (deltaDeg != 0) {
                size_t rotKeyPos = 0, rotValPos = 0;
                if (FindTopLevelDictKey(body, "/Rotate", rotKeyPos, rotValPos) && rotValPos < body.size()) {
                    size_t valEnd = rotValPos;
                    if (body[valEnd] == '-' || body[valEnd] == '+') ++valEnd;
                    while (valEnd < body.size() && body[valEnd] >= '0' && body[valEnd] <= '9') ++valEnd;
                    if (valEnd > rotValPos) {
                        body.replace(rotValPos, valEnd - rotValPos, std::to_string(effectiveRotate));
                    }
                } else {
                    body += " /Rotate " + std::to_string(effectiveRotate) + " ";
                }
            }

            updatedPage = "<< " + body + " >>";
        }

        appendObject(pageObjNum, updatedPage);

        if (progressCallback) {
            float pct = 0.1f + 0.7f * ((float)(pIdx + 1) / (float)ocrPages.size());
            progressCallback(pct, L"Injecting searchable text layer...");
        }
    }

    // Append any updated indirect resource and font dictionary objects
    for (const auto& kv : updatedResourceDicts) {
        appendObject(kv.first, kv.second);
    }
    for (const auto& kv : updatedFontDicts) {
        appendObject(kv.first, kv.second);
    }

    // 6. Append ISO 32000-1 §7.5.8.2 XRef stream (for PDF 1.5+ XRef-stream inputs) or classic XRef table
    size_t startXrefOffset = origFileSize + incUpdate.size();
    if (parser.m_usesXRefStream) {
        uint32_t objXRefStm = ++maxObjNum;
        newOffsets[objXRefStm] = startXrefOffset;

        std::vector<uint32_t> modObjs;
        modObjs.reserve(newOffsets.size());
        for (const auto& kv : newOffsets) {
            modObjs.push_back(kv.first);
        }
        std::sort(modObjs.begin(), modObjs.end());

        std::string indexStr;
        std::string streamBytes;
        streamBytes.reserve(modObjs.size() * 7);

        size_t idx = 0;
        while (idx < modObjs.size()) {
            uint32_t first = modObjs[idx];
            size_t count = 1;
            while (idx + count < modObjs.size() && modObjs[idx + count] == first + count) {
                ++count;
            }
            if (!indexStr.empty()) indexStr.push_back(' ');
            indexStr += std::to_string(first) + " " + std::to_string(count);
            for (size_t k = 0; k < count; ++k) {
                uint64_t off = static_cast<uint64_t>(newOffsets[static_cast<uint32_t>(first + k)]);
                streamBytes.push_back(static_cast<char>(0x01)); // type 1: uncompressed in-use object
                streamBytes.push_back(static_cast<char>((off >> 24) & 0xFF));
                streamBytes.push_back(static_cast<char>((off >> 16) & 0xFF));
                streamBytes.push_back(static_cast<char>((off >> 8) & 0xFF));
                streamBytes.push_back(static_cast<char>(off & 0xFF));
                streamBytes.push_back(static_cast<char>(0x00));
                streamBytes.push_back(static_cast<char>(0x00));
            }
            idx += count;
        }

        incUpdate += std::to_string(objXRefStm) + " 0 obj\n<<\n";
        incUpdate += "  /Type /XRef\n";
        incUpdate += "  /Size " + std::to_string(maxObjNum + 1) + "\n";
        incUpdate += "  /W [ 1 4 2 ]\n";
        incUpdate += "  /Index [ " + indexStr + " ]\n";
        if (rootObjNum > 0) {
            incUpdate += "  /Root " + std::to_string(rootObjNum) + " 0 R\n";
        }
        if (infoObjNum > 0) {
            incUpdate += "  /Info " + std::to_string(infoObjNum) + " 0 R\n";
        }
        if (oldStartXref > 0) {
            incUpdate += "  /Prev " + std::to_string(oldStartXref) + "\n";
        }
        if (!idStr.empty()) {
            incUpdate += "  /ID " + idStr + "\n";
        }
        incUpdate += "  /Length " + std::to_string(streamBytes.size()) + "\n";
        incUpdate += ">>\nstream\n";
        incUpdate.append(streamBytes.data(), streamBytes.size());
        incUpdate += "\nendstream\nendobj\n";
        incUpdate += "startxref\n";
        incUpdate += std::to_string(startXrefOffset) + "\n";
        incUpdate += "%%EOF\n";
    } else {
        incUpdate += "xref\n";

        // Collect all updated object IDs
        std::vector<uint32_t> modObjs;
        for (const auto& kv : newOffsets) {
            modObjs.push_back(kv.first);
        }
        std::sort(modObjs.begin(), modObjs.end());

        // Group into contiguous sub-sections
        size_t idx = 0;
        while (idx < modObjs.size()) {
            uint32_t first = modObjs[idx];
            size_t count = 1;
            while (idx + count < modObjs.size() && modObjs[idx + count] == first + count) {
                count++;
            }
            incUpdate += std::to_string(first) + " " + std::to_string(count) + "\n";
            for (size_t k = 0; k < count; ++k) {
                char entryBuf[32];
                snprintf(entryBuf, sizeof(entryBuf), "%010llu 00000 n \n", (unsigned long long)newOffsets[static_cast<uint32_t>(first + k)]);
                incUpdate += entryBuf;
            }
            idx += count;
        }

        // Trailer
        incUpdate += "trailer\n<<\n";
        incUpdate += "  /Size " + std::to_string(maxObjNum + 1) + "\n";
        if (rootObjNum > 0) {
            incUpdate += "  /Root " + std::to_string(rootObjNum) + " 0 R\n";
        }
        if (infoObjNum > 0) {
            incUpdate += "  /Info " + std::to_string(infoObjNum) + " 0 R\n";
        }
        if (oldStartXref > 0) {
            incUpdate += "  /Prev " + std::to_string(oldStartXref) + "\n";
        }
        if (!idStr.empty()) {
            incUpdate += "  /ID " + idStr + "\n";
        }
        incUpdate += ">>\n";
        incUpdate += "startxref\n";
        incUpdate += std::to_string(startXrefOffset) + "\n";
        incUpdate += "%%EOF\n";
    }

    // 7. Write to destination file
    bool isOverwrite = (_wcsicmp(srcPdfPath.c_str(), dstPdfPath.c_str()) == 0);
    std::wstring writeTarget = isOverwrite ? MakeUniqueTempPath(srcPdfPath) : dstPdfPath;

    if (progressCallback) progressCallback(0.9f, L"Writing searchable PDF...");

    {
        std::ofstream out(writeTarget, std::ios::binary);
        if (!out.is_open()) {
            return false;
        }
        // Write original bytes
        out.write(parser.m_bufferView.data(), parser.m_bufferView.size());
        // Append incremental update
        out.write(incUpdate.data(), incUpdate.size());
        out.close();
    }

    // Verify written file is non-empty (64-bit safe)
    WIN32_FILE_ATTRIBUTE_DATA fad = {};
    uint64_t expectedSize = static_cast<uint64_t>(origFileSize) + static_cast<uint64_t>(incUpdate.size());
    uint64_t actualSize = 0;
    bool gotAttrs = (GetFileAttributesExW(writeTarget.c_str(), GetFileExInfoStandard, &fad) != 0);
    if (gotAttrs) {
        actualSize = (static_cast<uint64_t>(fad.nFileSizeHigh) << 32) | static_cast<uint64_t>(fad.nFileSizeLow);
    }
    if (!gotAttrs || actualSize < expectedSize) {
        if (isOverwrite) DeleteFileW(writeTarget.c_str());
        return false;
    }

    // Release parser handle before possible file replacement
    parser.Close();

    if (isOverwrite) {
        if (!ReplaceFileW(srcPdfPath.c_str(), writeTarget.c_str(), nullptr, REPLACEFILE_IGNORE_MERGE_ERRORS, nullptr, nullptr)) {
            // Fallback: MoveFileEx with replace
            if (!MoveFileExW(writeTarget.c_str(), srcPdfPath.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
                DeleteFileW(writeTarget.c_str());
                return false;
            }
        }
    }

    if (progressCallback) progressCallback(1.0f, L"Done");
    return true;
}
