/**
 * @file pdf_search.cpp
 * @brief Background multithreaded PDF text search engine, Arabic script normalization, and OCR fallback.
 */

#include "pdf_search.hpp"
#include "common_utils.hpp"
#include <cwctype>
#include <algorithm>
#include <chrono>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Globalization.h>
#include <winrt/Windows.Media.Ocr.h>

PdfSearchEngine::PdfSearchEngine() = default;

PdfSearchEngine::~PdfSearchEngine() {
    Cancel();
}

void PdfSearchEngine::Cancel() {
    m_cancelToken = true;
    if (m_workerThread.joinable()) {
        m_workerThread.join();
    }
    m_isSearching = false;
}

void PdfSearchEngine::Clear() {
    Cancel();
    std::lock_guard<std::mutex> lock(m_mutex);
    m_matches.clear();
    m_activeMatchIndex = -1;
    m_currentQuery.clear();
    m_hasScannedPages = false;
}

uint32_t PdfSearchEngine::GetTotalMatches() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return (uint32_t)m_matches.size();
}

int PdfSearchEngine::GetActiveMatchIndex() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_activeMatchIndex;
}

SearchMatch PdfSearchEngine::GetActiveMatch() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_activeMatchIndex >= 0 && (size_t)m_activeMatchIndex < m_matches.size()) {
        return m_matches[m_activeMatchIndex];
    }
    return SearchMatch{};
}

std::vector<SearchMatch> PdfSearchEngine::GetMatchesForPage(uint32_t pageIndex) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    std::vector<SearchMatch> result;
    for (const auto& m : m_matches) {
        if (m.pageIndex == pageIndex) {
            result.push_back(m);
        }
    }
    return result;
}

std::vector<SearchMatch> PdfSearchEngine::GetAllMatches() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_matches;
}

bool PdfSearchEngine::NextMatch() {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_matches.empty()) return false;
    m_activeMatchIndex = (m_activeMatchIndex + 1) % (int)m_matches.size();
    return true;
}

bool PdfSearchEngine::PrevMatch() {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_matches.empty()) return false;
    m_activeMatchIndex = (m_activeMatchIndex <= 0) ? (int)m_matches.size() - 1 : m_activeMatchIndex - 1;
    return true;
}

std::wstring PdfSearchEngine::GetCurrentQuery() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_currentQuery;
}

void PdfSearchEngine::StartSearch(
    HWND hwndNotify,
    const std::wstring& filePath,
    uint32_t totalPages,
    const std::wstring& query,
    bool matchCase,
    bool ocrEnabled,
    winrt::Windows::Data::Pdf::PdfDocument doc,
    std::shared_ptr<PageTextCache> textCache,
    std::vector<uint8_t> pageRotations,
    OcrLanguagePreference ocrLang
) {
    Cancel();

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_matches.clear();
        m_activeMatchIndex = -1;
        m_currentQuery = query;
        m_currentMatchCase = matchCase;
        m_hasScannedPages = false;
    }

    if (query.empty() || filePath.empty() || totalPages == 0) {
        PostMessageW(hwndNotify, WM_APP_SEARCH_UPDATE, 0, 0);
        return;
    }

    m_cancelToken = false;
    m_isSearching = true;

    m_workerThread = std::thread(
        &PdfSearchEngine::SearchWorker,
        this,
        hwndNotify,
        filePath,
        totalPages,
        query,
        matchCase,
        ocrEnabled,
        doc,
        textCache,
        std::move(pageRotations),
        ocrLang
    );
}

static std::wstring ToUpperStr(const std::wstring& s) {
    std::wstring result = s;
    for (wchar_t& c : result) {
        c = (wchar_t)towupper(c);
    }
    return result;
}

bool ContainsArabic(const std::wstring& str) {
    for (wchar_t ch : str) {
        if ((ch >= 0x0600 && ch <= 0x06FF) ||
            (ch >= 0x0750 && ch <= 0x077F) ||
            (ch >= 0x08A0 && ch <= 0x08FF) ||
            (ch >= 0xFB50 && ch <= 0xFDFF) ||
            (ch >= 0xFE70 && ch <= 0xFEFF)) {
            return true;
        }
    }
    return false;
}

bool HasArabicLetters(const std::wstring& str) {
    for (wchar_t ch : str) {
        if ((ch >= 0x0621 && ch <= 0x064A) ||
            (ch >= 0x0671 && ch <= 0x06D3) ||
            (ch >= 0xFB50 && ch <= 0xFDFF) ||
            (ch >= 0xFE70 && ch <= 0xFEFF)) {
            return true;
        }
    }
    return false;
}

static void ToUpperInPlace(const std::wstring& s, std::wstring& out) {
    out.resize(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        out[i] = (wchar_t)towupper(s[i]);
    }
}

void NormalizeArabic(const std::wstring& in, std::wstring& out, std::vector<size_t>* outCharMap) {
    out.clear();
    out.reserve(in.size());
    if (outCharMap) {
        outCharMap->clear();
        outCharMap->reserve(in.size());
    }

    for (size_t i = 0; i < in.size(); ++i) {
        wchar_t ch = in[i];

        // 1. Strip Tashkeel diacritics & Tatweel
        if ((ch >= 0x064B && ch <= 0x0652) || ch == 0x0640 || ch == 0x0670) {
            continue;
        }

        // 2. Normalize Arabic-Indic digits (0x0660 - 0x0669) to ASCII '0' - '9'
        if (ch >= 0x0660 && ch <= 0x0669) {
            ch = L'0' + (ch - 0x0660);
        }
        // Eastern Arabic-Indic digits (0x06F0 - 0x06F9) to ASCII '0' - '9'
        else if (ch >= 0x06F0 && ch <= 0x06F9) {
            ch = L'0' + (ch - 0x06F0);
        }

        // 3. Map Presentation Forms-B (0xFE80 - 0xFEF4) to standard Arabic Unicode (0x0621 - 0x064A)
        static const wchar_t kFormsBMap[117] = {
            0x0621,                         // 0xFE80 (Hamza)
            0x0622, 0x0622,                 // 0xFE81 - 0xFE82 (Alef with Madda)
            0x0623, 0x0623,                 // 0xFE83 - 0xFE84 (Alef with Hamza Above)
            0x0624, 0x0624,                 // 0xFE85 - 0xFE86 (Waw with Hamza Above)
            0x0625, 0x0625,                 // 0xFE87 - 0xFE88 (Alef with Hamza Below)
            0x0626, 0x0626, 0x0626, 0x0626, // 0xFE89 - 0xFE8C (Yeh with Hamza Above)
            0x0627, 0x0627,                 // 0xFE8D - 0xFE8E (Alef)
            0x0628, 0x0628, 0x0628, 0x0628, // 0xFE8F - 0xFE92 (Beh)
            0x0629, 0x0629,                 // 0xFE93 - 0xFE94 (Teh Marbuta)
            0x062A, 0x062A, 0x062A, 0x062A, // 0xFE95 - 0xFE98 (Teh)
            0x062B, 0x062B, 0x062B, 0x062B, // 0xFE99 - 0xFE9C (Theh)
            0x062C, 0x062C, 0x062C, 0x062C, // 0xFE9D - 0xFEA0 (Jeem)
            0x062D, 0x062D, 0x062D, 0x062D, // 0xFEA1 - 0xFEA4 (Hah)
            0x062E, 0x062E, 0x062E, 0x062E, // 0xFEA5 - 0xFEA8 (Khah)
            0x062F, 0x062F,                 // 0xFEA9 - 0xFEAA (Dal)
            0x0630, 0x0630,                 // 0xFEAB - 0xFEAC (Thal)
            0x0631, 0x0631,                 // 0xFEAD - 0xFEAE (Reh)
            0x0632, 0x0632,                 // 0xFEAF - 0xFEB0 (Zain)
            0x0633, 0x0633, 0x0633, 0x0633, // 0xFEB1 - 0xFEB4 (Seen)
            0x0634, 0x0634, 0x0634, 0x0634, // 0xFEB5 - 0xFEB8 (Sheen)
            0x0635, 0x0635, 0x0635, 0x0635, // 0xFEB9 - 0xFEBC (Sad)
            0x0636, 0x0636, 0x0636, 0x0636, // 0xFEBD - 0xFEC0 (Dad)
            0x0637, 0x0637, 0x0637, 0x0637, // 0xFEC1 - 0xFEC4 (Tah)
            0x0638, 0x0638, 0x0638, 0x0638, // 0xFEC5 - 0xFEC8 (Zah)
            0x0639, 0x0639, 0x0639, 0x0639, // 0xFEC9 - 0xFECC (Ain)
            0x063A, 0x063A, 0x063A, 0x063A, // 0xFECD - 0xFED0 (Ghain)
            0x0641, 0x0641, 0x0641, 0x0641, // 0xFED1 - 0xFED4 (Feh)
            0x0642, 0x0642, 0x0642, 0x0642, // 0xFED5 - 0xFED8 (Qaf)
            0x0643, 0x0643, 0x0643, 0x0643, // 0xFED9 - 0xFEDC (Kaf)
            0x0644, 0x0644, 0x0644, 0x0644, // 0xFEDD - 0xFEE0 (Lam)
            0x0645, 0x0645, 0x0645, 0x0645, // 0xFEE1 - 0xFEE4 (Meem)
            0x0646, 0x0646, 0x0646, 0x0646, // 0xFEE5 - 0xFEE8 (Noon)
            0x0647, 0x0647, 0x0647, 0x0647, // 0xFEE9 - 0xFEEC (Heh)
            0x0648, 0x0648,                 // 0xFEED - 0xFEEE (Waw)
            0x0649, 0x0649,                 // 0xFEEF - 0xFEF0 (Alef Maksura)
            0x064A, 0x064A, 0x064A, 0x064A  // 0xFEF1 - 0xFEF4 (Yeh)
        };
        if (ch >= 0xFE80 && ch <= 0xFEF4) {
            ch = kFormsBMap[ch - 0xFE80];
        }

        // Handle Lam-Alef ligatures in Forms-B
        if (ch >= 0xFEF5 && ch <= 0xFEFC) {
            out.push_back(0x0644); // Lam
            if (outCharMap) outCharMap->push_back(i);
            out.push_back(0x0627); // Alef
            if (outCharMap) outCharMap->push_back(i);
            continue;
        }

        // 3. Normalize Alef variants: أ, إ, آ, ٱ -> bare Alef ا
        if (ch == 0x0622 || ch == 0x0623 || ch == 0x0625 || ch == 0x0671) {
            ch = 0x0627;
        }
        // 4. Normalize Yaa / Alef Maksura: ى -> ي
        else if (ch == 0x0649) {
            ch = 0x064A;
        }
        // 5. Normalize Taa Marbuta: ة -> ه
        else if (ch == 0x0629) {
            ch = 0x0647;
        }

        out.push_back(ch);
        if (outCharMap) {
            outCharMap->push_back(i);
        }
    }
}

std::wstring NormalizeArabic(const std::wstring& in, std::vector<size_t>* outCharMap) {
    std::wstring out;
    NormalizeArabic(in, out, outCharMap);
    return out;
}

BilingualOcrEngines CreateBilingualOcrEngines(OcrLanguagePreference pref) {
    BilingualOcrEngines engines;
    const bool wantArabic = (pref == OcrLanguagePreference::AutoBilingual || pref == OcrLanguagePreference::ArabicOnly);
    const bool wantEnglish = (pref == OcrLanguagePreference::AutoBilingual || pref == OcrLanguagePreference::EnglishOnly);

    if (wantArabic) {
        try {
            auto arLang = winrt::Windows::Globalization::Language(L"ar-SA");
            if (winrt::Windows::Media::Ocr::OcrEngine::IsLanguageSupported(arLang)) {
                engines.arEngine = winrt::Windows::Media::Ocr::OcrEngine::TryCreateFromLanguage(arLang);
            }
            if (!engines.arEngine) {
                auto arGen = winrt::Windows::Globalization::Language(L"ar");
                if (winrt::Windows::Media::Ocr::OcrEngine::IsLanguageSupported(arGen)) {
                    engines.arEngine = winrt::Windows::Media::Ocr::OcrEngine::TryCreateFromLanguage(arGen);
                }
            }
        } catch (...) {}
    }

    if (wantEnglish || (pref == OcrLanguagePreference::ArabicOnly && !engines.arEngine)) {
        try {
            if (wantEnglish) {
                auto enLang = winrt::Windows::Globalization::Language(L"en-US");
                if (winrt::Windows::Media::Ocr::OcrEngine::IsLanguageSupported(enLang)) {
                    engines.enEngine = winrt::Windows::Media::Ocr::OcrEngine::TryCreateFromLanguage(enLang);
                }
            }
            if (!engines.enEngine) {
                engines.enEngine = winrt::Windows::Media::Ocr::OcrEngine::TryCreateFromUserProfileLanguages();
            }
        } catch (...) {}
    }

    return engines;
}

bool ExtractBilingualPageOcr(
    winrt::Windows::Data::Pdf::PdfPage page,
    uint32_t pageIndex,
    float pageWidthDip,
    float pageHeightDip,
    winrt::Windows::Media::Ocr::OcrEngine arEngine,
    winrt::Windows::Media::Ocr::OcrEngine enEngine,
    OcrPageItem& outOcrPage,
    float scale,
    uint8_t rotationTurns
) {
    uint8_t normTurns = RotationUtils::NormalizeQuarterTurns(rotationTurns);
    D2D1_SIZE_F dispPageSize = RotationUtils::GetRotatedSize(D2D1::SizeF(pageWidthDip, pageHeightDip), normTurns);

    outOcrPage.pageIndex = pageIndex;
    outOcrPage.pageWidthDip = dispPageSize.width;
    outOcrPage.pageHeightDip = dispPageSize.height;
    outOcrPage.rotationTurns = normTurns;
    outOcrPage.words.clear();

    if (!page || (!arEngine && !enEngine)) {
        return false;
    }

    try {
        winrt::Windows::Storage::Streams::InMemoryRandomAccessStream stream;
        winrt::Windows::Data::Pdf::PdfPageRenderOptions options;
        if (scale > 1.0f) {
            options.DestinationWidth((uint32_t)(pageWidthDip * scale));
            options.DestinationHeight((uint32_t)(pageHeightDip * scale));
            page.RenderToStreamAsync(stream, options).get();
        } else {
            page.RenderToStreamAsync(stream).get();
        }

        auto decoder = winrt::Windows::Graphics::Imaging::BitmapDecoder::CreateAsync(stream).get();
        auto runOcrPass = [&](uint8_t turns, std::vector<OcrWordItem>& outWords, size_t& outScore) -> bool {
            outWords.clear();
            outScore = 0;
            uint8_t passTurns = RotationUtils::NormalizeQuarterTurns(turns);
            D2D1_SIZE_F turnSize = RotationUtils::GetRotatedSize(D2D1::SizeF(pageWidthDip, pageHeightDip), passTurns);

            winrt::Windows::Graphics::Imaging::SoftwareBitmap bitmap{ nullptr };
            if (passTurns != 0) {
                winrt::Windows::Graphics::Imaging::BitmapTransform transform;
                if (passTurns == 1) {
                    transform.Rotation(winrt::Windows::Graphics::Imaging::BitmapRotation::Clockwise90Degrees);
                } else if (passTurns == 2) {
                    transform.Rotation(winrt::Windows::Graphics::Imaging::BitmapRotation::Clockwise180Degrees);
                } else {
                    transform.Rotation(winrt::Windows::Graphics::Imaging::BitmapRotation::Clockwise270Degrees);
                }
                bitmap = decoder.GetSoftwareBitmapAsync(
                    decoder.BitmapPixelFormat(),
                    decoder.BitmapAlphaMode(),
                    transform,
                    winrt::Windows::Graphics::Imaging::ExifOrientationMode::IgnoreExifOrientation,
                    winrt::Windows::Graphics::Imaging::ColorManagementMode::DoNotColorManage
                ).get();
            } else {
                bitmap = decoder.GetSoftwareBitmapAsync().get();
            }
            if (!bitmap) return false;

            float effectiveScaleX = (bitmap.PixelWidth() > 0) ? (turnSize.width / (float)bitmap.PixelWidth()) : (1.0f / scale);
            float effectiveScaleY = (bitmap.PixelHeight() > 0) ? (turnSize.height / (float)bitmap.PixelHeight()) : (1.0f / scale);

            // 1. Process Arabic OCR pass
            if (arEngine) {
                auto arResult = arEngine.RecognizeAsync(bitmap).get();
                for (auto line : arResult.Lines()) {
                    std::vector<OcrWordItem> lineWords;
                    for (auto word : line.Words()) {
                        std::wstring wordText = std::wstring(word.Text());
                        auto r = word.BoundingRect();
                        D2D1_RECT_F wRect = D2D1::RectF(
                            r.X * effectiveScaleX,
                            r.Y * effectiveScaleY,
                            (r.X + r.Width) * effectiveScaleX,
                            (r.Y + r.Height) * effectiveScaleY
                        );
                        lineWords.push_back({ std::move(wordText), wRect });
                    }

                    // If line contains Arabic characters, sort words from right to left (descending X)
                    if (ContainsArabic(std::wstring(line.Text()))) {
                        std::sort(lineWords.begin(), lineWords.end(), [](const OcrWordItem& a, const OcrWordItem& b) {
                            return a.dipRect.left > b.dipRect.left;
                        });
                    }

                    for (auto& wb : lineWords) {
                        outWords.push_back(std::move(wb));
                    }
                }
            }

            // 2. Process English/Latin OCR pass (capturing URLs, emails, technical terms)
            if (enEngine) {
                auto enResult = enEngine.RecognizeAsync(bitmap).get();
                for (auto line : enResult.Lines()) {
                    for (auto word : line.Words()) {
                        std::wstring wText = std::wstring(word.Text());
                        // Filter for tokens containing Latin letters or digits
                        bool hasLatinOrAlnum = false;
                        for (wchar_t ch : wText) {
                            if ((ch >= L'a' && ch <= L'z') || (ch >= L'A' && ch <= L'Z') || ch == L'@' || ch == L'.') {
                                hasLatinOrAlnum = true;
                                break;
                            }
                        }
                        if (!hasLatinOrAlnum) continue;

                        auto r = word.BoundingRect();
                        D2D1_RECT_F wRect = D2D1::RectF(
                            r.X * effectiveScaleX,
                            r.Y * effectiveScaleY,
                            (r.X + r.Width) * effectiveScaleX,
                            (r.Y + r.Height) * effectiveScaleY
                        );

                        // Check for overlap with already registered Arabic words
                        bool overlaps = false;
                        for (const auto& existing : outWords) {
                            float interL = (std::max)(existing.dipRect.left, wRect.left);
                            float interT = (std::max)(existing.dipRect.top, wRect.top);
                            float interR = (std::min)(existing.dipRect.right, wRect.right);
                            float interB = (std::min)(existing.dipRect.bottom, wRect.bottom);
                            if (interR > interL && interB > interT) {
                                float interArea = (interR - interL) * (interB - interT);
                                float wArea = (wRect.right - wRect.left) * (wRect.bottom - wRect.top);
                                if (wArea > 0.0f && interArea > 0.4f * wArea) {
                                    overlaps = true;
                                    break;
                                }
                            }
                        }

                        if (!overlaps) {
                            outWords.push_back({ std::move(wText), wRect });
                        }
                    }
                }
            }

            size_t arabicCharCount = 0;
            size_t alphaNumCharCount = 0;
            for (const auto& w : outWords) {
                for (wchar_t ch : w.text) {
                    if ((ch >= 0x0600 && ch <= 0x06FF) || (ch >= 0x0750 && ch <= 0x077F) ||
                        (ch >= 0x08A0 && ch <= 0x08FF) || (ch >= 0xFB50 && ch <= 0xFDFF) ||
                        (ch >= 0xFE70 && ch <= 0xFEFF)) {
                        arabicCharCount++;
                    } else if ((ch >= L'0' && ch <= L'9') || (ch >= L'a' && ch <= L'z') || (ch >= L'A' && ch <= L'Z')) {
                        alphaNumCharCount++;
                    }
                }
            }
            outScore = arabicCharCount * 3 + alphaNumCharCount + outWords.size() * 2;
            return !outWords.empty();
        };

        size_t primaryScore = 0;
        runOcrPass(normTurns, outOcrPage.words, primaryScore);

        // When rotated, compare against intrinsic 0 deg pass on the same decoded frame so upright scans
        // rotated by the user still yield full legible text rather than sideways stroke noise.
        if (normTurns != 0) {
            std::vector<OcrWordItem> fallbackWords;
            size_t fallbackScore = 0;
            if (runOcrPass(0, fallbackWords, fallbackScore) && fallbackScore > primaryScore) {
                outOcrPage.pageWidthDip = pageWidthDip;
                outOcrPage.pageHeightDip = pageHeightDip;
                outOcrPage.rotationTurns = 0;
                outOcrPage.words = std::move(fallbackWords);
            }
        }

        return !outOcrPage.words.empty();
    } catch (...) {
        return false;
    }
}

void PopulatePageTextFromOcr(const OcrPageItem& ocrPage, PdfPageText& outPageText) {
    outPageText.fullText.clear();
    outPageText.chars.clear();
    outPageText.links.clear();
    outPageText.pageIndex = ocrPage.pageIndex;
    outPageText.pageWidth = ocrPage.pageWidthDip;
    outPageText.pageHeight = ocrPage.pageHeightDip;
    outPageText.coordinateRotationTurns = RotationUtils::NormalizeQuarterTurns(ocrPage.rotationTurns);
    outPageText.isFromOcr = true;
    outPageText.ocrAttempted = true;
    outPageText.ocrWords = ocrPage.words;

    for (const auto& wd : ocrPage.words) {
        if (wd.text.empty()) continue;
        const bool isRtl = HasArabicLetters(wd.text);
        const float charW = (wd.dipRect.right - wd.dipRect.left) / (float)(std::max)(1ULL, (unsigned long long)wd.text.size());
        for (size_t ci = 0; ci < wd.text.size(); ++ci) {
            float cLeft = isRtl
                ? (wd.dipRect.right - (float)(ci + 1) * charW)
                : (wd.dipRect.left + (float)ci * charW);
            outPageText.fullText.push_back(wd.text[ci]);
            outPageText.chars.push_back({ wd.text[ci], D2D1::RectF(cLeft, wd.dipRect.top, cLeft + charW, wd.dipRect.bottom) });
        }
        float spaceX = isRtl ? wd.dipRect.left : wd.dipRect.right;
        outPageText.fullText.push_back(L' ');
        outPageText.chars.push_back({ L' ', D2D1::RectF(spaceX, wd.dipRect.top, spaceX, wd.dipRect.bottom) });
    }
    outPageText.hasDigitalText = !outPageText.chars.empty();
    PdfParser::DetectPlaintextLinks(outPageText);
}

void PdfSearchEngine::SearchWorker(
    HWND hwndNotify,
    std::wstring filePath,
    uint32_t totalPages,
    std::wstring query,
    bool matchCase,
    bool ocrEnabled,
    winrt::Windows::Data::Pdf::PdfDocument doc,
    std::shared_ptr<PageTextCache> textCache,
    std::vector<uint8_t> pageRotations,
    OcrLanguagePreference ocrLang
) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);

    // Initial check to verify parser can open the file when no WinRT document is already loaded
    if (!doc) {
        PdfParser testParser;
        if (!testParser.Load(filePath)) {
            m_isSearching = false;
            PostMessageW(hwndNotify, WM_APP_SEARCH_UPDATE, 0, 0);
            return;
        }
    }

    std::wstring needle = matchCase ? query : ToUpperStr(query);

    bool isQueryArabic = ContainsArabic(query);
    bool queryHasDigits = false;
    for (wchar_t ch : query) {
        if (ch >= L'0' && ch <= L'9') {
            queryHasDigits = true;
            break;
        }
    }
    std::wstring qFwd = NormalizeArabic(needle);

    auto lastNotifyTime = std::chrono::steady_clock::now();
    bool hasFirstMatchNotified = false;
    std::atomic<uint32_t> nextPageIndex{ 0 };

    uint32_t numWorkers = std::thread::hardware_concurrency();
    if (numWorkers == 0) numWorkers = 4;
    numWorkers = std::min({ numWorkers, 8u, totalPages });

    std::vector<std::thread> workers;
    workers.reserve(numWorkers);

    for (uint32_t w = 0; w < numWorkers; ++w) {
        workers.emplace_back([&, w]() {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);

            try {
                winrt::init_apartment(winrt::apartment_type::multi_threaded);
            } catch (...) {}

            PdfParser parser;
            bool parserInitAttempted = false;
            bool parserLoaded = false;

            // Reusable buffers to eliminate per-page heap allocations
            std::wstring workerUpperBuf;
            std::wstring workerNormBuf;
            std::vector<size_t> workerCharMap;

            BilingualOcrEngines ocrEngines;
            bool ocrInitAttempted = false;
            const uint8_t reqLangByte = static_cast<uint8_t>(ocrLang);

            PdfPageText pageText;
            while (!m_cancelToken) {
                uint32_t p = nextPageIndex.fetch_add(1);
                if (p >= totalPages) break;

                uint8_t pageRot = (p < pageRotations.size()) ? RotationUtils::NormalizeQuarterTurns(pageRotations[p]) : 0u;

                std::shared_ptr<PdfPageText> cachedPage;
                if (textCache) {
                    std::lock_guard<std::mutex> lock(textCache->mutex);
                    if (p < textCache->pages.size() && textCache->pages[p]) {
                        cachedPage = textCache->pages[p];
                    }
                }

                bool cacheValid = false;
                if (cachedPage) {
                    if (cachedPage->hasDigitalText && !cachedPage->isFromOcr) {
                        cacheValid = true;
                    } else if (!ocrEnabled) {
                        cacheValid = true;
                    } else if (cachedPage->ocrAttempted && cachedPage->ocrLangUsed == reqLangByte) {
                        if (cachedPage->ocrRequestedRotationTurns == pageRot ||
                            (cachedPage->isFromOcr && cachedPage->chars.size() >= 200)) {
                            cacheValid = true;
                        }
                    }
                }

                if (cacheValid) {
                    pageText = *cachedPage;
                    if (pageText.NeedsOcrBaking()) {
                        m_hasScannedPages = true;
                    }
                } else {
                    pageText.fullText.clear();
                    pageText.chars.clear();
                    pageText.links.clear();
                    pageText.ocrWords.clear();
                    pageText.hasDigitalText = false;
                    pageText.coordinateRotationTurns = 0;
                    pageText.isFromOcr = false;
                    pageText.ocrAttempted = false;
                    pageText.ocrRequestedRotationTurns = 0;
                    pageText.ocrLangUsed = 0xFF;

                    if (!parserInitAttempted) {
                        parserInitAttempted = true;
                        parserLoaded = parser.Load(filePath);
                    }
                    if (!parserLoaded && !doc) {
                        continue;
                    }
                    if (parserLoaded) {
                        parser.ExtractPageText(p, pageText);
                    }

                    // Check if page has digital text
                    if (!pageText.hasDigitalText) {
                        m_hasScannedPages = true;

                        // Bilingual high-resolution OCR fallback if enabled by user
                        if (ocrEnabled && doc) {
                            if (!ocrInitAttempted) {
                                ocrInitAttempted = true;
                                ocrEngines = CreateBilingualOcrEngines(ocrLang);
                            }
                            if (ocrEngines.IsValid()) {
                                // Mark attempted for (pageRot, ocrLang) even if 0 words are recognized
                                // so blank / image-only scanned pages never re-run OCR on future searches.
                                pageText.ocrAttempted = true;
                                pageText.ocrRequestedRotationTurns = pageRot;
                                pageText.ocrLangUsed = reqLangByte;
                                try {
                                    auto page = doc.GetPage(p);
                                    if (page) {
                                        if (pageText.pageWidth <= 0.0f || pageText.pageHeight <= 0.0f) {
                                            auto sz = page.Size();
                                            pageText.pageWidth = sz.Width;
                                            pageText.pageHeight = sz.Height;
                                        }
                                        OcrPageItem ocrPage;
                                        if (ExtractBilingualPageOcr(page, p, pageText.pageWidth, pageText.pageHeight, ocrEngines.arEngine, ocrEngines.enEngine, ocrPage, 2.0f, pageRot)) {
                                            PopulatePageTextFromOcr(ocrPage, pageText);
                                            pageText.ocrRequestedRotationTurns = pageRot;
                                            pageText.ocrLangUsed = reqLangByte;
                                        }
                                    }
                                } catch (...) {}
                            }
                        }
                    }

                    if (textCache) {
                        std::lock_guard<std::mutex> lock(textCache->mutex);
                        if (p < textCache->pages.size()) {
                            textCache->pages[p] = std::make_shared<PdfPageText>(pageText);
                        }
                    }
                }

                // Perform text matching on pageText
                if (!pageText.fullText.empty() && !pageText.chars.empty()) {
                    std::vector<SearchMatch> pageMatches;

                    auto buildMatchLineRects = [&](size_t cMin, size_t cMax, std::vector<D2D1_RECT_F>& outRects, D2D1_RECT_F& outBounds) {
                        outRects.clear();
                        D2D1_RECT_F curLine = { 1e9f, 1e9f, -1e9f, -1e9f };
                        float curLineTop = -9999.0f;
                        float overallMinX = 1e9f, overallMinY = 1e9f, overallMaxX = -1e9f, overallMaxY = -1e9f;

                        for (size_t c = cMin; c <= cMax && c < pageText.chars.size(); ++c) {
                            const auto& r = pageText.chars[c].rect;
                            if (r.right <= r.left || r.bottom <= r.top) continue;

                            overallMinX = (std::min)(overallMinX, r.left);
                            overallMinY = (std::min)(overallMinY, r.top);
                            overallMaxX = (std::max)(overallMaxX, r.right);
                            overallMaxY = (std::max)(overallMaxY, r.bottom);

                            if (curLineTop < -9000.0f) {
                                curLineTop = r.top;
                                curLine = r;
                            } else {
                                bool sameLine = (std::abs(r.top - curLineTop) <= 6.0f) &&
                                                (std::abs(r.bottom - curLine.bottom) <= 8.0f);
                                float hGap = (std::max)(18.0f, (curLine.bottom - curLine.top) * 1.5f);
                                bool horizAdjacent = (r.left <= curLine.right + hGap) &&
                                                     (r.right >= curLine.left - hGap);
                                if (!sameLine || !horizAdjacent) {
                                    if (curLine.right > curLine.left && curLine.bottom > curLine.top) {
                                        outRects.push_back(D2D1::RectF(curLine.left - 1.0f, curLine.top - 0.5f, curLine.right + 1.0f, curLine.bottom + 0.5f));
                                    }
                                    curLineTop = r.top;
                                    curLine = r;
                                } else {
                                    curLine.left = (std::min)(curLine.left, r.left);
                                    curLine.top = (std::min)(curLine.top, r.top);
                                    curLine.right = (std::max)(curLine.right, r.right);
                                    curLine.bottom = (std::max)(curLine.bottom, r.bottom);
                                }
                            }
                        }

                        if (curLine.right > curLine.left && curLine.bottom > curLine.top) {
                            outRects.push_back(D2D1::RectF(curLine.left - 1.0f, curLine.top - 0.5f, curLine.right + 1.0f, curLine.bottom + 0.5f));
                        }
                        outBounds = D2D1::RectF(overallMinX - 1.0f, overallMinY - 0.5f, overallMaxX + 1.0f, overallMaxY + 0.5f);
                    };

                    bool isPageArabic = isQueryArabic || (queryHasDigits && ContainsArabic(pageText.fullText));

                    if (isPageArabic) {
                        const std::wstring* pTextToNorm = &pageText.fullText;
                        if (!matchCase) {
                            ToUpperInPlace(pageText.fullText, workerUpperBuf);
                            pTextToNorm = &workerUpperBuf;
                        }
                        NormalizeArabic(*pTextToNorm, workerNormBuf, &workerCharMap);
                        const std::wstring& normHay = workerNormBuf;
                        const std::vector<size_t>& charMap = workerCharMap;

                        if (!qFwd.empty()) {
                            size_t pos = 0;
                            while ((pos = normHay.find(qFwd, pos)) != std::wstring::npos) {
                                if (m_cancelToken) break;
                                size_t matchLen = qFwd.size();
                                if (pos >= charMap.size() || pos + matchLen - 1 >= charMap.size()) {
                                    pos += (std::max)(1ULL, (unsigned long long)matchLen);
                                    continue;
                                }

                                size_t origStart = charMap[pos];
                                size_t origEnd = charMap[pos + matchLen - 1];
                                size_t cMin = (std::min)(origStart, origEnd);
                                size_t cMax = (std::max)(origStart, origEnd);

                                std::vector<D2D1_RECT_F> lineRects;
                                D2D1_RECT_F overallBounds = {};
                                buildMatchLineRects(cMin, cMax, lineRects, overallBounds);

                                if (!lineRects.empty()) {
                                    SearchMatch match;
                                    match.pageIndex = p;
                                    match.pageRect = overallBounds;
                                    match.rects = std::move(lineRects);
                                    match.matchedText = pageText.fullText.substr(cMin, cMax - cMin + 1);
                                    match.coordRotationTurns = pageText.coordinateRotationTurns;

                                    pageMatches.push_back(std::move(match));
                                }

                                pos += (std::max)(1ULL, (unsigned long long)matchLen);
                            }
                        }
                    } else {
                        const std::wstring* pHay = &pageText.fullText;
                        if (!matchCase) {
                            ToUpperInPlace(pageText.fullText, workerUpperBuf);
                            pHay = &workerUpperBuf;
                        }
                        const std::wstring& hay = *pHay;
                        size_t pos = 0;

                        while ((pos = hay.find(needle, pos)) != std::wstring::npos) {
                            if (m_cancelToken) break;

                            std::vector<D2D1_RECT_F> lineRects;
                            D2D1_RECT_F overallBounds = {};
                            if (!needle.empty()) {
                                buildMatchLineRects(pos, pos + needle.size() - 1, lineRects, overallBounds);
                            }

                            if (!lineRects.empty()) {
                                SearchMatch match;
                                match.pageIndex = p;
                                match.pageRect = overallBounds;
                                match.rects = std::move(lineRects);
                                match.matchedText = pageText.fullText.substr(pos, needle.size());
                                match.coordRotationTurns = pageText.coordinateRotationTurns;
                                pageMatches.push_back(std::move(match));
                            }

                            pos += (std::max)(1ULL, (unsigned long long)needle.size());
                        }
                    }

                    if (!pageMatches.empty() && !m_cancelToken) {
                        bool shouldNotify = false;
                        {
                            std::lock_guard<std::mutex> lock(m_mutex);
                            bool wasEmpty = m_matches.empty();
                            auto it = std::upper_bound(m_matches.begin(), m_matches.end(), pageMatches.front(),
                                [](const SearchMatch& a, const SearchMatch& b) {
                                    if (a.pageIndex != b.pageIndex) return a.pageIndex < b.pageIndex;
                                    if (std::abs(a.pageRect.top - b.pageRect.top) > 1.0f) return a.pageRect.top < b.pageRect.top;
                                    return a.pageRect.left < b.pageRect.left;
                                });
                            m_matches.insert(it, std::make_move_iterator(pageMatches.begin()), std::make_move_iterator(pageMatches.end()));

                            if (wasEmpty && !m_matches.empty() && m_activeMatchIndex == -1) {
                                m_activeMatchIndex = 0;
                            }

                            auto now = std::chrono::steady_clock::now();
                            if (!hasFirstMatchNotified) {
                                hasFirstMatchNotified = true;
                                shouldNotify = true;
                                lastNotifyTime = now;
                            } else {
                                auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - lastNotifyTime).count();
                                if (elapsed >= 60) {
                                    shouldNotify = true;
                                    lastNotifyTime = now;
                                }
                            }
                        }
                        if (shouldNotify) {
                            PostMessageW(hwndNotify, WM_APP_SEARCH_UPDATE, 0, 0);
                        }
                    }
                }
            }
        });
    }

    for (auto& worker : workers) {
        if (worker.joinable()) {
            worker.join();
        }
    }

    m_isSearching = false;
    PostMessageW(hwndNotify, WM_APP_SEARCH_UPDATE, 0, 0);
}
