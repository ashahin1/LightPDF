/**
 * @file bookmark_controller.hpp
 * @brief Unified non-modal Navigation Drawer (Thumbnails | Bookmarks | Saved) state, persistence, layout, and hit-testing.
 */

#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <d2d1_1.h>
#include <winrt/Windows.Data.Pdf.h>
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>
#include "pdf_parser.hpp"
#include "common_utils.hpp"

/// @brief Origin classification for bookmark entries.
enum class BookmarkSource : uint8_t {
    PdfOutline = 0, ///< Embedded read-only PDF /Outlines tree entry
    UserSaved = 1   ///< User-created persistent personal bookmark (HKCU registry)
};

/// @brief Active tab selector inside the unified left Navigation overlay drawer.
enum class BookmarkPaneTab : uint8_t {
    Thumbnails = 0, ///< Page thumbnail visual strip
    Contents = 1,   ///< Embedded PDF Table of Contents (/Outlines)
    Saved = 2       ///< Personal user-saved bookmarks (HKCU persisted)
};

/// @brief Unified display and navigation descriptor for a bookmark row in the overlay drawer.
struct BookmarkEntry {
    std::wstring title;                                 ///< Display title text
    uint32_t targetPage = 0;                            ///< 0-based destination page index
    float targetTopDip = -1.0f;                         ///< Top-down offset on target page in DIPs (-1 = top of page)
    int depth = 0;                                      ///< 0-based hierarchical nesting depth
    int parentIndex = -1;                               ///< Index of parent entry in owning vector (-1 for root level)
    bool hasChildren = false;                           ///< True if entry owns nested child entries
    bool expanded = true;                               ///< Current disclosure expansion state
    bool hasValidTarget = false;                        ///< True if entry navigates to a valid page destination
    BookmarkSource source = BookmarkSource::PdfOutline; ///< Origin source tag
    uint64_t id = 0;                                    ///< Stable ID (0 for PDF outlines; monotonic ID for saved bookmarks)

    /**
     * @brief Converts a parser-extracted PdfOutlineItem into a unified BookmarkEntry.
     * @param item Source PDF outline node.
     * @return Converted BookmarkEntry tagged as BookmarkSource::PdfOutline.
     */
    static BookmarkEntry FromOutlineItem(const PdfOutlineItem& item) {
        BookmarkEntry entry;
        entry.title = item.title;
        entry.targetPage = item.targetPage;
        entry.targetTopDip = item.targetTopDip;
        entry.depth = item.depth;
        entry.parentIndex = item.parentIndex;
        entry.hasChildren = item.hasChildren;
        entry.expanded = item.expanded;
        entry.hasValidTarget = item.hasValidTarget;
        entry.source = BookmarkSource::PdfOutline;
        entry.id = 0;
        return entry;
    }
};

/// @brief Lightweight geometry and rotation descriptor for a visible page thumbnail slot.
struct ThumbnailSlotDescriptor {
    uint32_t pageIndex = 0;         ///< 0-based PDF page index
    D2D1_SIZE_F intrinsicSize = {}; ///< Unrotated page dimensions in DIPs
    uint8_t rotationTurns = 0;      ///< Clockwise quarter-turn viewer rotation (0..3)
    ID2D1Bitmap1* pBitmap = nullptr;///< Optional cached GPU bitmap (populated by D2DRenderer)
};

/// @brief Hit-test region identifiers returned by BookmarkController::HitTest.
enum BookmarkHitId {
    BM_HIT_OUTSIDE = -1,        ///< Point lies outside the navigation drawer
    BM_HIT_PANEL = 0,           ///< Point lies on drawer chrome or empty body area
    BM_HIT_CLOSE_BTN = 1,       ///< Top-right close [×] button
    BM_HIT_ROW = 2,             ///< Bookmark or Saved row body
    BM_HIT_CHEVRON = 3,         ///< Disclosure chevron glyph for a parent outline row
    BM_HIT_SCROLLBAR = 4,       ///< Inner vertical scrollbar track/thumb strip
    BM_HIT_TAB_THUMBNAILS = 5,  ///< Header tab pill: Thumbnails
    BM_HIT_TAB_CONTENTS = 6,    ///< Header tab pill: Bookmarks (PDF Outline)
    BM_HIT_TAB_SAVED = 7,       ///< Header tab pill: Saved personal bookmarks
    BM_HIT_ADD_SAVED_BTN = 8,   ///< "+ Bookmark Page N" action button inside Saved tab
    BM_HIT_DELETE_SAVED_BTN = 9,///< Per-row delete [×] button inside Saved tab
    BM_HIT_THUMB_ITEM = 10      ///< Individual page thumbnail cell inside Thumbnails tab
};

/// @brief Layout geometry calculator for the unified non-modal left Navigation overlay drawer.
struct BookmarkPaneLayout {
    static constexpr float DEFAULT_WIDTH = 300.0f;      ///< Default drawer width in DIPs
    static constexpr float HEADER_HEIGHT = 40.0f;       ///< Header strip height in DIPs
    static constexpr float TAB_BAR_HEIGHT = 32.0f;      ///< Segmented 3-tab bar height in DIPs
    static constexpr float SAVED_ACTION_HEIGHT = 38.0f; ///< Action strip height inside Saved tab in DIPs
    static constexpr float ROW_HEIGHT = 28.0f;          ///< Fixed virtualized row height for Bookmarks/Saved
    static constexpr float THUMB_CELL_HEIGHT = 208.0f;  ///< Fixed cell height for each thumbnail slot
    static constexpr float THUMB_LABEL_HEIGHT = 24.0f;  ///< Bottom page label height inside thumbnail cell
    static constexpr float SCROLLBAR_WIDTH = 6.0f;      ///< Inner vertical scrollbar width in DIPs
    static constexpr int MAX_VISUAL_INDENT = 6;         ///< Maximum visual nesting indentation levels

    /**
     * @brief Computes the bounding rectangle of the left Navigation overlay drawer in DIPs.
     * @param dipWidth Window client width in DIPs.
     * @param dipHeight Window client height in DIPs.
     * @param topOffset Top clearance in DIPs (e.g. tab strip height when multiple tabs are open).
     * @return Drawer bounding rectangle in DIPs.
     */
    static inline D2D1_RECT_F GetDrawerRect(float dipWidth, float dipHeight, float topOffset) {
        float w = (std::min)(DEFAULT_WIDTH, (std::max)(180.0f, dipWidth - 40.0f));
        float top = (std::max)(0.0f, topOffset);
        float bottom = (std::max)(top, dipHeight);
        return D2D1::RectF(0.0f, top, w, bottom);
    }

    /**
     * @brief Computes the header bar rectangle inside the drawer.
     * @param drawer Drawer bounding rectangle in DIPs.
     * @return Header bar rectangle in DIPs.
     */
    static inline D2D1_RECT_F GetHeaderRect(const D2D1_RECT_F& drawer) {
        return D2D1::RectF(drawer.left, drawer.top, drawer.right, drawer.top + HEADER_HEIGHT);
    }

    /**
     * @brief Computes the top-right close [×] button rectangle inside the drawer header.
     * @param drawer Drawer bounding rectangle in DIPs.
     * @return Close button rectangle in DIPs.
     */
    static inline D2D1_RECT_F GetCloseBtnRect(const D2D1_RECT_F& drawer) {
        return D2D1::RectF(drawer.right - 34.0f, drawer.top + 8.0f, drawer.right - 10.0f, drawer.top + 32.0f);
    }

    /**
     * @brief Computes the segmented 3-tab strip rectangle immediately below the drawer header.
     * @param drawer Drawer bounding rectangle in DIPs.
     * @return Tab bar bounding rectangle in DIPs.
     */
    static inline D2D1_RECT_F GetTabBarRect(const D2D1_RECT_F& drawer) {
        float top = drawer.top + HEADER_HEIGHT;
        return D2D1::RectF(drawer.left, top, drawer.right - 1.0f, top + TAB_BAR_HEIGHT);
    }

    /**
     * @brief Computes the rectangle of one of the 3 tab pills (0=Thumbnails, 1=Bookmarks, 2=Saved).
     * @param drawer Drawer bounding rectangle in DIPs.
     * @param tabIndex 0-based tab index.
     * @return Pill tab rectangle in DIPs.
     */
    static inline D2D1_RECT_F GetTabRect(const D2D1_RECT_F& drawer, int tabIndex) {
        D2D1_RECT_F bar = GetTabBarRect(drawer);
        float padX = 8.0f;
        float gap = 4.0f;
        float usableW = (std::max)(60.0f, (bar.right - bar.left) - padX * 2.0f - gap * 2.0f);
        float tabW = usableW / 3.0f;
        int clamped = (std::max)(0, (std::min)(tabIndex, 2));
        float left = bar.left + padX + static_cast<float>(clamped) * (tabW + gap);
        return D2D1::RectF(left, bar.top + 4.0f, left + tabW, bar.bottom - 4.0f);
    }

    /**
     * @brief Computes the "+ Bookmark Page N" action button rectangle inside the Saved tab.
     * @param drawer Drawer bounding rectangle in DIPs.
     * @return Button bounding rectangle in DIPs.
     */
    static inline D2D1_RECT_F GetAddSavedBtnRect(const D2D1_RECT_F& drawer) {
        float top = drawer.top + HEADER_HEIGHT + TAB_BAR_HEIGHT + 1.0f;
        return D2D1::RectF(drawer.left + 10.0f, top + 6.0f, drawer.right - 11.0f, top + SAVED_ACTION_HEIGHT - 6.0f);
    }

    /**
     * @brief Computes the scrollable list viewport rectangle inside the drawer.
     * @param drawer Drawer bounding rectangle in DIPs.
     * @param showTabSwitcher True when the 3-tab switcher bar is visible.
     * @param hasSavedActionBar True when the Saved tab action strip is visible.
     * @return Scrollable list viewport rectangle in DIPs.
     */
    static inline D2D1_RECT_F GetListRect(
        const D2D1_RECT_F& drawer,
        bool showTabSwitcher = true,
        bool hasSavedActionBar = false
    ) {
        float top = drawer.top + HEADER_HEIGHT
            + (showTabSwitcher ? TAB_BAR_HEIGHT : 0.0f)
            + (hasSavedActionBar ? SAVED_ACTION_HEIGHT : 0.0f)
            + 1.0f;
        return D2D1::RectF(drawer.left, (std::min)(top, drawer.bottom), drawer.right - 1.0f, drawer.bottom);
    }

    /**
     * @brief Computes the rectangle of a single visible bookmark row given current vertical scroll offset.
     * @param listRect List viewport rectangle in DIPs.
     * @param visibleRowIdx 0-based index in the visible-rows projection.
     * @param scrollY Current vertical scroll offset in DIPs.
     * @return Row rectangle in DIPs.
     */
    static inline D2D1_RECT_F GetRowRect(const D2D1_RECT_F& listRect, size_t visibleRowIdx, float scrollY) {
        float y = listRect.top + static_cast<float>(visibleRowIdx) * ROW_HEIGHT - scrollY;
        return D2D1::RectF(listRect.left, y, listRect.right, y + ROW_HEIGHT);
    }

    /**
     * @brief Computes the disclosure chevron hit/draw rectangle for a bookmark row.
     * @param rowRect Row bounding rectangle in DIPs.
     * @param depth 0-based nesting depth of the entry.
     * @return Chevron rectangle in DIPs.
     */
    static inline D2D1_RECT_F GetChevronRect(const D2D1_RECT_F& rowRect, int depth) {
        int clampedDepth = (std::max)(0, (std::min)(depth, MAX_VISUAL_INDENT));
        float x = rowRect.left + 8.0f + static_cast<float>(clampedDepth) * 14.0f;
        return D2D1::RectF(x, rowRect.top, x + 20.0f, rowRect.bottom);
    }

    /**
     * @brief Computes the per-row delete [×] button rectangle for a Saved bookmark row.
     * @param rowRect Row bounding rectangle in DIPs.
     * @param hasScrollbar True when the inner vertical scrollbar is visible.
     * @return Delete button rectangle in DIPs.
     */
    static inline D2D1_RECT_F GetDeleteBtnRect(const D2D1_RECT_F& rowRect, bool hasScrollbar) {
        float rightPad = hasScrollbar ? (SCROLLBAR_WIDTH + 6.0f) : 6.0f;
        float right = rowRect.right - rightPad;
        float cy = (rowRect.top + rowRect.bottom) * 0.5f;
        return D2D1::RectF(right - 22.0f, cy - 11.0f, right, cy + 11.0f);
    }

    /**
     * @brief Computes the cell rectangle for a page thumbnail given current vertical scroll offset.
     * @param listRect List viewport rectangle in DIPs.
     * @param pageIndex 0-based PDF page index.
     * @param scrollY Current vertical scroll offset in DIPs.
     * @return Thumbnail cell bounding rectangle in DIPs.
     */
    static inline D2D1_RECT_F GetThumbCellRect(const D2D1_RECT_F& listRect, uint32_t pageIndex, float scrollY) {
        float y = listRect.top + static_cast<float>(pageIndex) * THUMB_CELL_HEIGHT - scrollY;
        return D2D1::RectF(listRect.left, y, listRect.right, y + THUMB_CELL_HEIGHT);
    }

    /**
     * @brief Computes the centered, aspect-ratio-preserving paper preview rectangle inside a thumbnail cell.
     * @param cellRect Enclosing thumbnail cell rectangle in DIPs.
     * @param effectivePageSize Rotated displayed page dimensions in DIPs.
     * @return Paper preview rectangle in DIPs.
     */
    static inline D2D1_RECT_F GetThumbPaperRect(const D2D1_RECT_F& cellRect, D2D1_SIZE_F effectivePageSize) {
        float cellW = (std::max)(40.0f, cellRect.right - cellRect.left);
        float maxW = (std::max)(40.0f, cellW - 56.0f);
        float maxH = (std::max)(40.0f, THUMB_CELL_HEIGHT - THUMB_LABEL_HEIGHT - 16.0f);
        float pw = (effectivePageSize.width > 1.0f) ? effectivePageSize.width : 612.0f;
        float ph = (effectivePageSize.height > 1.0f) ? effectivePageSize.height : 792.0f;
        float scale = (std::min)(maxW / pw, maxH / ph);
        float drawW = (std::max)(16.0f, pw * scale);
        float drawH = (std::max)(16.0f, ph * scale);
        float left = cellRect.left + (cellW - drawW) * 0.5f;
        float top = cellRect.top + 8.0f + (maxH - drawH) * 0.5f;
        return D2D1::RectF(left, top, left + drawW, top + drawH);
    }
};

/// @brief Immutable render descriptor consumed by UIViews::BookmarkPaneView::Render.
struct BookmarkPaneRenderInfo {
    bool visible = false;                                       ///< Whether the drawer is open
    float topOffset = 0.0f;                                     ///< Top clearance in DIPs
    bool showTabSwitcher = true;                                ///< Show 3-tab bar (Thumbnails | Bookmarks | Saved)
    BookmarkPaneTab activeTab = BookmarkPaneTab::Contents;      ///< Active drawer tab
    bool isEncryptedUnavailable = false;                        ///< True if PDF is encrypted and outlines cannot be read
    const std::vector<BookmarkEntry>* pItems = nullptr;         ///< Pointer to active outline or saved list
    const std::vector<size_t>* pVisibleIndices = nullptr;       ///< Visible indices for Contents tab after collapse filtering
    float scrollY = 0.0f;                                       ///< Active tab vertical scroll offset in DIPs
    int hoveredVisibleRow = -1;                                 ///< Hovered row or thumbnail page index (-1 if none)
    bool hoveredChevron = false;                                ///< True if hovering a parent outline row chevron
    bool hoveredClose = false;                                  ///< True if hovering header close [×] button
    int hoveredTab = -1;                                        ///< Hovered tab pill index (0..2, or -1)
    bool hoveredAddSaved = false;                               ///< True if hovering "+ Bookmark Page N" button
    bool hoveredDeleteSaved = false;                            ///< True if hovering a Saved row delete [×] button
    int activeItemIndex = -1;                                   ///< Index in *pItems matching current page (-1 if none)
    uint32_t currentPage = 0;                                   ///< Active document 0-based page index
    uint32_t totalPages = 0;                                    ///< Active document total page count
    uintptr_t docIdentity = 0;                                  ///< Unique pointer identity for thumbnail cache keying
    std::vector<ThumbnailSlotDescriptor> visibleThumbs;         ///< Visible thumbnail slots for the Thumbnails tab
    uint32_t pendingThumbPageIndex = UINT32_MAX;                ///< Single visible page index to rasterize this frame
    winrt::Windows::Data::Pdf::PdfPage pendingThumbPage{ nullptr }; ///< WinRT page handle for pending thumbnail
    bool pendingThumbHasType3 = false;                          ///< True if pending thumbnail page contains Type 3 fonts
    D2D1_SIZE_F pendingThumbIntrinsicSize = {};                 ///< Unrotated page dimensions of pending thumbnail
};

/**
 * @class BookmarkController
 * @brief Manages unified Navigation drawer visibility, tabs, scroll offsets, outline projection, thumbnail ranges, and saved bookmark persistence.
 */
class BookmarkController {
public:
    static constexpr size_t MAX_SAVED_BOOKMARKS = 64; ///< Maximum persisted personal bookmarks per document

    /**
     * @brief Constructs a BookmarkController with a configurable HKCU registry root path.
     * @param regRootKey Registry subkey under HKCU storing per-document saved bookmarks.
     */
    explicit BookmarkController(const std::wstring& regRootKey = L"Software\\LightPDF\\Bookmarks");

    /// @brief Returns true if the Navigation overlay drawer is currently open.
    bool IsOpen() const { return m_isOpen; }

    /// @brief Opens the Navigation overlay drawer on its current active tab.
    void Open() { m_isOpen = true; }

    /**
     * @brief Opens the Navigation overlay drawer directly to the specified tab.
     * @param tab Target BookmarkPaneTab to display.
     */
    void OpenToTab(BookmarkPaneTab tab) {
        m_isOpen = true;
        m_activeTab = tab;
        ClearHover();
    }

    /// @brief Closes the Navigation overlay drawer and clears hover state.
    void Close() {
        m_isOpen = false;
        ClearHover();
    }

    /// @brief Toggles drawer open/closed state on its current active tab.
    void Toggle() {
        if (m_isOpen) Close();
        else Open();
    }

    /**
     * @brief Toggles the drawer for a specific tab: closes if already open on that tab, otherwise opens/switches to it.
     * @param tab Target BookmarkPaneTab.
     */
    void ToggleTab(BookmarkPaneTab tab) {
        if (m_isOpen && m_activeTab == tab) {
            Close();
        } else {
            OpenToTab(tab);
        }
    }

    /// @brief Returns the currently active drawer tab.
    BookmarkPaneTab GetActiveTab() const { return m_activeTab; }

    /**
     * @brief Switches the active drawer tab without changing open/closed state.
     * @param tab Target BookmarkPaneTab value.
     */
    void SetActiveTab(BookmarkPaneTab tab) {
        if (m_activeTab != tab) {
            m_activeTab = tab;
            ClearHover();
        }
    }

    /**
     * @brief Recomputes the flattened list of visible outline row indices honoring parent expand/collapse flags.
     * @param items Owning vector of PDF outline entries for the active document.
     */
    void RebuildVisibleRows(const std::vector<BookmarkEntry>& items);

    /**
     * @brief Toggles the expanded state of a parent outline entry, rebuilds visible rows, and clamps scroll.
     * @param itemIndex Index into items.
     * @param items Owning vector of outline entries (mutated in place).
     * @param dipHeight Window client height in DIPs.
     * @param topOffset Top clearance in DIPs.
     * @return true if the item was toggled, false if out of bounds or has no children.
     */
    bool ToggleExpand(size_t itemIndex, std::vector<BookmarkEntry>& items, float dipHeight, float topOffset);

    /**
     * @brief Scrolls the active tab list vertically and clamps within content bounds.
     * @param deltaY Scroll delta in DIPs (positive scrolls down).
     * @param dipHeight Window client height in DIPs.
     * @param topOffset Top clearance in DIPs.
     * @param totalPages Total document page count (used on Thumbnails tab).
     * @param savedCount Number of saved bookmarks (used on Saved tab).
     */
    void Scroll(float deltaY, float dipHeight, float topOffset, uint32_t totalPages = 0, size_t savedCount = 0);

    /**
     * @brief Clamps the active tab vertical scroll offset to [0, maxScroll].
     * @param dipHeight Window client height in DIPs.
     * @param topOffset Top clearance in DIPs.
     * @param totalPages Total document page count (used on Thumbnails tab).
     * @param savedCount Number of saved bookmarks (used on Saved tab).
     */
    void ClampScroll(float dipHeight, float topOffset, uint32_t totalPages = 0, size_t savedCount = 0);

    /// @brief Resets vertical scroll position of the active tab to the top.
    void ResetScroll() { m_scrollY[static_cast<size_t>(m_activeTab)] = 0.0f; }

    /// @brief Resets vertical scroll positions across all 3 drawer tabs.
    void ResetAllScrolls() {
        m_scrollY[0] = 0.0f;
        m_scrollY[1] = 0.0f;
        m_scrollY[2] = 0.0f;
    }

    /// @brief Returns current vertical scroll offset in DIPs for the active tab.
    float GetScrollY() const { return m_scrollY[static_cast<size_t>(m_activeTab)]; }

    /// @brief Returns current vertical scroll offset in DIPs for a specific tab.
    float GetScrollYForTab(BookmarkPaneTab tab) const { return m_scrollY[static_cast<size_t>(tab)]; }

    /// @brief Returns the current filtered visible-row index list for the Contents tab.
    const std::vector<size_t>& GetVisibleIndices() const { return m_visibleIndices; }

    /**
     * @brief Adjusts the Thumbnails tab scroll offset so the specified page cell is visible in the viewport.
     * @param pageIndex 0-based page index to reveal.
     * @param totalPages Total document page count.
     * @param dipHeight Window client height in DIPs.
     * @param topOffset Top clearance in DIPs.
     */
    void EnsurePageVisibleInThumbnails(uint32_t pageIndex, uint32_t totalPages, float dipHeight, float topOffset);

    /**
     * @brief Computes the half-open range [outFirst, outLast) of thumbnail page indices intersecting the viewport.
     * @param totalPages Total document page count.
     * @param dipHeight Window client height in DIPs.
     * @param topOffset Top clearance in DIPs.
     * @param outFirst Receives first visible 0-based page index.
     * @param outLast Receives one-past-last visible 0-based page index.
     */
    void GetVisibleThumbnailRange(
        uint32_t totalPages,
        float dipHeight,
        float topOffset,
        uint32_t& outFirst,
        uint32_t& outLast
    ) const;

    /// @brief Returns true if any drawer hover flag is currently set.
    bool HasHover() const {
        return m_hoveredVisibleRow >= 0 || m_hoveredChevron || m_hoveredClose ||
               m_hoveredTab >= 0 || m_hoveredAddSaved || m_hoveredDeleteSaved;
    }

    /// @brief Returns currently hovered visible row or thumbnail index (-1 if none).
    int GetHoveredVisibleRow() const { return m_hoveredVisibleRow; }

    /// @brief Returns true if hovering a disclosure chevron.
    bool IsChevronHovered() const { return m_hoveredChevron; }

    /// @brief Returns true if hovering the header close button.
    bool IsCloseHovered() const { return m_hoveredClose; }

    /// @brief Returns hovered header tab pill index (0..2, or -1).
    int GetHoveredTab() const { return m_hoveredTab; }

    /// @brief Returns true if hovering the "+ Bookmark Page N" button.
    bool IsAddSavedHovered() const { return m_hoveredAddSaved; }

    /// @brief Returns true if hovering a Saved row delete button.
    bool IsDeleteSavedHovered() const { return m_hoveredDeleteSaved; }

    /**
     * @brief Updates hover tracking state and returns whether anything changed.
     * @param visibleRow Hovered visible row or thumbnail page index (-1 if none).
     * @param isChevron True when hovering the row's chevron rect.
     * @param isClose True when hovering the close [×] button.
     * @param hoveredTab Hovered tab index (0..2, or -1).
     * @param hoveredAddSaved True when hovering the "+ Bookmark Page N" button.
     * @param hoveredDeleteSaved True when hovering a Saved row delete [×] button.
     * @return true if hover state changed compared to previous values.
     */
    bool SetHover(
        int visibleRow,
        bool isChevron,
        bool isClose,
        int hoveredTab = -1,
        bool hoveredAddSaved = false,
        bool hoveredDeleteSaved = false
    );

    /// @brief Clears all hover tracking flags.
    void ClearHover();

    /**
     * @brief Finds the deepest/last bookmark entry whose target page is <= currentPage.
     * @param items Owning bookmark entry vector.
     * @param currentPage Current 0-based active page index.
     * @return Index into items, or -1 if no matching entry exists.
     */
    static int FindActiveBookmarkIndex(const std::vector<BookmarkEntry>& items, uint32_t currentPage);

    /**
     * @brief Converts a vector of PdfOutlineItem nodes into BookmarkEntry records.
     * @param outlines Parser-extracted PDF outline nodes.
     * @return Converted BookmarkEntry vector.
     */
    static std::vector<BookmarkEntry> ConvertOutlines(const std::vector<PdfOutlineItem>& outlines);

    /**
     * @brief Computes a stable 16-hex-digit FNV-1a registry subkey name for a normalized file path.
     * @param filePath Document path to hash.
     * @return Registry subkey name (e.g. L"Doc_0123456789ABCDEF").
     */
    static std::wstring ComputeDocKeyName(const std::wstring& filePath);

    /**
     * @brief Loads persisted personal bookmarks for the given document path from HKCU.
     * @param filePath Canonical path to the PDF document.
     * @return Loaded BookmarkEntry list tagged as BookmarkSource::UserSaved.
     */
    std::vector<BookmarkEntry> LoadUserBookmarks(const std::wstring& filePath) const;

    /**
     * @brief Persists personal bookmarks for the given document path to HKCU (deletes subkey when empty).
     * @param filePath Canonical path to the PDF document.
     * @param bookmarks List of personal bookmarks to save.
     * @return true if registry persistence succeeded (or subkey removed cleanly).
     */
    bool SaveUserBookmarks(const std::wstring& filePath, const std::vector<BookmarkEntry>& bookmarks) const;

    /**
     * @brief Adds a new personal bookmark entry, preventing exact duplicates and keeping entries sorted by page.
     * @param bookmarks Target saved bookmark list (mutated in place).
     * @param pageIndex 0-based target page index.
     * @param topDip Optional top-down offset in DIPs (-1 = top of page).
     * @param title Bookmark display title.
     * @return true if added, false if duplicate or cap reached.
     */
    static bool AddUserBookmark(
        std::vector<BookmarkEntry>& bookmarks,
        uint32_t pageIndex,
        float topDip,
        const std::wstring& title
    );

    /**
     * @brief Removes a personal bookmark at the specified index.
     * @param bookmarks Target saved bookmark list (mutated in place).
     * @param index 0-based index to remove.
     * @return true if removed, false if index out of bounds.
     */
    static bool RemoveUserBookmark(std::vector<BookmarkEntry>& bookmarks, size_t index);

    /**
     * @brief Builds a concise default title for a saved bookmark using active outline context when available.
     * @param pageIndex 0-based target page index.
     * @param outlines Optional PDF outline entries for section title context.
     * @return Display title (e.g. L"Page 5 — Chapter 2" or L"Page 5").
     */
    static std::wstring BuildDefaultSavedTitle(uint32_t pageIndex, const std::vector<BookmarkEntry>& outlines);

    /**
     * @brief Hit-tests a DIP coordinate against the unified Navigation overlay drawer.
     * @param ptDip Pointer position in DIPs.
     * @param dipWidth Window client width in DIPs.
     * @param dipHeight Window client height in DIPs.
     * @param topOffset Top clearance in DIPs.
     * @param totalPages Total document page count (used on Thumbnails tab).
     * @param savedCount Number of saved bookmarks (used on Saved tab).
     * @param outIndex Receives matching visible row, saved row, or thumbnail page index (or -1).
     * @return BookmarkHitId identifying the hit region.
     */
    BookmarkHitId HitTest(
        D2D1_POINT_2F ptDip,
        float dipWidth,
        float dipHeight,
        float topOffset,
        uint32_t totalPages,
        size_t savedCount,
        int& outIndex
    ) const;

    /**
     * @brief Builds an immutable BookmarkPaneRenderInfo snapshot for the renderer.
     * @param pItems Pointer to active tab's bookmark entries (Contents or Saved; may be null).
     * @param isEncryptedUnavailable True if active document is encrypted and outlines cannot be extracted.
     * @param currentPage Current 0-based active page index.
     * @param totalPages Total document page count.
     * @param docIdentity Unique document pointer identity for thumbnail cache keying.
     * @param topOffset Top clearance in DIPs.
     * @return Populated BookmarkPaneRenderInfo struct.
     */
    BookmarkPaneRenderInfo BuildRenderInfo(
        const std::vector<BookmarkEntry>* pItems,
        bool isEncryptedUnavailable,
        uint32_t currentPage,
        uint32_t totalPages,
        uintptr_t docIdentity,
        float topOffset
    ) const;

private:
    float GetContentHeight(uint32_t totalPages, size_t savedCount) const;

    std::wstring m_regRootKey;
    bool m_isOpen = false;
    BookmarkPaneTab m_activeTab = BookmarkPaneTab::Contents;
    bool m_showTabSwitcher = true;
    std::vector<size_t> m_visibleIndices;
    float m_scrollY[3] = { 0.0f, 0.0f, 0.0f };
    int m_hoveredVisibleRow = -1;
    bool m_hoveredChevron = false;
    bool m_hoveredClose = false;
    int m_hoveredTab = -1;
    bool m_hoveredAddSaved = false;
    bool m_hoveredDeleteSaved = false;
};
