/**
 * @file common_utils.hpp
 * @brief Centralized header-only utilities for DPI scaling, path operations, string conversions, and clipboard management.
 */

#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <commdlg.h>
#include <d2d1.h>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>
#include <algorithm>
#include <mutex>
#include <cwctype>

/**
 * @namespace DpiUtils
 * @brief Utilities for monitor DPI scaling, DIP coordinate conversions, and geometric hit-testing.
 */
namespace DpiUtils {
    /// @brief Computes scale factor to convert monitor physical pixels to Direct2D DIPs (96 DPI base).
    inline float Scale(float dpi) {
        return 96.0f / (dpi > 0.0f ? dpi : 96.0f);
    }

    /// @brief Converts a Win32 physical pixel POINT to a Direct2D DIP coordinate.
    inline D2D1_POINT_2F ToDip(POINT pt, float dpi) {
        float s = Scale(dpi);
        return D2D1::Point2F(static_cast<float>(pt.x) * s, static_cast<float>(pt.y) * s);
    }

    /// @brief Determines whether a 2D point (x, y) falls inside the bounding rectangle.
    inline bool PointInRect(float x, float y, const D2D1_RECT_F& r) {
        return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
    }
}

/**
 * @namespace PathUtils
 * @brief Filesystem path manipulation, normalization, and directory extraction helpers.
 */
namespace PathUtils {
    /// @brief Extracts the file name (with extension) from a path string.
    inline std::wstring GetFileName(const std::wstring& path) {
        size_t pos = path.find_last_of(L"\\/");
        return (pos != std::wstring::npos && pos + 1 < path.size()) ? path.substr(pos + 1) : path;
    }

    /// @brief Extracts the parent directory path from a file path.
    inline std::wstring GetDirectory(const std::wstring& path) {
        size_t pos = path.find_last_of(L"\\/");
        return (pos != std::wstring::npos) ? path.substr(0, pos) : L"";
    }

    /// @brief Resolves and canonicalizes a relative, 8.3 short, or standard path to its full Windows long path.
    inline std::wstring NormalizePath(const std::wstring& path) {
        if (path.empty()) return L"";
        wchar_t fullPath[MAX_PATH * 2] = { 0 };
        DWORD len = GetFullPathNameW(path.c_str(), static_cast<DWORD>(_countof(fullPath)), fullPath, nullptr);
        if (len == 0 || len >= static_cast<DWORD>(_countof(fullPath))) {
            return path;
        }
        wchar_t longPath[MAX_PATH * 2] = { 0 };
        DWORD longLen = GetLongPathNameW(fullPath, longPath, static_cast<DWORD>(_countof(longPath)));
        if (longLen > 0 && longLen < static_cast<DWORD>(_countof(longPath))) {
            return std::wstring(longPath, longLen);
        }
        return std::wstring(fullPath, len);
    }
}

/**
 * @namespace StringUtils
 * @brief High-performance character encoding conversions between UTF-8 and UTF-16 (wide).
 */
namespace StringUtils {
    /// @brief Converts a wide UTF-16 string view to an allocated UTF-8 std::string.
    inline std::string ToUtf8(std::wstring_view wstr) {
        if (wstr.empty()) return {};
        int len = WideCharToMultiByte(CP_UTF8, 0, wstr.data(), static_cast<int>(wstr.size()), nullptr, 0, nullptr, nullptr);
        if (len <= 0) return {};
        std::string out(static_cast<size_t>(len), '\0');
        WideCharToMultiByte(CP_UTF8, 0, wstr.data(), static_cast<int>(wstr.size()), out.data(), len, nullptr, nullptr);
        return out;
    }

    /// @brief Converts an 8-bit string view (UTF-8 by default) to an allocated wide UTF-16 std::wstring.
    inline std::wstring ToUtf16(std::string_view str, UINT codePage = CP_UTF8, DWORD flags = 0) {
        if (str.empty()) return {};
        int wlen = MultiByteToWideChar(codePage, flags, str.data(), static_cast<int>(str.size()), nullptr, 0);
        if (wlen <= 0) return {};
        std::wstring out(static_cast<size_t>(wlen), L'\0');
        MultiByteToWideChar(codePage, 0, str.data(), static_cast<int>(str.size()), out.data(), wlen);
        return out;
    }
}

/**
 * @namespace ClipboardUtils
 * @brief Safe Win32 clipboard text read/write operations with guaranteed lock release.
 */
namespace ClipboardUtils {
    /// @brief Copies a Unicode string to the Windows system clipboard.
    inline bool SetText(HWND hwnd, const std::wstring& text) {
        if (text.empty() || !OpenClipboard(hwnd)) return false;
        EmptyClipboard();
        size_t bytes = (text.size() + 1) * sizeof(wchar_t);
        HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, bytes);
        bool ok = false;
        if (hMem) {
            if (void* pMem = GlobalLock(hMem)) {
                std::memcpy(pMem, text.c_str(), bytes);
                GlobalUnlock(hMem);
                ok = (SetClipboardData(CF_UNICODETEXT, hMem) != nullptr);
            }
            if (!ok) GlobalFree(hMem);
        }
        CloseClipboard();
        return ok;
    }

    /// @brief Retrieves the current plain text string from the Windows system clipboard.
    inline std::wstring GetText(HWND hwnd) {
        std::wstring out;
        if (!OpenClipboard(hwnd)) return out;
        if (HANDLE hData = GetClipboardData(CF_UNICODETEXT)) {
            if (const wchar_t* pText = static_cast<const wchar_t*>(GlobalLock(hData))) {
                out = pText;
                GlobalUnlock(hData);
            }
        }
        CloseClipboard();
        return out;
    }
}

/**
 * @namespace PrintUtils
 * @brief Utilities for document print orientation detection, copy count resolution, and spool page scheduling.
 */
namespace PrintUtils {
    /// @brief Page selection mode inside the Direct2D Print Preview dialog.
    enum class PrintPageRangeMode {
        All,     ///< Print every page in the document
        Current, ///< Print only the currently viewed document page
        Custom   ///< Print pages specified by a custom range expression
    };

    /// @brief Paper orientation mode inside the Direct2D Print Preview dialog.
    enum class PrintOrientationMode {
        Auto,      ///< Automatically match each page's orientation (hybrid ResetDCW + fallback)
        Portrait,  ///< Force portrait orientation for all printed pages
        Landscape  ///< Force landscape orientation for all printed pages
    };

    /// @brief Scaling mode applied when fitting a PDF page onto the printable paper region.
    enum class PrintScaleMode {
        FitToPage, ///< Uniformly scale page to fit completely inside printable margins
        ActualSize ///< Print at 1:1 physical dimensions (72 PDF pt = 1 inch), centered and clipped
    };

    /// @brief Margin preset applied around the printable paper area.
    enum class PrintMarginMode {
        None,   ///< Zero extra margin (PDFs typically carry their own margins)
        Narrow, ///< 0.25 inch (6.35 mm) margin on all sides
        Normal  ///< 0.50 inch (12.7 mm) margin on all sides
    };

    /// @brief Color rendering mode for preview and print spooling.
    enum class PrintColorMode {
        Color,     ///< Preserve original full-color document output
        Grayscale  ///< Convert output to ITU-R BT.709 grayscale luminance
    };

    /// @brief Metadata describing a standard physical paper size preset.
    struct PaperPreset {
        short dmPaperCode;   ///< Win32 DMPAPER_* identifier for DEVMODEW
        const wchar_t* name; ///< Display label shown in the dropdown and footer
        float widthMm;       ///< Portrait sheet width in millimeters
        float heightMm;      ///< Portrait sheet height in millimeters
    };

    /**
     * @brief Returns the built-in standard paper size presets (A4, Letter, Legal, A3, A5).
     * @return Reference to a static vector of supported paper presets.
     */
    inline const std::vector<PaperPreset>& GetPaperPresets() {
        static const std::vector<PaperPreset> presets = {
            { DMPAPER_A4,     L"A4 (210 \x00D7 297 mm)",      210.0f, 297.0f },
            { DMPAPER_LETTER, L"Letter (8.5 \x00D7 11 in)",   215.9f, 279.4f },
            { DMPAPER_LEGAL,  L"Legal (8.5 \x00D7 14 in)",    215.9f, 355.6f },
            { DMPAPER_A3,     L"A3 (297 \x00D7 420 mm)",      297.0f, 420.0f },
            { DMPAPER_A5,     L"A5 (148 \x00D7 210 mm)",      148.0f, 210.0f }
        };
        return presets;
    }

    /**
     * @brief Parses a user-entered PDF page range expression into unique 0-based page indices.
     *
     * Supports comma/semicolon-separated tokens including single pages (`5`), ascending or
     * descending ranges (`2-5`, `5-2`), open-ended ranges (`-4`, `3-`), and case-insensitive
     * keywords (`odd`, `even`, `all`). Duplicate pages are removed while preserving order.
     *
     * @param input Raw range expression entered by the user.
     * @param totalPages Total page count of the document.
     * @param outPages Receives ordered, deduplicated 0-based page indices on success.
     * @param outError Optional pointer receiving a human-readable validation error on failure.
     * @return true if the expression is valid and yields at least one page, false otherwise.
     */
    inline bool ParsePageRange(
        const std::wstring& input,
        uint32_t totalPages,
        std::vector<uint32_t>& outPages,
        std::wstring* outError = nullptr
    ) {
        outPages.clear();
        if (outError) outError->clear();

        if (totalPages == 0) {
            if (outError) *outError = L"Document has no pages.";
            return false;
        }

        auto trim = [](std::wstring_view sv) -> std::wstring_view {
            while (!sv.empty() && std::iswspace(sv.front())) sv.remove_prefix(1);
            while (!sv.empty() && std::iswspace(sv.back())) sv.remove_suffix(1);
            return sv;
        };

        auto parsePositiveUint = [](std::wstring_view sv, uint64_t& outVal) -> bool {
            sv = sv;
            while (!sv.empty() && std::iswspace(sv.front())) sv.remove_prefix(1);
            while (!sv.empty() && std::iswspace(sv.back())) sv.remove_suffix(1);
            if (sv.empty()) return false;
            uint64_t val = 0;
            for (wchar_t ch : sv) {
                if (ch < L'0' || ch > L'9') return false;
                if (val <= 1000000000ULL) {
                    val = val * 10ULL + static_cast<uint64_t>(ch - L'0');
                }
            }
            outVal = val;
            return true;
        };

        std::wstring_view trimmedAll = trim(input);
        if (trimmedAll.empty()) {
            if (outError) *outError = L"Enter page numbers (e.g. 1-3, 5).";
            return false;
        }

        std::vector<bool> seen(totalPages, false);
        auto addPage1Based = [&](uint32_t p1) {
            if (p1 >= 1 && p1 <= totalPages && !seen[p1 - 1]) {
                seen[p1 - 1] = true;
                outPages.push_back(p1 - 1);
            }
        };

        size_t pos = 0;
        while (pos <= trimmedAll.size()) {
            size_t sep = trimmedAll.find_first_of(L",;", pos);
            std::wstring_view rawTok = (sep == std::wstring_view::npos)
                ? trimmedAll.substr(pos)
                : trimmedAll.substr(pos, sep - pos);
            std::wstring_view tok = trim(rawTok);

            if (!tok.empty()) {
                std::wstring lower;
                lower.reserve(tok.size());
                for (wchar_t ch : tok) lower.push_back(static_cast<wchar_t>(std::towlower(ch)));

                if (lower == L"all") {
                    for (uint32_t p = 1; p <= totalPages; ++p) addPage1Based(p);
                } else if (lower == L"odd") {
                    for (uint32_t p = 1; p <= totalPages; p += 2) addPage1Based(p);
                } else if (lower == L"even") {
                    for (uint32_t p = 2; p <= totalPages; p += 2) addPage1Based(p);
                } else {
                    size_t dash = tok.find(L'-');
                    if (dash != std::wstring_view::npos) {
                        if (tok.find(L'-', dash + 1) != std::wstring_view::npos) {
                            outPages.clear();
                            if (outError) *outError = L"Invalid range syntax: \"" + std::wstring(tok) + L"\"";
                            return false;
                        }
                        std::wstring_view lhs = trim(tok.substr(0, dash));
                        std::wstring_view rhs = trim(tok.substr(dash + 1));
                        if (lhs.empty() && rhs.empty()) {
                            outPages.clear();
                            if (outError) *outError = L"Invalid range: \"-\"";
                            return false;
                        }
                        uint64_t startVal = 1;
                        uint64_t endVal = totalPages;
                        if (!lhs.empty()) {
                            if (!parsePositiveUint(lhs, startVal) || startVal < 1) {
                                outPages.clear();
                                if (outError) *outError = L"Invalid start page in \"" + std::wstring(tok) + L"\"";
                                return false;
                            }
                        }
                        if (!rhs.empty()) {
                            if (!parsePositiveUint(rhs, endVal) || endVal < 1) {
                                outPages.clear();
                                if (outError) *outError = L"Invalid end page in \"" + std::wstring(tok) + L"\"";
                                return false;
                            }
                        }
                        if (startVal > totalPages) {
                            outPages.clear();
                            if (outError) *outError = L"Page " + std::to_wstring(startVal) + L" exceeds document length (" + std::to_wstring(totalPages) + L").";
                            return false;
                        }
                        if (endVal > totalPages) {
                            outPages.clear();
                            if (outError) *outError = L"Page " + std::to_wstring(endVal) + L" exceeds document length (" + std::to_wstring(totalPages) + L").";
                            return false;
                        }
                        if (startVal > endVal) std::swap(startVal, endVal);
                        for (uint64_t p = startVal; p <= endVal; ++p) {
                            addPage1Based(static_cast<uint32_t>(p));
                        }
                    } else {
                        uint64_t pageNum = 0;
                        if (!parsePositiveUint(tok, pageNum) || pageNum < 1) {
                            outPages.clear();
                            if (outError) *outError = L"Invalid page number: \"" + std::wstring(tok) + L"\"";
                            return false;
                        }
                        if (pageNum > totalPages) {
                            outPages.clear();
                            if (outError) *outError = L"Page " + std::to_wstring(pageNum) + L" exceeds document length (" + std::to_wstring(totalPages) + L").";
                            return false;
                        }
                        addPage1Based(static_cast<uint32_t>(pageNum));
                    }
                }
            }

            if (sep == std::wstring_view::npos) break;
            pos = sep + 1;
        }

        if (outPages.empty()) {
            if (outError) *outError = L"No pages matched the specified range.";
            return false;
        }
        return true;
    }

    /**
     * @brief Determines whether a PDF page should default to landscape or portrait orientation.
     * @param pageSize Page dimensions in points / DIPs.
     * @return DMORIENT_LANDSCAPE (2) if width > height, else DMORIENT_PORTRAIT (1).
     */
    inline short DetectOrientation(D2D1_SIZE_F pageSize) {
        return (pageSize.width > pageSize.height) ? DMORIENT_LANDSCAPE : DMORIENT_PORTRAIT;
    }

    /**
     * @brief Creates a valid PRINTDLGEXW descriptor for silent default-printer DEVMODE retrieval.
     * @param hwnd Owner window handle required by PrintDlgExW.
     * @return Zero-initialized PRINTDLGEXW configured with PD_RETURNDEFAULT | PD_NOPAGENUMS and START_PAGE_GENERAL.
     */
    inline PRINTDLGEXW MakeDefaultPrinterQuery(HWND hwnd) {
        PRINTDLGEXW pdInit = {};
        pdInit.lStructSize = sizeof(PRINTDLGEXW);
        pdInit.hwndOwner = hwnd;
        pdInit.Flags = PD_RETURNDEFAULT | PD_NOPAGENUMS;
        pdInit.nStartPage = START_PAGE_GENERAL;
        return pdInit;
    }

    /**
     * @brief Determines whether per-page automatic orientation switching should remain active.
     * @param appliedInitialOrient True if the initial page orientation was successfully applied to the default DEVMODE.
     * @param samePrinter True if the user printed to the same printer initialized before the dialog opened.
     * @param initialOrient Orientation (DMORIENT_PORTRAIT/DMORIENT_LANDSCAPE) pre-selected before opening the dialog.
     * @param returnedOrient Orientation returned in DEVMODEW after the user confirmed the dialog.
     * @param returnedFields Bitfield flags from returned DEVMODEW (dmFields).
     * @return True to auto-orient each page; false if the user explicitly overrode orientation on the same printer.
     */
    inline bool ShouldAutoOrientPerPage(
        bool appliedInitialOrient,
        bool samePrinter,
        short initialOrient,
        short returnedOrient,
        DWORD returnedFields
    ) {
        if (!appliedInitialOrient || !samePrinter) {
            return true;
        }
        if ((returnedFields & DM_ORIENTATION) != 0 && returnedOrient != initialOrient) {
            return false;
        }
        return true;
    }

    /**
     * @brief Computes the effective quarter-turn print rotation, adding a 90-degree fallback when paper and page orientations conflict.
     * @param pageSize Intrinsic unrotated page dimensions.
     * @param baseRotationTurns User/viewer clockwise quarter-turn rotation (0..3).
     * @param paperPixelW Printable paper width in pixels (HORZRES).
     * @param paperPixelH Printable paper height in pixels (VERTRES).
     * @param allowAutoRotate True to auto-rotate 90 degrees clockwise when page and paper orientations differ.
     * @return Normalized effective clockwise quarter-turn rotation in [0, 3].
     */
    inline uint8_t ResolveEffectivePrintRotation(
        D2D1_SIZE_F pageSize,
        uint8_t baseRotationTurns,
        int paperPixelW,
        int paperPixelH,
        bool allowAutoRotate
    ) {
        uint8_t normTurns = static_cast<uint8_t>(baseRotationTurns & 3u);
        if (!allowAutoRotate || paperPixelW <= 0 || paperPixelH <= 0 || paperPixelW == paperPixelH) {
            return normTurns;
        }
        float w = ((normTurns & 1u) != 0u) ? pageSize.height : pageSize.width;
        float h = ((normTurns & 1u) != 0u) ? pageSize.width : pageSize.height;
        if (w <= 0.0f || h <= 0.0f || w == h) {
            return normTurns;
        }
        if ((paperPixelW > paperPixelH) != (w > h)) {
            return static_cast<uint8_t>((normTurns + 1u) & 3u);
        }
        return normTurns;
    }

    /**
     * @brief Resolves effective print copy count from dialog result and DEVMODE fields.
     * @param dlgCopies Number of copies reported by PrintDlgExW (pdex.nCopies).
     * @param devModeCopies Number of copies specified in printer DEVMODE (dmCopies).
     * @param devModeFields Bitfield flags from DEVMODE (dmFields).
     * @return Clamped copy count (between 1 and 999).
     */
    inline DWORD ResolveCopyCount(DWORD dlgCopies, short devModeCopies, DWORD devModeFields) {
        DWORD copies = 1;
        if (dlgCopies > 1) {
            copies = dlgCopies;
        } else if ((devModeFields & DM_COPIES) && devModeCopies > 1) {
            copies = static_cast<DWORD>(devModeCopies);
        }
        return (std::max)(1UL, (std::min)(copies, 999UL));
    }

    /**
     * @brief Builds the exact sequence of 0-based page indices to send to StartPage/EndPage.
     * @param pages Set of page indices to print.
     * @param copies Number of copies to produce.
     * @param collate True for collated (1,2, 1,2), false for uncollated (1,1, 2,2).
     * @return Ordered list of page indices to render.
     */
    inline std::vector<uint32_t> BuildPrintPageSchedule(const std::vector<uint32_t>& pages, DWORD copies, bool collate) {
        std::vector<uint32_t> schedule;
        if (pages.empty() || copies == 0) return schedule;
        DWORD safeCopies = (std::min)(copies, 999UL);
        schedule.reserve(pages.size() * safeCopies);

        if (collate) {
            for (DWORD c = 0; c < safeCopies; ++c) {
                for (uint32_t pageIndex : pages) {
                    schedule.push_back(pageIndex);
                }
            }
        } else {
            for (uint32_t pageIndex : pages) {
                for (DWORD c = 0; c < safeCopies; ++c) {
                    schedule.push_back(pageIndex);
                }
            }
        }
        return schedule;
    }

    /**
     * @enum PrintSessionPhase
     * @brief Lifecycle phase of a print job session.
     */
    enum class PrintSessionPhase {
        Idle,       ///< No print dialog open and no background spooling active
        DialogOpen, ///< Modal PrintDlgExW dialog is currently displayed for a document snapshot
        Spooling    ///< User confirmed print; background thread is rendering and spooling pages
    };

    /**
     * @class PrintSessionTracker
     * @brief Thread-safe state machine enforcing single active print session isolation across tabs.
     */
    class PrintSessionTracker {
    public:
        /**
         * @brief Attempts to transition from Idle to DialogOpen for the specified document.
         * @param docName Display name of the document captured for this print session.
         * @param outSessionId Receives the unique monotonic session identifier on success.
         * @return true if the session transitioned to DialogOpen, false if another session is active.
         */
        bool TryBeginDialog(const std::wstring& docName, uint64_t& outSessionId) {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (m_phase != PrintSessionPhase::Idle) {
                return false;
            }
            m_phase = PrintSessionPhase::DialogOpen;
            m_sessionId = ++m_nextSessionId;
            m_activeDocName = docName;
            outSessionId = m_sessionId;
            return true;
        }

        /**
         * @brief Attempts to transition directly from Idle to Spooling for the specified document.
         * @param docName Display name of the document being spooled.
         * @param outSessionId Receives the unique monotonic session identifier on success.
         * @return true if the session transitioned to Spooling, false if another session is active.
         */
        bool TryBeginSpooling(const std::wstring& docName, uint64_t& outSessionId) {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (m_phase != PrintSessionPhase::Idle) {
                return false;
            }
            m_phase = PrintSessionPhase::Spooling;
            m_sessionId = ++m_nextSessionId;
            m_activeDocName = docName;
            outSessionId = m_sessionId;
            return true;
        }

        /**
         * @brief Cancels an open print dialog session and returns the tracker to Idle.
         * @param sessionId Session identifier returned by TryBeginDialog.
         * @return true if the matching DialogOpen session was transitioned to Idle.
         */
        bool OnDialogCanceled(uint64_t sessionId) {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (m_phase != PrintSessionPhase::DialogOpen || m_sessionId != sessionId) {
                return false;
            }
            m_phase = PrintSessionPhase::Idle;
            m_activeDocName.clear();
            return true;
        }

        /**
         * @brief Transitions a matching DialogOpen session to Spooling after user confirmation.
         * @param sessionId Session identifier returned by TryBeginDialog.
         * @return true if the matching DialogOpen session was transitioned to Spooling.
         */
        bool OnDialogConfirmed(uint64_t sessionId) {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (m_phase != PrintSessionPhase::DialogOpen || m_sessionId != sessionId) {
                return false;
            }
            m_phase = PrintSessionPhase::Spooling;
            return true;
        }

        /**
         * @brief Completes or aborts a matching Spooling session and returns the tracker to Idle.
         * @param sessionId Session identifier returned by TryBeginDialog.
         * @return true if the matching Spooling session was transitioned to Idle.
         */
        bool OnSpoolFinished(uint64_t sessionId) {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (m_phase != PrintSessionPhase::Spooling || m_sessionId != sessionId) {
                return false;
            }
            m_phase = PrintSessionPhase::Idle;
            m_activeDocName.clear();
            return true;
        }

        /**
         * @brief Returns the current lifecycle phase of the print session.
         * @return Active PrintSessionPhase value.
         */
        PrintSessionPhase GetPhase() const {
            std::lock_guard<std::mutex> lock(m_mutex);
            return m_phase;
        }

        /**
         * @brief Returns the monotonic identifier of the current or most recently started session.
         * @return Session identifier value.
         */
        uint64_t GetActiveSessionId() const {
            std::lock_guard<std::mutex> lock(m_mutex);
            return m_sessionId;
        }

        /**
         * @brief Returns the document name bound to the active print session (empty when Idle).
         * @return Copy of the active document name string.
         */
        std::wstring GetActiveDocName() const {
            std::lock_guard<std::mutex> lock(m_mutex);
            return m_activeDocName;
        }

        /**
         * @brief Returns whether a modal print dialog is currently open.
         * @return true when phase is DialogOpen.
         */
        bool IsDialogOpen() const {
            return GetPhase() == PrintSessionPhase::DialogOpen;
        }

        /**
         * @brief Returns whether any print session (dialog or spooling) is currently active.
         * @return true when phase is not Idle.
         */
        bool IsActive() const {
            return GetPhase() != PrintSessionPhase::Idle;
        }

    private:
        mutable std::mutex m_mutex;
        PrintSessionPhase m_phase = PrintSessionPhase::Idle;
        uint64_t m_sessionId = 0;
        uint64_t m_nextSessionId = 0;
        std::wstring m_activeDocName;
    };
}

/**
 * @namespace RotationUtils
 * @brief Orthogonal quarter-turn coordinate and matrix utilities for live page rotation.
 */
namespace RotationUtils {
    /**
     * @brief Normalizes any signed quarter-turn count into {0, 1, 2, 3} (0, 90, 180, 270 degrees CW).
     * @param turns Signed integer quarter-turn count.
     * @return Normalized quarter turns in [0, 3].
     */
    inline uint8_t NormalizeQuarterTurns(int turns) {
        return static_cast<uint8_t>(((turns % 4) + 4) % 4);
    }

    /**
     * @brief Converts quarter turns into clockwise degrees (0, 90, 180, 270).
     * @param quarterTurns Quarter turns count.
     * @return Clockwise rotation angle in degrees.
     */
    inline int QuarterTurnsToDegrees(uint8_t quarterTurns) {
        return static_cast<int>(NormalizeQuarterTurns(quarterTurns)) * 90;
    }

    /**
     * @brief Returns effective displayed page dimensions after applying quarter-turn rotation.
     * @param intrinsicSize Unrotated page dimensions in DIPs.
     * @param quarterTurns Clockwise quarter-turn count.
     * @return Rotated page size (width and height swapped when quarterTurns is odd).
     */
    inline D2D1_SIZE_F GetRotatedSize(D2D1_SIZE_F intrinsicSize, uint8_t quarterTurns) {
        float w = (intrinsicSize.width > 0.0f) ? intrinsicSize.width : 0.0f;
        float h = (intrinsicSize.height > 0.0f) ? intrinsicSize.height : 0.0f;
        return ((NormalizeQuarterTurns(quarterTurns) & 1u) != 0u)
            ? D2D1::SizeF(h, w)
            : D2D1::SizeF(w, h);
    }

    /**
     * @brief Maps a point from intrinsic page space into rotated display page space.
     * @param pt Point in intrinsic space [0..intrinsicSize.width] x [0..intrinsicSize.height].
     * @param intrinsicSize Intrinsic dimensions of the source coordinate space.
     * @param quarterTurns Clockwise quarter-turn delta.
     * @return Point in rotated display space.
     */
    inline D2D1_POINT_2F IntrinsicToDisplayPoint(D2D1_POINT_2F pt, D2D1_SIZE_F intrinsicSize, uint8_t quarterTurns) {
        switch (NormalizeQuarterTurns(quarterTurns)) {
        case 1:  return D2D1::Point2F(intrinsicSize.height - pt.y, pt.x);
        case 2:  return D2D1::Point2F(intrinsicSize.width - pt.x, intrinsicSize.height - pt.y);
        case 3:  return D2D1::Point2F(pt.y, intrinsicSize.width - pt.x);
        default: return pt;
        }
    }

    /**
     * @brief Maps a point from rotated display page space back into intrinsic page space.
     * @param pt Point in rotated display space.
     * @param intrinsicSize Intrinsic dimensions of the target coordinate space.
     * @param quarterTurns Clockwise quarter-turn delta that was applied to intrinsic space.
     * @return Point in intrinsic space.
     */
    inline D2D1_POINT_2F DisplayToIntrinsicPoint(D2D1_POINT_2F pt, D2D1_SIZE_F intrinsicSize, uint8_t quarterTurns) {
        switch (NormalizeQuarterTurns(quarterTurns)) {
        case 1:  return D2D1::Point2F(pt.y, intrinsicSize.height - pt.x);
        case 2:  return D2D1::Point2F(intrinsicSize.width - pt.x, intrinsicSize.height - pt.y);
        case 3:  return D2D1::Point2F(intrinsicSize.width - pt.y, pt.x);
        default: return pt;
        }
    }

    /**
     * @brief Maps an axis-aligned rectangle from intrinsic space into rotated display space.
     * @param rect Rectangle in intrinsic space.
     * @param intrinsicSize Intrinsic dimensions of the source coordinate space.
     * @param quarterTurns Clockwise quarter-turn delta.
     * @return Normalized axis-aligned rectangle in display space.
     */
    inline D2D1_RECT_F IntrinsicToDisplayRect(const D2D1_RECT_F& rect, D2D1_SIZE_F intrinsicSize, uint8_t quarterTurns) {
        D2D1_POINT_2F p1 = IntrinsicToDisplayPoint(D2D1::Point2F(rect.left, rect.top), intrinsicSize, quarterTurns);
        D2D1_POINT_2F p2 = IntrinsicToDisplayPoint(D2D1::Point2F(rect.right, rect.bottom), intrinsicSize, quarterTurns);
        return D2D1::RectF(
            (std::min)(p1.x, p2.x),
            (std::min)(p1.y, p2.y),
            (std::max)(p1.x, p2.x),
            (std::max)(p1.y, p2.y)
        );
    }

    /**
     * @brief Maps an axis-aligned rectangle from rotated display space back into intrinsic space.
     * @param rect Rectangle in rotated display space.
     * @param intrinsicSize Intrinsic dimensions of the target coordinate space.
     * @param quarterTurns Clockwise quarter-turn delta.
     * @return Normalized axis-aligned rectangle in intrinsic space.
     */
    inline D2D1_RECT_F DisplayToIntrinsicRect(const D2D1_RECT_F& rect, D2D1_SIZE_F intrinsicSize, uint8_t quarterTurns) {
        D2D1_POINT_2F p1 = DisplayToIntrinsicPoint(D2D1::Point2F(rect.left, rect.top), intrinsicSize, quarterTurns);
        D2D1_POINT_2F p2 = DisplayToIntrinsicPoint(D2D1::Point2F(rect.right, rect.bottom), intrinsicSize, quarterTurns);
        return D2D1::RectF(
            (std::min)(p1.x, p2.x),
            (std::min)(p1.y, p2.y),
            (std::max)(p1.x, p2.x),
            (std::max)(p1.y, p2.y)
        );
    }

    /**
     * @brief Builds a Direct2D 3x2 transform matrix mapping scaled intrinsic coordinates [0..scaledIntrinsicW] x [0..scaledIntrinsicH]
     *        onto screen coordinates anchored at (screenLeft, screenTop).
     * @param quarterTurns Clockwise quarter-turn count.
     * @param scaledIntrinsicW Intrinsic width multiplied by zoom.
     * @param scaledIntrinsicH Intrinsic height multiplied by zoom.
     * @param screenLeft Destination top-left X coordinate in screen DIPs (or pixels).
     * @param screenTop Destination top-left Y coordinate in screen DIPs (or pixels).
     * @return Orthogonal Direct2D transformation matrix.
     */
    inline D2D1::Matrix3x2F BuildPageDisplayMatrix(
        uint8_t quarterTurns,
        float scaledIntrinsicW,
        float scaledIntrinsicH,
        float screenLeft,
        float screenTop
    ) {
        switch (NormalizeQuarterTurns(quarterTurns)) {
        case 1:
            return D2D1::Matrix3x2F::Rotation(90.0f) *
                   D2D1::Matrix3x2F::Translation(screenLeft + scaledIntrinsicH, screenTop);
        case 2:
            return D2D1::Matrix3x2F::Rotation(180.0f) *
                   D2D1::Matrix3x2F::Translation(screenLeft + scaledIntrinsicW, screenTop + scaledIntrinsicH);
        case 3:
            return D2D1::Matrix3x2F::Rotation(270.0f) *
                   D2D1::Matrix3x2F::Translation(screenLeft, screenTop + scaledIntrinsicW);
        default:
            return D2D1::Matrix3x2F::Translation(screenLeft, screenTop);
        }
    }
}

/// @brief Preferred OCR language engine mode for scanned PDF text extraction.
enum class OcrLanguagePreference : uint32_t {
    AutoBilingual = 0, ///< Run both Arabic and English Windows OCR engines
    ArabicOnly    = 1, ///< Prefer Arabic OCR engine only (falls back to system default if unavailable)
    EnglishOnly   = 2  ///< Run English/Latin OCR engine only for faster Latin-only scans
};
