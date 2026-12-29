/**
 * @file d2d_renderer.hpp
 * @brief Zero-copy hardware-accelerated Direct2D 1.1 / Direct3D 11 rendering pipeline.
 */

#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <wrl/client.h>
#include <d3d11_1.h>
#include <d2d1_1.h>
#include <d2d1effects.h>
#include <dxgi1_2.h>
#include <dwrite.h>
#include <wincodec.h>
#include <winrt/Windows.Data.Pdf.h>
#include <windows.data.pdf.interop.h>
#include <string>
#include <mutex>

#include "common_utils.hpp"
#include "print_preview_controller.hpp"
#include "bookmark_controller.hpp"

using Microsoft::WRL::ComPtr;

struct RecentRenderInfo;
struct OptionsOverlayRenderInfo;
enum class PageTheme : uint32_t;

/// @brief Cache entry for a rendered page Direct2D bitmap.
struct PageBitmapCache {
    uint32_t pageIndex = UINT32_MAX;    ///< 0-based page index
    float zoom = 0.0f;                  ///< Render zoom factor
    UINT32 pixelW = 0;                  ///< Bitmap pixel width
    UINT32 pixelH = 0;                  ///< Bitmap pixel height
    uint64_t lastUsedTime = 0;          ///< Timestamp for MRU/LRU eviction
    ComPtr<ID2D1Bitmap1> bitmap;        ///< GPU texture bitmap
};

/// @brief Tab state information passed to renderer for drawing tab strip.
struct TabRenderInfo {
    std::wstring title;                 ///< Tab title
    bool isActive = false;              ///< Whether tab is currently active
    bool isHovered = false;             ///< Whether tab header is hovered
    bool isCloseHovered = false;        ///< Whether tab close button is hovered
};

/// @brief Per-page positioning and rendering metrics within continuous vertical layout.
struct ContinuousPageInfo {
    winrt::Windows::Data::Pdf::PdfPage page{ nullptr };
    D2D1_SIZE_F pageSize = { 0.0f, 0.0f };
    float xOffset = 0.0f;
    float yOffset = 0.0f;
    uint32_t pageIndex = 0;
    bool hasType3Font = false;
    uint8_t rotationTurns = 0; ///< Clockwise quarter-turn rotation (0..3)
};

/// @brief Visual state and metrics for rendering the interactive scrollbar track and thumb.
struct ScrollbarRenderInfo {
    bool visible = false;
    float trackY = 0.0f;
    float trackH = 0.0f;
    float thumbY = 0.0f;
    float thumbH = 0.0f;
    float alpha = 0.0f;
    bool isHovered = false;
    bool isDragging = false;
    uint32_t hoverPage = 0;
    uint32_t totalPages = 0;
};

/// @brief Render state descriptor for the interactive search toolbar.
struct SearchBarRenderInfo {
    bool visible = false;
    bool hasTabs = false;
    std::wstring query;
    uint32_t activeMatch = 0; // 1-based index (e.g. 1)
    uint32_t totalMatches = 0;
    bool matchCase = false;
    bool isSearching = false;
    bool isDebouncing = false;
    bool hasScanned = false;
    bool ocrEnabled = false;

    bool isPrevHovered = false;
    bool isNextHovered = false;
    bool isCaseHovered = false;
    bool isOcrHovered = false;
    bool isCloseHovered = false;
};

/// @brief Geometric layout calculator for the search toolbar and button controls.
struct SearchBarLayout {
    static constexpr float WIDTH = 384.0f;
    static constexpr float HEIGHT = 36.0f;
    static constexpr float MARGIN_RIGHT = 24.0f;

    static inline D2D1_RECT_F GetBarRect(float dipWidth, bool hasTabs) {
        float x = dipWidth - WIDTH - MARGIN_RIGHT;
        float y = (hasTabs ? 34.0f : 0.0f) + 10.0f;
        return D2D1::RectF(x, y, x + WIDTH, y + HEIGHT);
    }

    static inline D2D1_RECT_F GetInputRect(const D2D1_RECT_F& bar) {
        return D2D1::RectF(bar.left + 10.0f, bar.top + 4.0f, bar.left + 160.0f, bar.bottom - 4.0f);
    }

    static inline D2D1_RECT_F GetBadgeRect(const D2D1_RECT_F& bar) {
        return D2D1::RectF(bar.left + 162.0f, bar.top + 4.0f, bar.left + 224.0f, bar.bottom - 4.0f);
    }

    static inline D2D1_RECT_F GetPrevBtnRect(const D2D1_RECT_F& bar) {
        return D2D1::RectF(bar.left + 230.0f, bar.top + 5.0f, bar.left + 256.0f, bar.bottom - 5.0f);
    }

    static inline D2D1_RECT_F GetNextBtnRect(const D2D1_RECT_F& bar) {
        return D2D1::RectF(bar.left + 258.0f, bar.top + 5.0f, bar.left + 284.0f, bar.bottom - 5.0f);
    }

    static inline D2D1_RECT_F GetCaseBtnRect(const D2D1_RECT_F& bar) {
        return D2D1::RectF(bar.left + 286.0f, bar.top + 5.0f, bar.left + 314.0f, bar.bottom - 5.0f);
    }

    static inline D2D1_RECT_F GetOcrBtnRect(const D2D1_RECT_F& bar) {
        return D2D1::RectF(bar.left + 316.0f, bar.top + 5.0f, bar.left + 348.0f, bar.bottom - 5.0f);
    }

    static inline D2D1_RECT_F GetCloseBtnRect(const D2D1_RECT_F& bar) {
        return D2D1::RectF(bar.left + 350.0f, bar.top + 5.0f, bar.left + 376.0f, bar.bottom - 5.0f);
    }
};

/// @brief Highlight geometry descriptor for active and passive in-page search results.
struct SearchHighlight {
    uint32_t pageIndex = 0;
    D2D1_RECT_F pageRect = { 0, 0, 0, 0 }; // PDF page coordinates in DIPs
    std::vector<D2D1_RECT_F> rects;        // Individual line rectangles
    bool isActive = false;
    uint8_t coordRotationTurns = 0;        ///< Quarter-turn orientation of highlight coordinate space
};

/// @brief Geometric highlight bounding boxes for interactive text selection and TTS tracking.
struct SelectionHighlightSpan {
    uint32_t pageIndex = 0;
    std::vector<D2D1_RECT_F> rects;        // PDF page coordinates in DIPs
    bool isTtsHighlight = false;           // true = warm amber TTS word highlight, false = blue selection
    uint8_t coordRotationTurns = 0;        ///< Quarter-turn orientation of selection coordinate space
};

/// @brief Render info for the floating TTS playback control bar.
struct TtsBarRenderInfo {
    bool visible = false;
    bool isPaused = false;
    std::wstring rateLabel;                ///< e.g. "1.0x", "1.5x"
    std::wstring voiceName;                ///< e.g. "Microsoft Naayf" or "Microsoft David"
    int hoveredBtn = -1;                   ///< -1=none, 0=prev, 1=play/pause, 2=next, 3=speed, 4=close
};

/// @brief Layout calculations for the floating TTS playback bar.
struct TtsBarLayout {
    static constexpr float BAR_WIDTH = 340.0f;
    static constexpr float BAR_HEIGHT = 38.0f;
    static constexpr float BTN_SIZE = 28.0f;

    static inline D2D1_RECT_F GetBarRect(float dipWidth, float topOffset) {
        float left = (dipWidth - BAR_WIDTH) * 0.5f;
        float top = topOffset + 12.0f;
        return D2D1::RectF(left, top, left + BAR_WIDTH, top + BAR_HEIGHT);
    }

    static inline D2D1_RECT_F GetBtnRect(const D2D1_RECT_F& bar, int index) {
        float cy = (bar.top + bar.bottom) * 0.5f;
        float by0 = cy - BTN_SIZE * 0.5f;
        float by1 = cy + BTN_SIZE * 0.5f;

        switch (index) {
        case 0: { // Prev sentence
            float bx0 = bar.left + 8.0f;
            return D2D1::RectF(bx0, by0, bx0 + BTN_SIZE, by1);
        }
        case 1: { // Play / Pause
            float bx0 = bar.left + 8.0f + BTN_SIZE + 4.0f;
            return D2D1::RectF(bx0, by0, bx0 + BTN_SIZE, by1);
        }
        case 2: { // Next sentence
            float bx0 = bar.left + 8.0f + (BTN_SIZE + 4.0f) * 2.0f;
            return D2D1::RectF(bx0, by0, bx0 + BTN_SIZE, by1);
        }
        case 3: { // Speed button
            float bx1 = bar.right - 8.0f - BTN_SIZE - 6.0f;
            return D2D1::RectF(bx1 - 50.0f, by0, bx1, by1);
        }
        case 4: { // Close [X]
            float bx1 = bar.right - 8.0f;
            return D2D1::RectF(bx1 - BTN_SIZE, by0, bx1, by1);
        }
        default:
            return D2D1::RectF(0, 0, 0, 0);
        }
    }

    static inline D2D1_RECT_F GetVoiceInfoRect(const D2D1_RECT_F& bar) {
        float left = bar.left + 8.0f + (BTN_SIZE + 4.0f) * 3.0f + 6.0f;
        float right = bar.right - 8.0f - BTN_SIZE - 6.0f - 54.0f;
        return D2D1::RectF(left, bar.top, (std::max)(left, right), bar.bottom);
    }
};

/// @brief Render descriptor for the popup technical dictionary definition card.
struct DictionaryCardRenderInfo {
    bool visible = false;
    D2D1_RECT_F anchorRect = { 0, 0, 0, 0 }; // Screen DIPs around target word/phrase
    std::wstring word;
    std::wstring definition;
    std::wstring categoryTag;
    uint16_t category = 0;
};

/// @brief Layout geometry calculator for the popup dictionary definition card.
struct DictionaryCardLayout {
    static constexpr float WIDTH = 380.0f;
    static constexpr float MIN_HEIGHT = 130.0f;
    static constexpr float MAX_HEIGHT = 280.0f;

    static inline D2D1_RECT_F CalculateCardRect(const D2D1_RECT_F& anchorRect, float defHeight, float dipWidth, float dipHeight, float topOffset) {
        float cardWidth = (std::min)(WIDTH, (std::max)(100.0f, dipWidth - 24.0f));
        float cardHeight = std::clamp(38.0f + 10.0f + defHeight + 14.0f + 20.0f + 12.0f, MIN_HEIGHT, MAX_HEIGHT);

        float left = (anchorRect.left + anchorRect.right) * 0.5f - cardWidth * 0.5f;
        left = std::clamp(left, 12.0f, (std::max)(12.0f, dipWidth - cardWidth - 12.0f));

        // Prefer placing card above the anchor word
        float top = anchorRect.top - cardHeight - 8.0f;
        if (top < topOffset + 8.0f) {
            // Not enough room above, place below
            top = anchorRect.bottom + 8.0f;
        }
        if (top + cardHeight > dipHeight - 12.0f) {
            top = (std::max)(topOffset + 8.0f, dipHeight - cardHeight - 12.0f);
        }

        return D2D1::RectF(left, top, left + cardWidth, top + cardHeight);
    }
};

/// @brief Render state descriptor for the password authentication modal overlay.
struct PasswordOverlayRenderInfo {
    bool visible = false;
    std::wstring fileName;
    size_t passwordLength = 0;
    std::wstring passwordInput;
    std::wstring errorMessage;
    bool showPassword = false;
    int hoveredButton = 0; // 0: None, 1: Close(X), 2: Show/Hide, 3: Unlock, 4: Cancel

    ~PasswordOverlayRenderInfo() {
        if (!passwordInput.empty()) {
            SecureZeroMemory(passwordInput.data(), passwordInput.size() * sizeof(wchar_t));
            passwordInput.clear();
        }
    }
};

/**
 * @struct LinkHoverRenderInfo
 * @brief Descriptor for the currently hovered hyperlink highlight and bottom-left status preview pill.
 */
struct LinkHoverRenderInfo {
    bool active = false;
    uint32_t pageIndex = 0;
    D2D1_RECT_F pageRect = { 0.0f, 0.0f, 0.0f, 0.0f }; ///< Link rect in page DIP space
    std::wstring label;                                ///< Formatted target text (e.g. "https://..." or "Go to Page 12")
    uint8_t coordRotationTurns = 0;                    ///< Quarter-turn orientation of link rect coordinate space
};

/// @brief Layout geometry calculator for the password entry modal dialog.
struct PasswordOverlayLayout {
    static constexpr float CARD_W = 380.0f;
    static constexpr float CARD_H = 220.0f;

    static inline D2D1_RECT_F GetCardRect(float dipW, float dipH) {
        float left = (dipW - CARD_W) * 0.5f;
        float top  = (dipH - CARD_H) * 0.5f;
        return D2D1::RectF(left, top, left + CARD_W, top + CARD_H);
    }

    static inline D2D1_RECT_F GetCloseBtnRect(const D2D1_RECT_F& card) {
        return D2D1::RectF(card.right - 36.0f, card.top + 10.0f, card.right - 10.0f, card.top + 34.0f);
    }

    static inline D2D1_RECT_F GetInputBoxRect(const D2D1_RECT_F& card) {
        return D2D1::RectF(card.left + 20.0f, card.top + 86.0f, card.right - 72.0f, card.top + 124.0f);
    }

    static inline D2D1_RECT_F GetToggleShowBtnRect(const D2D1_RECT_F& card) {
        return D2D1::RectF(card.right - 66.0f, card.top + 86.0f, card.right - 20.0f, card.top + 124.0f);
    }

    static inline D2D1_RECT_F GetErrorRect(const D2D1_RECT_F& card) {
        return D2D1::RectF(card.left + 20.0f, card.top + 128.0f, card.right - 20.0f, card.top + 152.0f);
    }

    static inline D2D1_RECT_F GetUnlockBtnRect(const D2D1_RECT_F& card) {
        return D2D1::RectF(card.right - 106.0f, card.bottom - 46.0f, card.right - 20.0f, card.bottom - 14.0f);
    }

    static inline D2D1_RECT_F GetCancelBtnRect(const D2D1_RECT_F& card) {
        return D2D1::RectF(card.right - 196.0f, card.bottom - 46.0f, card.right - 114.0f, card.bottom - 14.0f);
    }
};

/// @brief Metadata descriptor displayed inside the document properties modal.
struct DocumentPropertiesRenderInfo {
    bool visible = false;
    // Document Information
    std::wstring title = L"—";
    std::wstring author = L"—";
    std::wstring subject = L"—";
    std::wstring keywords = L"—";
    std::wstring creator = L"—";
    std::wstring producer = L"—";

    // File & Page Details
    std::wstring totalPages = L"—";
    std::wstring fileSize = L"—";
    std::wstring pdfFormat = L"—";
    std::wstring pageSize = L"—";
    std::wstring created = L"—";
    std::wstring modified = L"—";

    // UI state
    int hoveredBtn = 0; // 0=none, 1=close, 2=copy, 3=ok
    bool copyFeedback = false;
};

/// @brief Layout geometry calculator for the document properties modal card.
struct DocumentPropertiesLayout {
    static constexpr float WIDTH = 540.0f;
    static constexpr float HEIGHT = 552.0f;

    static inline D2D1_RECT_F GetCardRect(float dipWidth, float dipHeight) {
        float left = (std::max)(10.0f, (dipWidth - WIDTH) * 0.5f);
        float top = (std::max)(10.0f, (dipHeight - HEIGHT) * 0.5f);
        return D2D1::RectF(left, top, left + WIDTH, top + HEIGHT);
    }

    static inline D2D1_RECT_F GetCloseBtnRect(const D2D1_RECT_F& card) {
        return D2D1::RectF(card.right - 38.0f, card.top + 14.0f, card.right - 14.0f, card.top + 38.0f);
    }

    static inline D2D1_RECT_F GetCopyBtnRect(const D2D1_RECT_F& card) {
        return D2D1::RectF(card.right - 170.0f, card.top + 504.0f, card.right - 86.0f, card.top + 536.0f);
    }

    static inline D2D1_RECT_F GetOkBtnRect(const D2D1_RECT_F& card) {
        return D2D1::RectF(card.right - 76.0f, card.top + 504.0f, card.right - 24.0f, card.top + 536.0f);
    }
};

/// @brief Highlight color choices for the interactive presentation laser pointer.
enum class LaserColor {
    Red,
    Green,
    Cyan,
    Gold
};

/// @brief Position and color state for the presentation laser pointer overlay.
struct LaserPointerRenderInfo {
    bool active = false;
    D2D1_POINT_2F position = { 0.0f, 0.0f }; // in DIPs
    LaserColor color = LaserColor::Red;
};

/// @brief Render state descriptor for the bottom presentation control bar.
struct PresenterBarRenderInfo {
    bool visible = false;
    int hoveredBtn = -1; // -1 = none, 0 = Prev, 1 = Next, 2 = Laser, 3 = Color, 4 = ExitFullscreen
    uint32_t currentPage = 0;
    uint32_t totalPages = 0;
    bool isLaserActive = false;
    LaserColor laserColor = LaserColor::Red;
};

/// @brief Layout geometry calculator for the fullscreen presentation control bar.
struct PresenterBarLayout {
    static constexpr float WIDTH = 340.0f;
    static constexpr float HEIGHT = 44.0f;
    static constexpr float BOTTOM_MARGIN = 20.0f;

    static inline D2D1_RECT_F GetBarRect(float dipWidth, float dipHeight) {
        float left = (dipWidth - WIDTH) * 0.5f;
        float top = dipHeight - HEIGHT - BOTTOM_MARGIN;
        return D2D1::RectF(left, top, left + WIDTH, top + HEIGHT);
    }

    static inline D2D1_RECT_F GetPrevBtnRect(const D2D1_RECT_F& bar) {
        return D2D1::RectF(bar.left + 6.0f, bar.top + 6.0f, bar.left + 46.0f, bar.bottom - 6.0f);
    }
    static inline D2D1_RECT_F GetPageInfoRect(const D2D1_RECT_F& bar) {
        return D2D1::RectF(bar.left + 48.0f, bar.top + 6.0f, bar.left + 148.0f, bar.bottom - 6.0f);
    }
    static inline D2D1_RECT_F GetNextBtnRect(const D2D1_RECT_F& bar) {
        return D2D1::RectF(bar.left + 150.0f, bar.top + 6.0f, bar.left + 190.0f, bar.bottom - 6.0f);
    }
    static inline D2D1_RECT_F GetLaserBtnRect(const D2D1_RECT_F& bar) {
        return D2D1::RectF(bar.left + 196.0f, bar.top + 6.0f, bar.left + 246.0f, bar.bottom - 6.0f);
    }
    static inline D2D1_RECT_F GetColorBtnRect(const D2D1_RECT_F& bar) {
        return D2D1::RectF(bar.left + 250.0f, bar.top + 6.0f, bar.left + 290.0f, bar.bottom - 6.0f);
    }
    static inline D2D1_RECT_F GetExitBtnRect(const D2D1_RECT_F& bar) {
        return D2D1::RectF(bar.left + 294.0f, bar.top + 6.0f, bar.right - 6.0f, bar.bottom - 6.0f);
    }
};

/// @brief Render state descriptor for the keyboard shortcuts and help modal dialog.
struct HelpOverlayRenderInfo {
    bool visible = false;
    int activeCategory = 0; // 0=All, 1=Navigation, 2=Zoom & View, 3=Tabs & Files, 4=Search & Tools
    int hoveredCategory = -1;
    int hoveredClose = 0;   // 0=none, 1=close
};

/// @brief Layout geometry calculator for the keyboard shortcuts and help modal dialog.
struct HelpOverlayLayout {
    static constexpr float WIDTH = 860.0f;
    static constexpr float HEIGHT = 600.0f;

    static inline D2D1_RECT_F GetCardRect(float dipWidth, float dipHeight) {
        float w = (std::min)(WIDTH, dipWidth - 24.0f);
        float h = (std::min)(HEIGHT, dipHeight - 32.0f);
        float left = (std::max)(12.0f, (dipWidth - w) * 0.5f);
        float top = (std::max)(16.0f, (dipHeight - h) * 0.5f);
        return D2D1::RectF(left, top, left + w, top + h);
    }

    static inline D2D1_RECT_F GetCloseBtnRect(const D2D1_RECT_F& card) {
        return D2D1::RectF(card.right - 36.0f, card.top + 12.0f, card.right - 12.0f, card.top + 36.0f);
    }

    static inline D2D1_RECT_F GetCategoryTabRect(const D2D1_RECT_F& card, int index) {
        static const float widths[5] = { 82.0f, 132.0f, 142.0f, 136.0f, 156.0f };
        static const float gap = 6.0f;
        float x = card.left + 24.0f;
        for (int i = 0; i < index && i < 5; ++i) {
            x += widths[i] + gap;
        }
        float w = (index >= 0 && index < 5) ? widths[index] : 82.0f;
        float y = card.top + 46.0f;
        return D2D1::RectF(x, y, x + w, y + 26.0f);
    }
};

/// @brief Hit code identifiers for the About modal dialog.
enum AboutHitId {
    ABOUT_HIT_OUTSIDE = -1,     ///< Clicked outside modal (dismiss)
    ABOUT_HIT_CARD = 0,         ///< Clicked card background
    ABOUT_HIT_CLOSE_BTN = 1,    ///< Top-right [×] close button
    ABOUT_HIT_GITHUB_BTN = 2,   ///< GitHub repository link button
    ABOUT_HIT_COPY_INFO_BTN = 3,///< Copy diagnostics to clipboard button
    ABOUT_HIT_OK_BTN = 4        ///< OK / Close button
};

/// @brief Render information descriptor for the About modal dialog.
struct AboutOverlayRenderInfo {
    bool visible = false;                       ///< Modal visibility flag
    int hoveredId = 0;                          ///< Currently hovered AboutHitId button
    std::wstring version = L"v2.9.1";           ///< Application version string
    std::wstring gpuAdapterName;                ///< Detected GPU adapter description
    float dpiScale = 1.0f;                      ///< Active monitor DPI scale
};

/// @brief Render descriptor passing Print Preview state and the target WinRT page to D2DRenderer.
struct PrintPreviewRenderInfo {
    const PrintPreviewState* pState = nullptr;        ///< Active Print Preview state snapshot
    winrt::Windows::Data::Pdf::PdfPage page{ nullptr }; ///< WinRT page to render in preview pane
    uintptr_t docIdentity = 0;                        ///< Unique pointer/ABI identity of owning PdfDocument
    uint32_t pageIndex = 0;                           ///< 0-based page index being previewed
    D2D1_SIZE_F intrinsicPageSize = { 0.0f, 0.0f };   ///< Unrotated page dimensions in points / DIPs
    uint8_t rotationTurns = 0;                        ///< Active viewer clockwise quarter-turn rotation (0..3)
    bool hasType3Font = false;                        ///< Whether previewed page uses Type 3 fonts
};

/**
 * @class D2DRenderer
 * @brief High-performance Direct2D 1.1 / Direct3D 11 hardware-accelerated rendering engine.
 */
class D2DRenderer {
public:
    D2DRenderer();
    ~D2DRenderer();

    /**
     * @brief Initializes Direct3D device, Direct2D context, and DXGI swap chain.
     * @param hwnd Target window handle.
     * @return true if graphics pipeline initialized successfully.
     */
    bool Initialize(HWND hwnd);

    /**
     * @brief Releases all device-dependent graphics resources.
     */
    void Cleanup();

    /**
     * @brief Handles window resize events and re-creates swap chain buffers.
     * @param width New client width in physical pixels.
     * @param height New client height in physical pixels.
     */
    void Resize(UINT width, UINT height);

    /**
     * @brief Renders the empty/blank state (welcome screen or error message).
     * @param message Informational message to display.
     * @param help Help overlay descriptor.
     * @param tabs Tab strip descriptor.
     * @param isAddHovered Add tab button hover state.
     * @param showGoToPage Whether Go To Page modal is active.
     * @param goToPageBuffer Go To Page input text.
     * @param searchBar Search bar descriptor.
     * @param docProps Document properties descriptor.
     * @param dictCard Dictionary card descriptor.
     * @param laser Laser pointer descriptor.
     * @param presenterBar Presenter bar descriptor.
     * @param ttsBar Read aloud control bar descriptor.
     * @param pRecent Optional recent files and switcher descriptor.
     * @param pPasswordOverlay Optional password prompt overlay descriptor.
     * @param pLinkHover Optional hyperlink hover tooltip/preview descriptor.
     * @param pOptionsOverlay Optional options and preferences overlay descriptor.
     * @param pAboutOverlay Optional About LightPDF modal overlay descriptor.
     * @param pPrintPreview Optional interactive Print Preview modal overlay descriptor.
     * @param pBookmarkPane Optional non-modal left Bookmarks overlay drawer descriptor.
     */
    void RenderBlank(
        const std::wstring& message,
        const HelpOverlayRenderInfo& help = {},
        const std::vector<TabRenderInfo>& tabs = {},
        bool isAddHovered = false,
        bool showGoToPage = false,
        const std::wstring& goToPageBuffer = L"",
        const SearchBarRenderInfo& searchBar = {},
        const DocumentPropertiesRenderInfo& docProps = {},
        const DictionaryCardRenderInfo& dictCard = {},
        const LaserPointerRenderInfo& laser = {},
        const PresenterBarRenderInfo& presenterBar = {},
        const TtsBarRenderInfo& ttsBar = {},
        const RecentRenderInfo* pRecent = nullptr,
        const PasswordOverlayRenderInfo* pPasswordOverlay = nullptr,
        const LinkHoverRenderInfo* pLinkHover = nullptr,
        const OptionsOverlayRenderInfo* pOptionsOverlay = nullptr,
        const AboutOverlayRenderInfo* pAboutOverlay = nullptr,
        const PrintPreviewRenderInfo* pPrintPreview = nullptr,
        const BookmarkPaneRenderInfo* pBookmarkPane = nullptr
    );

    /**
     * @brief Renders a single PDF page centered or panned with all active HUD overlays.
     * @param page WinRT PDF page to render.
     * @param zoom Current zoom scaling factor.
     * @param offsetX Horizontal pan offset in DIPs.
     * @param offsetY Vertical pan offset in DIPs.
     * @param pageSize Page dimensions in PDF points / DIPs.
     * @param currentPageIndex 0-based index of current page.
     * @param totalPages Total page count of document.
     * @param zoomModeText Formatted zoom level / mode indicator string.
     * @param hasType3Font Flag indicating if page contains Type 3 fonts.
     * @param help Help overlay descriptor.
     * @param tabs Tab strip descriptor.
     * @param isAddHovered Add tab button hover state.
     * @param scrollbar Scrollbar descriptor.
     * @param showGoToPage Whether Go To Page modal is active.
     * @param goToPageBuffer Go To Page input text.
     * @param searchBar Search bar descriptor.
     * @param highlights Vector of active search highlight rectangles.
     * @param docProps Document properties descriptor.
     * @param selectionSpans Active text selection highlight rectangles.
     * @param dictCard Dictionary card descriptor.
     * @param laser Laser pointer descriptor.
     * @param presenterBar Presenter bar descriptor.
     * @param ttsBar Read aloud control bar descriptor.
     * @param pRecent Optional recent files and switcher descriptor.
     * @param pPasswordOverlay Optional password prompt overlay descriptor.
     * @param pLinkHover Optional hyperlink hover tooltip/preview descriptor.
     * @param pOptionsOverlay Optional options and preferences overlay descriptor.
     * @param pAboutOverlay Optional About LightPDF modal overlay descriptor.
     * @param rotationTurns Clockwise quarter-turn viewer rotation (0..3).
     * @param pPrintPreview Optional interactive Print Preview modal overlay descriptor.
     * @param pBookmarkPane Optional non-modal left Bookmarks overlay drawer descriptor.
     */
    void RenderPage(
        winrt::Windows::Data::Pdf::PdfPage page,
        float zoom,
        float offsetX,
        float offsetY,
        D2D1_SIZE_F pageSize,
        uint32_t currentPageIndex,
        uint32_t totalPages,
        const std::wstring& zoomModeText,
        bool hasType3Font = false,
        const HelpOverlayRenderInfo& help = {},
        const std::vector<TabRenderInfo>& tabs = {},
        bool isAddHovered = false,
        const ScrollbarRenderInfo& scrollbar = {},
        bool showGoToPage = false,
        const std::wstring& goToPageBuffer = L"",
        const SearchBarRenderInfo& searchBar = {},
        const std::vector<SearchHighlight>& highlights = {},
        const DocumentPropertiesRenderInfo& docProps = {},
        const std::vector<SelectionHighlightSpan>& selectionSpans = {},
        const DictionaryCardRenderInfo& dictCard = {},
        const LaserPointerRenderInfo& laser = {},
        const PresenterBarRenderInfo& presenterBar = {},
        const TtsBarRenderInfo& ttsBar = {},
        const RecentRenderInfo* pRecent = nullptr,
        const PasswordOverlayRenderInfo* pPasswordOverlay = nullptr,
        const LinkHoverRenderInfo* pLinkHover = nullptr,
        const OptionsOverlayRenderInfo* pOptionsOverlay = nullptr,
        const AboutOverlayRenderInfo* pAboutOverlay = nullptr,
        uint8_t rotationTurns = 0,
        const PrintPreviewRenderInfo* pPrintPreview = nullptr,
        const BookmarkPaneRenderInfo* pBookmarkPane = nullptr
    );

    /**
     * @brief Renders multiple visible pages in continuous vertical scroll layout.
     * @param visiblePages Vector of visible page descriptors with WinRT pages and layout offsets.
     * @param zoom Current zoom scaling factor.
     * @param currentPageIndex 0-based index of top-most visible page.
     * @param totalPages Total page count of document.
     * @param zoomModeText Formatted zoom level / mode indicator string.
     * @param isContinuous Layout mode flag (true for continuous vertical scrolling).
     * @param help Help overlay descriptor.
     * @param tabs Tab strip descriptor.
     * @param isAddHovered Add tab button hover state.
     * @param scrollbar Scrollbar descriptor.
     * @param showGoToPage Whether Go To Page modal is active.
     * @param goToPageBuffer Go To Page input text.
     * @param searchBar Search bar descriptor.
     * @param highlights Vector of active search highlight rectangles.
     * @param docProps Document properties descriptor.
     * @param selectionSpans Active text selection highlight rectangles.
     * @param dictCard Dictionary card descriptor.
     * @param laser Laser pointer descriptor.
     * @param presenterBar Presenter bar descriptor.
     * @param ttsBar Read aloud control bar descriptor.
     * @param pRecent Optional recent files and switcher descriptor.
     * @param pPasswordOverlay Optional password prompt overlay descriptor.
     * @param pLinkHover Optional hyperlink hover tooltip/preview descriptor.
     * @param pOptionsOverlay Optional options and preferences overlay descriptor.
     * @param pAboutOverlay Optional About LightPDF modal overlay descriptor.
     * @param pPrintPreview Optional interactive Print Preview modal overlay descriptor.
     * @param pBookmarkPane Optional non-modal left Bookmarks overlay drawer descriptor.
     */
    void RenderContinuous(
        const std::vector<ContinuousPageInfo>& visiblePages,
        float zoom,
        uint32_t currentPageIndex,
        uint32_t totalPages,
        const std::wstring& zoomModeText,
        bool isContinuous,
        const HelpOverlayRenderInfo& help = {},
        const std::vector<TabRenderInfo>& tabs = {},
        bool isAddHovered = false,
        const ScrollbarRenderInfo& scrollbar = {},
        bool showGoToPage = false,
        const std::wstring& goToPageBuffer = L"",
        const SearchBarRenderInfo& searchBar = {},
        const std::vector<SearchHighlight>& highlights = {},
        const DocumentPropertiesRenderInfo& docProps = {},
        const std::vector<SelectionHighlightSpan>& selectionSpans = {},
        const DictionaryCardRenderInfo& dictCard = {},
        const LaserPointerRenderInfo& laser = {},
        const PresenterBarRenderInfo& presenterBar = {},
        const TtsBarRenderInfo& ttsBar = {},
        const RecentRenderInfo* pRecent = nullptr,
        const PasswordOverlayRenderInfo* pPasswordOverlay = nullptr,
        const LinkHoverRenderInfo* pLinkHover = nullptr,
        const OptionsOverlayRenderInfo* pOptionsOverlay = nullptr,
        const AboutOverlayRenderInfo* pAboutOverlay = nullptr,
        const PrintPreviewRenderInfo* pPrintPreview = nullptr,
        const BookmarkPaneRenderInfo* pBookmarkPane = nullptr
    );

    /// @brief Sets the active page color filter theme (Original, Night, Sepia).
    void SetPageTheme(PageTheme theme) { m_pageTheme = theme; }

    /// @brief Returns the active page color filter theme.
    PageTheme GetPageTheme() const { return m_pageTheme; }

    /// @brief Draws the floating dictionary translation card.
    void DrawDictionaryCard(const DictionaryCardRenderInfo& dictCard);

    /// @brief Draws the presentation laser pointer dot and halo glow.
    void DrawLaserPointer(const LaserPointerRenderInfo& laser);

    /// @brief Draws the presenter floating control bar.
    void DrawPresenterBar(const PresenterBarRenderInfo& presenterBar);

    /// @brief Draws the Read Aloud floating playback control bar.
    void DrawTtsBar(const TtsBarRenderInfo& ttsBar, float topOffset = 0.0f);

    /// @brief Draws the modal Password Prompt overlay.
    void DrawPasswordOverlay(const PasswordOverlayRenderInfo& pwdInfo);

    /// @brief Draws the modal Options & Preferences overlay.
    void DrawOptionsOverlay(const OptionsOverlayRenderInfo& optInfo);

    /// @brief Draws the modal About LightPDF overlay.
    /// @param aboutInfo Render information and state for the About dialog.
    void DrawAboutOverlay(const AboutOverlayRenderInfo& aboutInfo);

    /// @brief Hit-tests password prompt modal buttons.
    int HitTestPasswordOverlay(POINT pt) const;

    /// @brief Hit-tests Options modal tabs, toggles, and buttons.
    int HitTestOptionsOverlay(POINT pt, int activeCategory) const;

    /// @brief Hit-tests About modal buttons.
    /// @param pt Mouse point in client pixel coordinates.
    /// @return Hit-test identifier (AboutHitId).
    int HitTestAboutOverlay(POINT pt) const;

    /// @brief Hit-tests document properties modal buttons.
    int HitTestDocumentProperties(POINT pt) const;

    /// @brief Hit-tests keyboard shortcut help modal buttons.
    int HitTestHelpOverlay(POINT pt) const;

    /// @brief Hit-tests presenter floating toolbar buttons.
    int HitTestPresenterBar(POINT pt) const;

    /// @brief Hit-tests Read Aloud floating toolbar buttons.
    int HitTestTtsBar(POINT pt, bool hasTabs = false) const;

    /**
     * @brief Renders a page directly to a printer device context (HDC).
     * @param page WinRT PDF page.
     * @param hdc Printer device context.
     * @param pageSize Dimensions of page.
     * @param hasType3Font Whether page uses Type 3 fonts.
     * @param rotationTurns Clockwise quarter-turn viewer rotation (0..3).
     * @param allowAutoRotateFallback Whether to rotate 90 degrees clockwise if paper and page orientations mismatch.
     * @param scaleMode Scaling mode (FitToPage or ActualSize).
     * @param marginMode Extra print margin mode (None, Narrow, or Normal).
     * @param colorMode Color output mode (Color or Grayscale).
     * @return true on success.
     */
    bool PrintPageToHdc(
        winrt::Windows::Data::Pdf::PdfPage page,
        HDC hdc,
        D2D1_SIZE_F pageSize,
        bool hasType3Font = false,
        uint8_t rotationTurns = 0,
        bool allowAutoRotateFallback = false,
        PrintUtils::PrintScaleMode scaleMode = PrintUtils::PrintScaleMode::FitToPage,
        PrintUtils::PrintMarginMode marginMode = PrintUtils::PrintMarginMode::None,
        PrintUtils::PrintColorMode colorMode = PrintUtils::PrintColorMode::Color
    );

    /**
     * @brief Releases the cached Print Preview page bitmap.
     */
    void InvalidatePrintPreviewCache() {
        std::lock_guard<std::mutex> lock(m_renderMutex);
        m_printPreviewBitmap = nullptr;
        m_printPreviewDocId = 0;
        m_printPreviewPageIdx = UINT32_MAX;
        m_printPreviewBmpW = 0;
        m_printPreviewBmpH = 0;
        m_printPreviewHitBoxes.clear();
        m_printPreviewCardRect = {};
        m_printPreviewDropdownRect = {};
        m_printPreviewAreaRect = {};
    }

    /**
     * @brief Hit-tests client coordinates against the rendered Print Preview modal controls.
     * @param pt Mouse point in client physical pixels.
     * @param outDropdownIdx Receives clicked/hovered dropdown item index (or -1).
     * @return Matching PrintPreviewUiId control identifier.
     */
    PrintPreviewUiId HitTestPrintPreviewOverlay(POINT pt, int& outDropdownIdx) const;

    /**
     * @brief Returns whether a client pixel point lies inside the active Print Preview left preview pane.
     * @param pt Mouse point in client physical pixels.
     * @return true if point is inside the preview sheet area.
     */
    bool IsPointInPrintPreviewArea(POINT pt) const;

    /**
     * @brief Returns whether a client pixel point lies inside the active Print Preview dropdown popup.
     * @param pt Mouse point in client physical pixels.
     * @return true if point is inside the expanded dropdown list.
     */
    bool IsPointInPrintPreviewDropdown(POINT pt) const;

    /// @brief Returns current monitor DPI.
    float GetDpi() const { return m_dpi; }

    /// @brief Retrieves the active GPU adapter description from DXGI.
    /// @return Wide string containing GPU adapter name.
    std::wstring GetGpuAdapterName() const;

    /// @brief Updates DPI scaling and recreates typography layouts.
    void UpdateDpi(float dpi);

    /// @brief Window client width in physical pixels.
    UINT GetWidth() const { return m_width; }

    /// @brief Window client height in physical pixels.
    UINT GetHeight() const { return m_height; }

    void InvalidatePageCache() {
        std::lock_guard<std::mutex> lock(m_renderMutex);
        m_continuousPageCache.clear();
        m_thumbnailCache.clear();
    }

    /**
     * @brief Returns true if a thumbnail bitmap for the given document and page is cached on the GPU.
     * @param docIdentity Unique pointer identity of the WinRT PDF document.
     * @param pageIndex 0-based PDF page index.
     * @return true if cached in m_thumbnailCache.
     */
    bool HasCachedThumbnail(uintptr_t docIdentity, uint32_t pageIndex) const;

    /**
     * @brief Releases all cached GPU thumbnail bitmaps immediately to free VRAM.
     */
    void ClearThumbnailCache() {
        std::lock_guard<std::mutex> lock(m_renderMutex);
        m_thumbnailCache.clear();
        m_thumbnailCacheClock = 0;
    }

private:
    bool CreateDeviceIndependentResources();
    bool CreateDeviceResources();
    bool CreateWindowSizeDependentResources();
    void DiscardDeviceResources();
    void EndDrawAndPresent();
    void DrawHelpOverlay(const HelpOverlayRenderInfo& help);
    void DrawTabBar(const std::vector<TabRenderInfo>& tabs, bool isAddHovered);
    void DrawScrollbar(const ScrollbarRenderInfo& scrollbar);
    void DrawGoToPageOverlay(const std::wstring& buffer, uint32_t totalPages);
    void DrawSearchBar(const SearchBarRenderInfo& searchBar);
    void DrawDocumentProperties(const DocumentPropertiesRenderInfo& props);
    void DrawPageBitmapWithTheme(ID2D1Bitmap1* pBitmap, const D2D1_RECT_F& destRect);
    void DrawOverlays(
        const std::vector<TabRenderInfo>& tabs,
        bool isAddHovered,
        const ScrollbarRenderInfo* pScrollbar,
        bool showGoToPage,
        const std::wstring& goToPageBuffer,
        uint32_t totalPages,
        const SearchBarRenderInfo& searchBar,
        const HelpOverlayRenderInfo& help,
        const DocumentPropertiesRenderInfo& docProps,
        const DictionaryCardRenderInfo* pDictCard = nullptr,
        const LaserPointerRenderInfo* pLaser = nullptr,
        const PresenterBarRenderInfo* pPresenterBar = nullptr,
        const TtsBarRenderInfo* pTtsBar = nullptr,
        const RecentRenderInfo* pRecent = nullptr,
        const PasswordOverlayRenderInfo* pPasswordOverlay = nullptr,
        const LinkHoverRenderInfo* pLinkHover = nullptr,
        const OptionsOverlayRenderInfo* pOptionsOverlay = nullptr,
        const AboutOverlayRenderInfo* pAboutOverlay = nullptr,
        const PrintPreviewRenderInfo* pPrintPreview = nullptr,
        const BookmarkPaneRenderInfo* pBookmarkPane = nullptr
    );

    /// @brief Draws the non-modal left Bookmarks overlay drawer.
    void DrawBookmarkPane(const BookmarkPaneRenderInfo& bookmarkInfo);

    /// @brief Draws the floating bottom-left URL preview pill when hovering over an interactive hyperlink.
    void DrawLinkPreviewPill(const LinkHoverRenderInfo& linkHover, float leftMarginDip = 16.0f);
    void EnsurePrintPreviewBitmapLocked(const PrintPreviewRenderInfo* pPrintPreview);
    void EnsureThumbnailBitmapLocked(const BookmarkPaneRenderInfo* pBookmarkPane);
    void DrawPrintPreviewOverlay(const PrintPreviewRenderInfo& previewInfo);

    HWND m_hwnd = nullptr;
    UINT m_width = 0;
    UINT m_height = 0;
    float m_dpi = 96.0f;

    // Direct3D & DXGI
    ComPtr<ID3D11Device> m_d3dDevice;
    ComPtr<ID3D11DeviceContext> m_d3dContext;
    ComPtr<IDXGISwapChain1> m_swapChain;

    // Direct2D
    ComPtr<ID2D1Factory1> m_d2dFactory;
    ComPtr<ID2D1Device> m_d2dDevice;
    ComPtr<ID2D1DeviceContext> m_d2dContext;
    ComPtr<ID2D1Bitmap1> m_d2dTargetBitmap;

    // DirectWrite (HUD overlay)
    ComPtr<IDWriteFactory> m_dwriteFactory;
    ComPtr<IDWriteTextFormat> m_textFormatHud;
    ComPtr<IDWriteTextFormat> m_textFormatBlank;
    ComPtr<IDWriteTextFormat> m_textFormatHelpTitle;
    ComPtr<IDWriteTextFormat> m_textFormatHelpSub;
    ComPtr<IDWriteTextFormat> m_textFormatHelpKey;
    ComPtr<IDWriteTextFormat> m_textFormatHelpDesc;
    ComPtr<IDWriteTextFormat> m_textFormatHelpSection;
    ComPtr<IDWriteTextFormat> m_textFormatHelpColKey;
    ComPtr<IDWriteTextFormat> m_textFormatHelpColDesc;
    ComPtr<IDWriteTextFormat> m_textFormatHelpSingleKey;
    ComPtr<IDWriteTextFormat> m_textFormatHelpSingleDesc;
    ComPtr<IDWriteTextFormat> m_textFormatHelpFooterLeft;
    ComPtr<IDWriteTextFormat> m_textFormatHelpFooterRight;
    ComPtr<IDWriteTextFormat> m_textFormatTab;
    ComPtr<IDWriteTextFormat> m_textFormatTabClose;
    ComPtr<IDWriteTextFormat> m_textFormatTabAdd;
    ComPtr<IDWriteTextFormat> m_textFormatGoToPageInput;

    // Brushes
    ComPtr<ID2D1SolidColorBrush> m_brushBg;
    ComPtr<ID2D1SolidColorBrush> m_brushPageBg;
    ComPtr<ID2D1SolidColorBrush> m_brushThemeNightBg;
    ComPtr<ID2D1SolidColorBrush> m_brushThemeSepiaBg;
    ComPtr<ID2D1SolidColorBrush> m_brushPageShadow;
    ComPtr<ID2D1SolidColorBrush> m_brushPageBorder;
    ComPtr<ID2D1SolidColorBrush> m_brushThemeNightBorder;
    ComPtr<ID2D1SolidColorBrush> m_brushHudBg;
    ComPtr<ID2D1SolidColorBrush> m_brushHudBorder;
    ComPtr<ID2D1SolidColorBrush> m_brushHudText;
    ComPtr<ID2D1SolidColorBrush> m_brushBlankText;

    // Help Overlay Brushes
    ComPtr<ID2D1SolidColorBrush> m_brushHelpBackdrop;
    ComPtr<ID2D1SolidColorBrush> m_brushHelpCardBg;
    ComPtr<ID2D1SolidColorBrush> m_brushHelpCardBorder;
    ComPtr<ID2D1SolidColorBrush> m_brushHelpKeyText;
    ComPtr<ID2D1SolidColorBrush> m_brushHelpDescText;
    ComPtr<ID2D1SolidColorBrush> m_brushHelpSubText;
    ComPtr<ID2D1SolidColorBrush> m_brushHelpKeycapBg;
    ComPtr<ID2D1SolidColorBrush> m_brushHelpKeycapBorder;
    ComPtr<ID2D1SolidColorBrush> m_brushHelpRowAlt;

    // Tab Bar Brushes
    ComPtr<ID2D1SolidColorBrush> m_brushTabBarBg;
    ComPtr<ID2D1SolidColorBrush> m_brushTabActiveBg;
    ComPtr<ID2D1SolidColorBrush> m_brushTabInactiveBg;
    ComPtr<ID2D1SolidColorBrush> m_brushTabHoverBg;
    ComPtr<ID2D1SolidColorBrush> m_brushTabBorder;
    ComPtr<ID2D1SolidColorBrush> m_brushTabAccent;
    ComPtr<ID2D1SolidColorBrush> m_brushTabCloseHover;
    ComPtr<ID2D1SolidColorBrush> m_brushTabText;
    ComPtr<ID2D1SolidColorBrush> m_brushTabTextInactive;

    // Scrollbar & Go to Page Brushes
    ComPtr<ID2D1SolidColorBrush> m_brushScrollbarTrack;
    ComPtr<ID2D1SolidColorBrush> m_brushScrollbarThumb;
    ComPtr<ID2D1SolidColorBrush> m_brushScrollbarThumbHover;
    ComPtr<ID2D1SolidColorBrush> m_brushGoToPageBox;

    // Search Bar & Highlight Brushes & Formats
    ComPtr<IDWriteTextFormat> m_textFormatSearchInput;
    ComPtr<IDWriteTextFormat> m_textFormatSearchBadge;
    ComPtr<IDWriteTextFormat> m_textFormatSearchBtn;

    ComPtr<ID2D1SolidColorBrush> m_brushSearchHighlight;
    ComPtr<ID2D1SolidColorBrush> m_brushSearchActiveHighlight;
    ComPtr<ID2D1SolidColorBrush> m_brushSearchActiveBorder;
    ComPtr<ID2D1SolidColorBrush> m_brushSearchBtnBg;
    ComPtr<ID2D1SolidColorBrush> m_brushSearchBtnActive;
    ComPtr<ID2D1SolidColorBrush> m_brushTextSelection;

    // Document Properties Formats & Brushes
    ComPtr<IDWriteTextFormat> m_textFormatPropsLabel;
    ComPtr<IDWriteTextFormat> m_textFormatPropsSection;
    ComPtr<IDWriteTextFormat> m_textFormatAboutTitle;
    ComPtr<ID2D1SolidColorBrush> m_brushPropsAccent;
    ComPtr<ID2D1SolidColorBrush> m_brushPropsBtn;
    ComPtr<ID2D1SolidColorBrush> m_brushPropsBtnHover;
    ComPtr<ID2D1SolidColorBrush> m_brushPropsSecBtn;
    ComPtr<ID2D1SolidColorBrush> m_brushPropsSecBtnHover;
    ComPtr<ID2D1SolidColorBrush> m_brushPropsSuccess;

    // Dictionary Card Formats & Brushes
    ComPtr<IDWriteTextFormat> m_textFormatDictWord;
    ComPtr<IDWriteTextFormat> m_textFormatDictTag;
    ComPtr<IDWriteTextFormat> m_textFormatDictDef;
    ComPtr<IDWriteTextFormat> m_textFormatDictHint;
    ComPtr<ID2D1SolidColorBrush> m_brushDictCardBg;
    ComPtr<ID2D1SolidColorBrush> m_brushDictCardBorder;
    ComPtr<ID2D1SolidColorBrush> m_brushDictTagBg;
    ComPtr<ID2D1SolidColorBrush> m_brushDictTagText;
    ComPtr<ID2D1SolidColorBrush> m_brushDictDefText;
    ComPtr<ID2D1SolidColorBrush> m_brushDictHintText;

    // Laser Pointer & Presenter Bar Brushes & Formats
    ComPtr<IDWriteTextFormat> m_textFormatPresenter;
    ComPtr<ID2D1SolidColorBrush> m_brushLaserOuter;
    ComPtr<ID2D1SolidColorBrush> m_brushLaserMiddle;
    ComPtr<ID2D1SolidColorBrush> m_brushLaserCore;
    ComPtr<ID2D1SolidColorBrush> m_brushPresenterBtnHover;
    ComPtr<ID2D1SolidColorBrush> m_brushPresenterBtnActive;

    // Read Aloud (TTS) Formats & Brushes
    ComPtr<IDWriteTextFormat> m_textFormatTtsBar;
    ComPtr<IDWriteTextFormat> m_textFormatTtsSpeed;
    ComPtr<ID2D1SolidColorBrush> m_brushTtsHighlight;
    ComPtr<ID2D1SolidColorBrush> m_brushTtsBarBg;
    ComPtr<ID2D1SolidColorBrush> m_brushTtsBarBorder;
    ComPtr<ID2D1SolidColorBrush> m_brushTtsBarText;
    ComPtr<ID2D1SolidColorBrush> m_brushTtsBarBtnHover;
    ComPtr<ID2D1SolidColorBrush> m_brushTtsBarBtnActive;

    // Native PDF Hardware Renderer
    ComPtr<IPdfRendererNative> m_pdfRenderer;

    // WIC Factory for safe stream rasterization fallback (e.g. Type 3 fonts)
    ComPtr<IWICImagingFactory> m_wicFactory;

    bool RasterizePageViaStream(
        winrt::Windows::Data::Pdf::PdfPage page,
        UINT32 renderW,
        UINT32 renderH,
        ComPtr<ID2D1Bitmap1>& outBitmap
    );

    // Multi-page LRU Bitmap Cache for smooth continuous and single-page viewing (up to 8 pages)
    static constexpr size_t MAX_CONTINUOUS_CACHED_PAGES = 8;
    std::vector<PageBitmapCache> m_continuousPageCache;
    uint64_t m_continuousCacheClock = 0;

    // Cached print textures and readback buffer to avoid 70MB allocation/deallocation per page
    ComPtr<ID3D11Texture2D> m_printRenderTexture;
    ComPtr<ID3D11Texture2D> m_printStagingTexture;
    ComPtr<ID2D1Bitmap1> m_printTargetBitmap;
    UINT m_cachedPrintW = 0;
    UINT m_cachedPrintH = 0;
    std::vector<uint8_t> m_printPixelBuffer;

    // Cached DirectWrite text layout for search bar
    Microsoft::WRL::ComPtr<IDWriteTextLayout> m_cachedSearchLayout;
    std::wstring m_cachedSearchQuery;
    float m_cachedSearchLayoutW = 0.0f;
    float m_cachedSearchLayoutH = 0.0f;
    FLOAT m_cachedSearchCaretX = 0.0f;

    // Page Theme Effect (Night Mode / Sepia Filter)
    ComPtr<ID2D1Effect> m_colorMatrixEffect;
    PageTheme m_pageTheme = static_cast<PageTheme>(0);

    // Cached Print Preview bitmap and hit-test geometry
    ComPtr<ID2D1Bitmap1> m_printPreviewBitmap;
    uintptr_t m_printPreviewDocId = 0;
    uint32_t m_printPreviewPageIdx = UINT32_MAX;
    UINT32 m_printPreviewBmpW = 0;
    UINT32 m_printPreviewBmpH = 0;
    bool m_printPreviewHasType3 = false;
    std::vector<PrintPreviewHitBox> m_printPreviewHitBoxes;
    D2D1_RECT_F m_printPreviewCardRect = {};
    D2D1_RECT_F m_printPreviewDropdownRect = {};
    D2D1_RECT_F m_printPreviewAreaRect = {};

    /// @brief Cached GPU thumbnail entry for the unified Navigation drawer Thumbnails tab.
    struct ThumbnailBitmapCache {
        uintptr_t docIdentity = 0;
        uint32_t pageIndex = 0;
        UINT32 pixelW = 0;
        UINT32 pixelH = 0;
        uint64_t lastUsedTime = 0;
        ComPtr<ID2D1Bitmap1> bitmap;
    };

    static constexpr size_t MAX_THUMBNAIL_CACHED_PAGES = 32;
    std::vector<ThumbnailBitmapCache> m_thumbnailCache;
    uint64_t m_thumbnailCacheClock = 0;

    // Mutex for thread-safe rendering between UI and background print worker
    mutable std::mutex m_renderMutex;
};
