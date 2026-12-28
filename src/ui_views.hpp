/**
 * @file ui_views.hpp
 * @brief Modular Direct2D HUD and overlay rendering components for LightPDF.
 */

#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <d2d1_1.h>
#include <dwrite.h>
#include <wrl/client.h>
#include <string>
#include <vector>
#include "d2d_renderer.hpp"
#include "recent_files_controller.hpp"
#include "settings_controller.hpp"
#include "print_preview_controller.hpp"
#include "bookmark_controller.hpp"

/**
 * @namespace UIViews
 * @brief Encapsulates decoupled Direct2D drawing subroutines for controls, HUDs, and popups.
 */
namespace UIViews {

// =========================================================================
// 1. TabStrip View
// =========================================================================

/// @brief Pre-allocated brush and typography resources for rendering the tab strip.
struct TabStripResources {
    ID2D1SolidColorBrush* brushTabBarBg = nullptr;
    ID2D1SolidColorBrush* brushTabBorder = nullptr;
    ID2D1SolidColorBrush* brushTabActiveBg = nullptr;
    ID2D1SolidColorBrush* brushTabAccent = nullptr;
    ID2D1SolidColorBrush* brushTabHoverBg = nullptr;
    ID2D1SolidColorBrush* brushTabInactiveBg = nullptr;
    ID2D1SolidColorBrush* brushTabText = nullptr;
    ID2D1SolidColorBrush* brushTabTextInactive = nullptr;
    ID2D1SolidColorBrush* brushTabCloseHover = nullptr;
    IDWriteTextFormat* textFormatTab = nullptr;
    IDWriteTextFormat* textFormatTabClose = nullptr;
    IDWriteTextFormat* textFormatTabAdd = nullptr;
};

/// @brief Renders the multi-tab navigation bar at the top of the window.
class TabStripView {
public:
    /**
     * @brief Renders the tab strip bar.
     * @param ctx Active Direct2D device context.
     * @param tabs Vector of tab descriptions.
     * @param isAddHovered Whether the '+' new tab button is hovered.
     * @param dipWidth Window client width in DIPs.
     * @param res Resource bundle for tab strip rendering.
     */
    static void Render(
        ID2D1DeviceContext* ctx,
        const std::vector<TabRenderInfo>& tabs,
        bool isAddHovered,
        float dipWidth,
        const TabStripResources& res
    );
};

// =========================================================================
// 2. ScrollBar View
// =========================================================================

/// @brief Pre-allocated brush and typography resources for scrollbar and HUD badge.
struct ScrollBarResources {
    ID2D1SolidColorBrush* brushScrollbarTrack = nullptr;
    ID2D1SolidColorBrush* brushScrollbarThumb = nullptr;
    ID2D1SolidColorBrush* brushScrollbarThumbHover = nullptr;
    ID2D1SolidColorBrush* brushHudBg = nullptr;
    ID2D1SolidColorBrush* brushHudBorder = nullptr;
    ID2D1SolidColorBrush* brushHudText = nullptr;
    IDWriteTextFormat* textFormatHud = nullptr;
};

/// @brief Renders the minimalist auto-hiding scrollbar and page number bubble HUD.
class ScrollBarView {
public:
    /**
     * @brief Renders the scrollbar track, thumb, and hover tooltip.
     * @param ctx Active Direct2D device context.
     * @param scrollbar Scrollbar layout and state metrics.
     * @param dipWidth Window client width in DIPs.
     * @param res Resource bundle for scrollbar rendering.
     */
    static void Render(
        ID2D1DeviceContext* ctx,
        const ScrollbarRenderInfo& scrollbar,
        float dipWidth,
        const ScrollBarResources& res
    );
};

// =========================================================================
// 3. GoToPage Overlay View
// =========================================================================

/// @brief Pre-allocated brush and typography resources for the Go To Page modal popup.
struct GoToPageOverlayResources {
    ID2D1SolidColorBrush* brushHelpBackdrop = nullptr;
    ID2D1SolidColorBrush* brushPageShadow = nullptr;
    ID2D1SolidColorBrush* brushHelpCardBg = nullptr;
    ID2D1SolidColorBrush* brushTabAccent = nullptr;
    ID2D1SolidColorBrush* brushHudText = nullptr;
    ID2D1SolidColorBrush* brushGoToPageBox = nullptr;
    ID2D1SolidColorBrush* brushTabBorder = nullptr;
    ID2D1SolidColorBrush* brushHelpSubText = nullptr;
    IDWriteTextFormat* textFormatHelpTitle = nullptr;
    IDWriteTextFormat* textFormatGoToPageInput = nullptr;
    IDWriteTextFormat* textFormatHelpSub = nullptr;
};

/// @brief Renders the modal numeric jump-to-page dialog (Ctrl+G).
class GoToPageOverlayView {
public:
    /**
     * @brief Renders the Go To Page dialog card.
     * @param ctx Active Direct2D device context.
     * @param buffer Current text input digits typed by the user.
     * @param totalPages Total page count of the active document.
     * @param dipWidth Window client width in DIPs.
     * @param dipHeight Window client height in DIPs.
     * @param res Resource bundle for Go To Page rendering.
     */
    static void Render(
        ID2D1DeviceContext* ctx,
        const std::wstring& buffer,
        uint32_t totalPages,
        float dipWidth,
        float dipHeight,
        const GoToPageOverlayResources& res
    );
};

// =========================================================================
// 4. SearchBar View
// =========================================================================

/// @brief Text layout cache for the search bar input query and blinking caret.
struct SearchBarCache {
    Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
    std::wstring query;
    float layoutW = 0.0f;
    float layoutH = 0.0f;
    FLOAT caretX = 0.0f;
};

/// @brief Pre-allocated brush and typography resources for the floating search bar.
struct SearchBarResources {
    ID2D1SolidColorBrush* brushPageShadow = nullptr;
    ID2D1SolidColorBrush* brushHudBg = nullptr;
    ID2D1SolidColorBrush* brushHudBorder = nullptr;
    ID2D1SolidColorBrush* brushHudText = nullptr;
    ID2D1SolidColorBrush* brushTabTextInactive = nullptr;
    ID2D1SolidColorBrush* brushHelpKeyText = nullptr;
    ID2D1SolidColorBrush* brushSearchBtnBg = nullptr;
    ID2D1SolidColorBrush* brushSearchBtnActive = nullptr;
    ID2D1SolidColorBrush* brushTabAccent = nullptr;
    ID2D1SolidColorBrush* brushTabCloseHover = nullptr;
    IDWriteTextFormat* textFormatSearchInput = nullptr;
    IDWriteTextFormat* textFormatSearchBadge = nullptr;
    IDWriteTextFormat* textFormatSearchBtn = nullptr;
};

/// @brief Renders the floating search bar with match count badge and navigation buttons.
class SearchBarView {
public:
    /**
     * @brief Renders the floating search bar.
     * @param ctx Active Direct2D device context.
     * @param dwriteFactory DirectWrite factory for creating text layouts.
     * @param searchBar Search bar state descriptor.
     * @param dipWidth Window client width in DIPs.
     * @param res Resource bundle for search bar rendering.
     * @param cache Reusable text layout cache for the input box.
     */
    static void Render(
        ID2D1DeviceContext* ctx,
        IDWriteFactory* dwriteFactory,
        const SearchBarRenderInfo& searchBar,
        float dipWidth,
        const SearchBarResources& res,
        SearchBarCache& cache
    );
};

// =========================================================================
// 5. HelpOverlay View
// =========================================================================

/// @brief Pre-allocated brush and typography resources for the keyboard shortcut cheatsheet.
struct HelpOverlayResources {
    ID2D1SolidColorBrush* brushHelpBackdrop = nullptr;
    ID2D1SolidColorBrush* brushPageShadow = nullptr;
    ID2D1SolidColorBrush* brushHelpCardBg = nullptr;
    ID2D1SolidColorBrush* brushHelpCardBorder = nullptr;
    ID2D1SolidColorBrush* brushHudText = nullptr;
    ID2D1SolidColorBrush* brushTabCloseHover = nullptr;
    ID2D1SolidColorBrush* brushHelpSubText = nullptr;
    ID2D1SolidColorBrush* brushSearchBtnActive = nullptr;
    ID2D1SolidColorBrush* brushTabAccent = nullptr;
    ID2D1SolidColorBrush* brushTabHoverBg = nullptr;
    ID2D1SolidColorBrush* brushSearchBtnBg = nullptr;
    ID2D1SolidColorBrush* brushTabTextInactive = nullptr;
    ID2D1SolidColorBrush* brushTabBorder = nullptr;
    ID2D1SolidColorBrush* brushPropsAccent = nullptr;
    ID2D1SolidColorBrush* brushHelpKeyText = nullptr;
    ID2D1SolidColorBrush* brushHelpDescText = nullptr;
    ID2D1SolidColorBrush* brushHelpRowAlt = nullptr;
    ID2D1SolidColorBrush* brushHelpKeycapBg = nullptr;
    ID2D1SolidColorBrush* brushHelpKeycapBorder = nullptr;

    IDWriteTextFormat* textFormatHelpTitle = nullptr;
    IDWriteTextFormat* textFormatTabClose = nullptr;
    IDWriteTextFormat* textFormatSearchBtn = nullptr;
    IDWriteTextFormat* textFormatHelpSection = nullptr;
    IDWriteTextFormat* textFormatHelpColKey = nullptr;
    IDWriteTextFormat* textFormatHelpColDesc = nullptr;
    IDWriteTextFormat* textFormatHelpSingleKey = nullptr;
    IDWriteTextFormat* textFormatHelpSingleDesc = nullptr;
    IDWriteTextFormat* textFormatHelpFooterLeft = nullptr;
    IDWriteTextFormat* textFormatHelpFooterRight = nullptr;
};

/// @brief Renders the categorization-enabled keyboard shortcuts and mouse actions cheatsheet modal (F1 / ?).
class HelpOverlayView {
public:
    /**
     * @brief Renders the shortcuts cheatsheet modal dialog.
     * @param ctx Active Direct2D device context.
     * @param help State and category filter descriptor.
     * @param dipWidth Window client width in DIPs.
     * @param dipHeight Window client height in DIPs.
     * @param res Resource bundle for help overlay.
     */
    static void Render(
        ID2D1DeviceContext* ctx,
        const HelpOverlayRenderInfo& help,
        float dipWidth,
        float dipHeight,
        const HelpOverlayResources& res
    );

    /**
     * @brief Hit-tests category tabs and close button in help modal.
     * @param pt Mouse point in client coordinates.
     * @param width Window width in physical pixels.
     * @param height Window height in physical pixels.
     * @param dpi Monitor DPI scale.
     * @return Button/category index hit.
     */
    static int HitTest(POINT pt, UINT width, UINT height, float dpi);
};

// =========================================================================
// 6. DocProperties View
// =========================================================================

/// @brief Pre-allocated brush and typography resources for document metadata dialog.
struct DocPropertiesResources {
    ID2D1SolidColorBrush* brushHelpBackdrop = nullptr;
    ID2D1SolidColorBrush* brushPageShadow = nullptr;
    ID2D1SolidColorBrush* brushHelpCardBg = nullptr;
    ID2D1SolidColorBrush* brushHelpCardBorder = nullptr;
    ID2D1SolidColorBrush* brushHudText = nullptr;
    ID2D1SolidColorBrush* brushPropsSecBtnHover = nullptr;
    ID2D1SolidColorBrush* brushHelpSubText = nullptr;
    ID2D1SolidColorBrush* brushPropsAccent = nullptr;
    ID2D1SolidColorBrush* brushPropsBtn = nullptr;
    ID2D1SolidColorBrush* brushPropsBtnHover = nullptr;
    ID2D1SolidColorBrush* brushPropsSecBtn = nullptr;
    ID2D1SolidColorBrush* brushPropsSuccess = nullptr;
    ID2D1SolidColorBrush* brushPageBg = nullptr;

    IDWriteTextFormat* textFormatHelpTitle = nullptr;
    IDWriteTextFormat* textFormatTabClose = nullptr;
    IDWriteTextFormat* textFormatPropsSection = nullptr;
    IDWriteTextFormat* textFormatPropsLabel = nullptr;
    IDWriteTextFormat* textFormatTab = nullptr;
};

/// @brief Renders the PDF metadata properties modal dialog (Ctrl+D).
class DocPropertiesView {
public:
    /**
     * @brief Renders the document properties dialog card.
     * @param ctx Active Direct2D device context.
     * @param props Extracted document metadata properties.
     * @param dipWidth Window client width in DIPs.
     * @param dipHeight Window client height in DIPs.
     * @param res Resource bundle for document properties.
     */
    static void Render(
        ID2D1DeviceContext* ctx,
        const DocumentPropertiesRenderInfo& props,
        float dipWidth,
        float dipHeight,
        const DocPropertiesResources& res
    );

    /**
     * @brief Hit-tests action buttons in document properties dialog (Close, Copy, OK).
     * @param pt Mouse point in client coordinates.
     * @param width Window width in physical pixels.
     * @param height Window height in physical pixels.
     * @param dpi Monitor DPI scale.
     * @return Button index hit.
     */
    static int HitTest(POINT pt, UINT width, UINT height, float dpi);
};

// =========================================================================
// 7. DictionaryCard View
// =========================================================================

/// @brief Pre-allocated brush and typography resources for the dictionary lookup card.
struct DictionaryCardResources {
    ID2D1SolidColorBrush* brushPageShadow = nullptr;
    ID2D1SolidColorBrush* brushDictCardBg = nullptr;
    ID2D1SolidColorBrush* brushDictCardBorder = nullptr;
    ID2D1SolidColorBrush* brushDictTagBg = nullptr;
    ID2D1SolidColorBrush* brushDictTagText = nullptr;
    ID2D1SolidColorBrush* brushDictDefText = nullptr;
    ID2D1SolidColorBrush* brushDictHintText = nullptr;
    ID2D1SolidColorBrush* brushHudText = nullptr;
    IDWriteTextFormat* textFormatDictWord = nullptr;
    IDWriteTextFormat* textFormatDictTag = nullptr;
    IDWriteTextFormat* textFormatDictDef = nullptr;
    IDWriteTextFormat* textFormatDictHint = nullptr;
};

/// @brief Renders the floating contextual definition popup card near selected text.
class DictionaryCardView {
public:
    /**
     * @brief Renders the dictionary lookup card with category badge and Arabic translation.
     * @param ctx Active Direct2D device context.
     * @param dwriteFactory DirectWrite factory.
     * @param dictCard Dictionary entry descriptor and anchor rect.
     * @param dipWidth Window client width in DIPs.
     * @param dipHeight Window client height in DIPs.
     * @param topOffset Tab strip height offset.
     * @param res Resource bundle for dictionary card.
     */
    static void Render(
        ID2D1DeviceContext* ctx,
        IDWriteFactory* dwriteFactory,
        const DictionaryCardRenderInfo& dictCard,
        float dipWidth,
        float dipHeight,
        float topOffset,
        const DictionaryCardResources& res
    );
};

// =========================================================================
// 8. PresenterBar View
// =========================================================================

/// @brief Pre-allocated brush and typography resources for presenter floating controls.
struct PresenterBarResources {
    ID2D1SolidColorBrush* brushPageShadow = nullptr;
    ID2D1SolidColorBrush* brushHudBg = nullptr;
    ID2D1SolidColorBrush* brushHudBorder = nullptr;
    ID2D1SolidColorBrush* brushHudText = nullptr;
    ID2D1SolidColorBrush* brushPresenterBtnHover = nullptr;
    ID2D1SolidColorBrush* brushPresenterBtnActive = nullptr;
    ID2D1SolidColorBrush* brushLaserCore = nullptr;
    IDWriteTextFormat* textFormatPresenter = nullptr;
};

/// @brief Renders the bottom floating toolbar for presenter mode (F5) and laser pointer controls (L / C).
class PresenterBarView {
public:
    /**
     * @brief Renders the presenter floating toolbar.
     * @param ctx Active Direct2D device context.
     * @param presenterBar Presenter bar state and laser color descriptor.
     * @param dipWidth Window client width in DIPs.
     * @param dipHeight Window client height in DIPs.
     * @param res Resource bundle for presenter bar.
     */
    static void Render(
        ID2D1DeviceContext* ctx,
        const PresenterBarRenderInfo& presenterBar,
        float dipWidth,
        float dipHeight,
        const PresenterBarResources& res
    );

    /**
     * @brief Hit-tests action buttons in presenter toolbar (prev, next, laser, color, exit).
     * @param pt Mouse point in client coordinates.
     * @param width Window width in physical pixels.
     * @param height Window height in physical pixels.
     * @param dpi Monitor DPI scale.
     * @return Button index hit.
     */
    static int HitTest(POINT pt, UINT width, UINT height, float dpi);
};

// =========================================================================
// 9. TtsBar View (Read Aloud Floating HUD)
// =========================================================================

/// @brief Pre-allocated brush and typography resources for the Read Aloud floating toolbar.
struct TtsBarResources {
    ID2D1SolidColorBrush* brushTtsBarBg = nullptr;
    ID2D1SolidColorBrush* brushTtsBarBorder = nullptr;
    ID2D1SolidColorBrush* brushTtsBarText = nullptr;
    ID2D1SolidColorBrush* brushTtsBarBtnHover = nullptr;
    ID2D1SolidColorBrush* brushTtsBarBtnActive = nullptr;
    IDWriteTextFormat* textFormatTtsBar = nullptr;
    IDWriteTextFormat* textFormatTtsSpeed = nullptr;
};

/// @brief Renders the floating playback toolbar for Read Aloud (Ctrl+R).
class TtsBarView {
public:
    /**
     * @brief Renders the Read Aloud floating playback bar.
     * @param ctx Active Direct2D device context.
     * @param ttsBar Read Aloud descriptor.
     * @param dipWidth Window client width in DIPs.
     * @param topOffset Tab strip height offset.
     * @param res Resource bundle for TTS bar.
     */
    static void Render(
        ID2D1DeviceContext* ctx,
        const TtsBarRenderInfo& ttsBar,
        float dipWidth,
        float topOffset,
        const TtsBarResources& res
    );

    /**
     * @brief Hit-tests action buttons in Read Aloud toolbar (prev, play/pause, next, speed, close).
     * @param pt Mouse point in client coordinates.
     * @param width Window width in physical pixels.
     * @param height Window height in physical pixels.
     * @param dpi Monitor DPI scale.
     * @param topOffset Tab strip offset.
     * @return Button index hit (0=prev, 1=play/pause, 2=next, 3=speed, 4=close, -1=none).
     */
    static int HitTest(POINT pt, UINT width, UINT height, float dpi, float topOffset);
};

// =========================================================================
// 10. RecentFiles Views (Empty-State Dashboard & Ctrl+H Quick Switcher)
// =========================================================================

/// @brief Pre-allocated brush and typography resources for Recent Files Dashboard and Switcher.
struct RecentFilesResources {
    ID2D1SolidColorBrush* brushCardBg = nullptr;
    ID2D1SolidColorBrush* brushBackdrop = nullptr;
    ID2D1SolidColorBrush* brushBorder = nullptr;
    ID2D1SolidColorBrush* brushAccent = nullptr;
    ID2D1SolidColorBrush* brushHoverBg = nullptr;
    ID2D1SolidColorBrush* brushActiveBg = nullptr;
    ID2D1SolidColorBrush* brushText = nullptr;
    ID2D1SolidColorBrush* brushTextDim = nullptr;
    ID2D1SolidColorBrush* brushCloseHover = nullptr;
    IDWriteTextFormat* textFormatTitle = nullptr;
    IDWriteTextFormat* textFormatSub = nullptr;
    IDWriteTextFormat* textFormatItemTitle = nullptr;
    IDWriteTextFormat* textFormatItemSub = nullptr;
    IDWriteTextFormat* textFormatBadge = nullptr;
    IDWriteTextFormat* textFormatBlank = nullptr;
};

/// @brief Renders the recent documents cards on the empty canvas.
class RecentDashboardView {
public:
    /**
     * @brief Renders the recent documents dashboard on the empty canvas.
     * @param ctx Active Direct2D device context.
     * @param dipWidth Window client width in DIPs.
     * @param dipHeight Window client height in DIPs.
     * @param info Recent documents descriptor and hover states.
     * @param errorMessage Optional error message string to display above dashboard.
     * @param res Resource bundle for recent files dashboard rendering.
     */
    static void Render(
        ID2D1DeviceContext* ctx,
        float dipWidth,
        float dipHeight,
        const RecentRenderInfo& info,
        const std::wstring& errorMessage,
        const RecentFilesResources& res
    );
};

/// @brief Renders the floating Ctrl+H modal palette for recent documents.
class RecentSwitcherView {
public:
    /**
     * @brief Renders the floating Ctrl+H quick switcher modal palette.
     * @param ctx Active Direct2D device context.
     * @param dipWidth Window client width in DIPs.
     * @param dipHeight Window client height in DIPs.
     * @param info Recent documents descriptor and switcher selection index.
     * @param res Resource bundle for recent files switcher rendering.
     */
    static void Render(
        ID2D1DeviceContext* ctx,
        float dipWidth,
        float dipHeight,
        const RecentRenderInfo& info,
        const RecentFilesResources& res
    );
};

// =========================================================================
// 11. PasswordOverlay View (Modal Prompt for Encrypted PDFs)
// =========================================================================

/// @brief Pre-allocated brush and typography resources for the password modal overlay.
struct PasswordOverlayResources {
    ID2D1SolidColorBrush* brushBackdrop = nullptr;
    ID2D1SolidColorBrush* brushPageShadow = nullptr;
    ID2D1SolidColorBrush* brushCardBg = nullptr;
    ID2D1SolidColorBrush* brushBorder = nullptr;
    ID2D1SolidColorBrush* brushAccent = nullptr;
    ID2D1SolidColorBrush* brushText = nullptr;
    ID2D1SolidColorBrush* brushInputBox = nullptr;
    ID2D1SolidColorBrush* brushSubText = nullptr;
    ID2D1SolidColorBrush* brushCloseHover = nullptr;
    ID2D1SolidColorBrush* brushPrimaryBtn = nullptr;
    ID2D1SolidColorBrush* brushPrimaryBtnHover = nullptr;
    ID2D1SolidColorBrush* brushSecBtn = nullptr;
    ID2D1SolidColorBrush* brushSecBtnHover = nullptr;
    IDWriteTextFormat* textFormatTitle = nullptr;
    IDWriteTextFormat* textFormatClose = nullptr;
    IDWriteTextFormat* textFormatSub = nullptr;
    IDWriteTextFormat* textFormatInput = nullptr;
    IDWriteTextFormat* textFormatBtn = nullptr;
};

/// @brief Renders the password prompt modal dialog for encrypted PDFs.
class PasswordOverlayView {
public:
    /**
     * @brief Renders the password prompt modal dialog card.
     * @param ctx Active Direct2D device context.
     * @param info Password prompt state descriptor and error feedback.
     * @param dipWidth Window client width in DIPs.
     * @param dipHeight Window client height in DIPs.
     * @param res Resource bundle for password modal rendering.
     */
    static void Render(
        ID2D1DeviceContext* ctx,
        const PasswordOverlayRenderInfo& info,
        float dipWidth,
        float dipHeight,
        const PasswordOverlayResources& res
    );

    /**
     * @brief Hit-tests buttons in password prompt modal (close, toggle show, unlock, cancel).
     * @param pt Mouse point in client coordinates.
     * @param width Window width in physical pixels.
     * @param height Window height in physical pixels.
     * @param dpi Monitor DPI scale.
     * @return Button index hit (0=body/none, 1=close, 2=show/hide, 3=unlock, 4=cancel, -1=outside).
     */
    static int HitTest(POINT pt, UINT width, UINT height, float dpi);
};

// =========================================================================
// 12. OptionsOverlay View (Modal Preferences Dialog - Ctrl+,)
// =========================================================================

/// @brief Pre-allocated brush and typography resources for the Options dialog.
struct OptionsOverlayResources {
    ID2D1SolidColorBrush* brushBackdrop = nullptr;
    ID2D1SolidColorBrush* brushPageShadow = nullptr;
    ID2D1SolidColorBrush* brushCardBg = nullptr;
    ID2D1SolidColorBrush* brushBorder = nullptr;
    ID2D1SolidColorBrush* brushAccent = nullptr;
    ID2D1SolidColorBrush* brushText = nullptr;
    ID2D1SolidColorBrush* brushSubText = nullptr;
    ID2D1SolidColorBrush* brushCloseHover = nullptr;
    ID2D1SolidColorBrush* brushTabHoverBg = nullptr;
    ID2D1SolidColorBrush* brushBtnBg = nullptr;
    ID2D1SolidColorBrush* brushBtnHover = nullptr;
    ID2D1SolidColorBrush* brushBtnActive = nullptr;
    ID2D1SolidColorBrush* brushPrimaryBtn = nullptr;
    ID2D1SolidColorBrush* brushPrimaryBtnHover = nullptr;
    ID2D1SolidColorBrush* brushRowBg = nullptr;
    IDWriteTextFormat* textFormatTitle = nullptr;
    IDWriteTextFormat* textFormatClose = nullptr;
    IDWriteTextFormat* textFormatSub = nullptr;
    IDWriteTextFormat* textFormatLabel = nullptr;
    IDWriteTextFormat* textFormatBtn = nullptr;
};

/// @brief Renders the tabbed Options & Preferences modal dialog (Ctrl+,).
class OptionsOverlayView {
public:
    /**
     * @brief Renders the Options & Preferences modal dialog card.
     * @param ctx Active Direct2D device context.
     * @param info Preferences descriptor and active tab category.
     * @param dipWidth Window client width in DIPs.
     * @param dipHeight Window client height in DIPs.
     * @param res Resource bundle for options overlay rendering.
     */
    static void Render(
        ID2D1DeviceContext* ctx,
        const OptionsOverlayRenderInfo& info,
        float dipWidth,
        float dipHeight,
        const OptionsOverlayResources& res
    );

    /**
     * @brief Hit-tests tabs, toggles, and buttons in Options modal dialog.
     * @param pt Mouse point in client coordinates.
     * @param width Window width in physical pixels.
     * @param height Window height in physical pixels.
     * @param dpi Monitor DPI scale.
     * @param activeCategory 0-based index of active category tab (0..2).
     * @return OptionsHitId hit code or -1 if outside modal.
     */
    static int HitTest(POINT pt, UINT width, UINT height, float dpi, int activeCategory);
};

// =========================================================================
// 13. About Overlay View
// =========================================================================

/// @brief Pre-calculated geometric boundaries and layout metrics for the About modal.
struct AboutOverlayLayout {
    static constexpr float CARD_W = 540.0f;
    static constexpr float CARD_H = 430.0f;

    /**
     * @brief Computes the centered bounding rectangle of the modal card.
     * @param dipWidth Window client width in DIPs.
     * @param dipHeight Window client height in DIPs.
     * @return Bounding rectangle for the dialog card.
     */
    static D2D1_RECT_F GetCardRect(float dipWidth, float dipHeight);

    /**
     * @brief Computes the bounding rectangle of the top-right close button.
     * @param card Bounding rectangle of the dialog card.
     * @return Bounding rectangle for the close button.
     */
    static D2D1_RECT_F GetCloseBtnRect(D2D1_RECT_F card);

    /**
     * @brief Computes the bounding rectangle of the GitHub link button.
     * @param card Bounding rectangle of the dialog card.
     * @return Bounding rectangle for the GitHub button.
     */
    static D2D1_RECT_F GetGithubBtnRect(D2D1_RECT_F card);

    /**
     * @brief Computes the bounding rectangle of the Copy Diagnostics button.
     * @param card Bounding rectangle of the dialog card.
     * @return Bounding rectangle for the Copy Diagnostics button.
     */
    static D2D1_RECT_F GetCopyInfoBtnRect(D2D1_RECT_F card);

    /**
     * @brief Computes the bounding rectangle of the primary OK button.
     * @param card Bounding rectangle of the dialog card.
     * @return Bounding rectangle for the OK button.
     */
    static D2D1_RECT_F GetOkBtnRect(D2D1_RECT_F card);
};

/// @brief Pre-allocated brush and typography resources for the About dialog modal.
struct AboutOverlayResources {
    ID2D1SolidColorBrush* brushBackdrop = nullptr;        ///< Modal backdrop darkening brush
    ID2D1SolidColorBrush* brushShadow = nullptr;          ///< Card drop shadow brush
    ID2D1SolidColorBrush* brushCardBg = nullptr;          ///< Opaque card background brush
    ID2D1SolidColorBrush* brushBorder = nullptr;          ///< Dialog card and container border brush
    ID2D1SolidColorBrush* brushText = nullptr;            ///< Primary high-contrast text brush
    ID2D1SolidColorBrush* brushSubText = nullptr;         ///< Muted secondary text brush
    ID2D1SolidColorBrush* brushAccent = nullptr;          ///< Section and link accent brush
    ID2D1SolidColorBrush* brushSuccess = nullptr;         ///< Version badge success fill brush
    ID2D1SolidColorBrush* brushContainerBg = nullptr;     ///< Dark container panel background brush
    ID2D1SolidColorBrush* brushBtnBg = nullptr;           ///< Secondary button background brush
    ID2D1SolidColorBrush* brushBtnHover = nullptr;        ///< Secondary button hover background brush
    ID2D1SolidColorBrush* brushPrimaryBtn = nullptr;      ///< Primary action button background brush
    ID2D1SolidColorBrush* brushPrimaryBtnHover = nullptr; ///< Primary action button hover background brush
    ID2D1SolidColorBrush* brushCloseHover = nullptr;      ///< Close button hover background brush

    IDWriteTextFormat* textFormatTitle = nullptr;         ///< Large bold dialog title format (leading)
    IDWriteTextFormat* textFormatSubtitle = nullptr;      ///< Subtitle tagline format (leading)
    IDWriteTextFormat* textFormatSection = nullptr;       ///< Section header text format (leading)
    IDWriteTextFormat* textFormatLabel = nullptr;         ///< Specification label text format (trailing)
    IDWriteTextFormat* textFormatValue = nullptr;         ///< Specification value text format (leading)
    IDWriteTextFormat* textFormatBtn = nullptr;           ///< Action button and badge text format (center)
    IDWriteTextFormat* textFormatClose = nullptr;         ///< Close [×] button text format (center)
    IDWriteTextFormat* textFormatFooter = nullptr;        ///< Centered copyright footer text format (center)
};

/// @brief Renders the hardware-accelerated About LightPDF modal dialog.
class AboutOverlayView {
public:
    /**
     * @brief Renders the About dialog card and interactive controls.
     * @param ctx Active Direct2D device context.
     * @param info Runtime render descriptor.
     * @param dipWidth Window client width in DIPs.
     * @param dipHeight Window client height in DIPs.
     * @param res Resource bundle for modal chrome, typography, and brushes.
     */
    static void Render(
        ID2D1DeviceContext* ctx,
        const AboutOverlayRenderInfo& info,
        float dipWidth,
        float dipHeight,
        const AboutOverlayResources& res
    );

    /**
     * @brief Hit-tests buttons and background within the About modal dialog.
     * @param pt Mouse point in client pixel coordinates.
     * @param width Window width in physical pixels.
     * @param height Window height in physical pixels.
     * @param dpi Monitor DPI scale.
     * @return Hit-test identifier (AboutHitId).
     */
    static int HitTest(POINT pt, UINT width, UINT height, float dpi);
};

// =========================================================================
// 14. Print Preview Overlay View
// =========================================================================

/// @brief Pre-allocated brush, effect, and typography resources for the Print Preview modal.
struct PrintPreviewResources {
    ID2D1SolidColorBrush* brushBackdrop = nullptr;        ///< Modal backdrop scrim brush
    ID2D1SolidColorBrush* brushShadow = nullptr;          ///< Card and paper drop shadow brush
    ID2D1SolidColorBrush* brushCardBg = nullptr;          ///< Opaque card fill brush
    ID2D1SolidColorBrush* brushBorder = nullptr;          ///< Divider and control border brush
    ID2D1SolidColorBrush* brushText = nullptr;            ///< Primary text brush
    ID2D1SolidColorBrush* brushSubText = nullptr;         ///< Muted secondary text brush
    ID2D1SolidColorBrush* brushAccent = nullptr;          ///< Focused input and active pill accent brush
    ID2D1SolidColorBrush* brushPrimaryBtn = nullptr;      ///< Primary Print button brush
    ID2D1SolidColorBrush* brushPrimaryBtnHover = nullptr; ///< Primary Print button hover brush
    ID2D1SolidColorBrush* brushBtnBg = nullptr;           ///< Secondary button / pill fill brush
    ID2D1SolidColorBrush* brushBtnHover = nullptr;        ///< Secondary button / pill hover fill brush
    ID2D1SolidColorBrush* brushActivePill = nullptr;      ///< Active segmented pill fill brush
    ID2D1SolidColorBrush* brushInputBg = nullptr;         ///< Text input fill brush
    ID2D1SolidColorBrush* brushDanger = nullptr;          ///< Validation error and close hover brush
    ID2D1SolidColorBrush* brushPaper = nullptr;           ///< White simulated paper sheet brush
    ID2D1Effect* colorMatrixEffect = nullptr;             ///< Optional D2D color matrix effect for grayscale preview

    IDWriteTextFormat* textFormatTitle = nullptr;         ///< Dialog title format (leading)
    IDWriteTextFormat* textFormatSubtitle = nullptr;      ///< Filename subtitle format (leading)
    IDWriteTextFormat* textFormatSection = nullptr;       ///< Uppercase sidebar label format
    IDWriteTextFormat* textFormatBtn = nullptr;           ///< Centered button and pill text format
    IDWriteTextFormat* textFormatInput = nullptr;         ///< Leading input / dropdown text format
    IDWriteTextFormat* textFormatClose = nullptr;         ///< Close [×] symbol format
    IDWriteTextFormat* textFormatFooter = nullptr;        ///< Centered preview summary footer format
};

/// @brief Renders and hit-tests the interactive split-pane Direct2D Print Preview dialog.
class PrintPreviewView {
public:
    /**
     * @brief Renders the Print Preview modal card, live virtual paper sheet, and sidebar controls.
     * @param ctx Active Direct2D device context (must be inside BeginDraw/EndDraw).
     * @param state Current Print Preview state snapshot.
     * @param previewBitmap Pre-rasterized bitmap for the previewed page (may be null).
     * @param previewIntrinsicSize Unrotated page size in PDF points / DIPs.
     * @param previewRotationTurns Clockwise quarter-turn viewer rotation (0..3).
     * @param dipWidth Window client width in DIPs.
     * @param dipHeight Window client height in DIPs.
     * @param res Pre-allocated rendering resources.
     * @param outHitBoxes Populated in z-order (front-most dropdown items appended last).
     * @param outCardRect Receives the modal card bounding rectangle in DIPs.
     * @param outDropdownRect Receives the active dropdown popup rectangle in DIPs (empty when closed).
     * @param outPreviewAreaRect Receives the left preview pane rectangle in DIPs (for wheel paging).
     */
    static void Render(
        ID2D1DeviceContext* ctx,
        const PrintPreviewState& state,
        ID2D1Bitmap1* previewBitmap,
        D2D1_SIZE_F previewIntrinsicSize,
        uint8_t previewRotationTurns,
        float dipWidth,
        float dipHeight,
        const PrintPreviewResources& res,
        std::vector<PrintPreviewHitBox>& outHitBoxes,
        D2D1_RECT_F& outCardRect,
        D2D1_RECT_F& outDropdownRect,
        D2D1_RECT_F& outPreviewAreaRect
    );

    /**
     * @brief Hit-tests client pixel coordinates against recorded Print Preview hit boxes in reverse z-order.
     * @param pt Mouse point in client physical pixels.
     * @param dpi Monitor DPI scale.
     * @param hitBoxes Recorded hit boxes produced by the most recent Render call.
     * @param cardRect Modal card rectangle in DIPs.
     * @param outDropdownIdx Receives the hovered/clicked dropdown item index (or -1).
     * @return Matching PrintPreviewUiId control identifier.
     */
    static PrintPreviewUiId HitTest(
        POINT pt,
        float dpi,
        const std::vector<PrintPreviewHitBox>& hitBoxes,
        D2D1_RECT_F cardRect,
        int& outDropdownIdx
    );
};

// =========================================================================
// 15. Bookmark Pane Overlay View
// =========================================================================

/// @brief Pre-allocated brush and typography resources for rendering the unified Navigation overlay drawer.
struct BookmarkPaneResources {
    ID2D1SolidColorBrush* brushBg = nullptr;              ///< Solid dark drawer background brush
    ID2D1SolidColorBrush* brushShadow = nullptr;          ///< Right-edge drop shadow brush
    ID2D1SolidColorBrush* brushBorder = nullptr;          ///< Drawer divider and edge border brush
    ID2D1SolidColorBrush* brushAccent = nullptr;          ///< Active row indicator bar and active thumbnail border
    ID2D1SolidColorBrush* brushHoverBg = nullptr;         ///< Hovered row/tab background brush
    ID2D1SolidColorBrush* brushActiveBg = nullptr;        ///< Active page row background brush
    ID2D1SolidColorBrush* brushText = nullptr;            ///< Primary row and title text brush
    ID2D1SolidColorBrush* brushTextDim = nullptr;         ///< Secondary/muted text and page badge brush
    ID2D1SolidColorBrush* brushCloseHover = nullptr;      ///< Close/delete button hover fill brush
    ID2D1SolidColorBrush* brushScrollThumb = nullptr;     ///< Inner vertical scrollbar thumb brush
    ID2D1SolidColorBrush* brushPrimaryBtn = nullptr;      ///< Primary action button fill ("+ Bookmark Page N")
    ID2D1SolidColorBrush* brushPrimaryBtnHover = nullptr; ///< Primary action button hover fill
    ID2D1SolidColorBrush* brushPaper = nullptr;           ///< Theme-matched thumbnail paper placeholder fill
    ID2D1SolidColorBrush* brushTabPillActive = nullptr;   ///< Active segmented tab pill fill
    ID2D1Effect* colorMatrixEffect = nullptr;             ///< Optional D2D color matrix effect for Night/Sepia thumbnails
    PageTheme pageTheme = PageTheme::Original;            ///< Active page color theme filter

    IDWriteTextFormat* textFormatTitle = nullptr;         ///< Drawer header title format
    IDWriteTextFormat* textFormatItem = nullptr;          ///< Row title text format
    IDWriteTextFormat* textFormatPageNum = nullptr;       ///< Right-aligned page number / badge format
    IDWriteTextFormat* textFormatClose = nullptr;         ///< Header close [×] glyph format
    IDWriteTextFormat* textFormatEmpty = nullptr;         ///< Centered empty/encrypted state message format
    IDWriteTextFormat* textFormatTabPill = nullptr;       ///< Centered tab pill and button label format
};

/// @brief Renders the non-modal left Bookmarks (PDF Outline) overlay drawer.
class BookmarkPaneView {
public:
    /**
     * @brief Renders the virtualized Bookmarks overlay drawer along the left edge of the window.
     * @param ctx Active Direct2D device context (must be inside BeginDraw/EndDraw).
     * @param dwriteFactory DirectWrite factory for creating ellipsis-trimmed row text layouts.
     * @param info Immutable render descriptor built by BookmarkController.
     * @param dipWidth Window client width in DIPs.
     * @param dipHeight Window client height in DIPs.
     * @param res Pre-allocated brushes and typography resources.
     */
    static void Render(
        ID2D1DeviceContext* ctx,
        IDWriteFactory* dwriteFactory,
        const BookmarkPaneRenderInfo& info,
        float dipWidth,
        float dipHeight,
        const BookmarkPaneResources& res
    );
};

} // namespace UIViews
