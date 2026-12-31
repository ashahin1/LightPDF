/**
 * @file app_window.hpp
 * @brief Main Win32 application window, lifecycle coordination, input routing, and multi-threaded event dispatching.
 */

#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <string>
#include <vector>
#include <deque>
#include <memory>
#include <atomic>
#include <thread>
#include <mutex>
#include <queue>
#include "d2d_renderer.hpp"
#include "pdf_document.hpp"
#include "pdf_search.hpp"
#include "pdf_parser.hpp"
#include "dictionary_engine.hpp"
#include "pdf_searchable_writer.hpp"
#include "tab_controller.hpp"
#include "search_controller.hpp"
#include "selection_controller.hpp"
#include "read_aloud_controller.hpp"
#include "recent_files_controller.hpp"
#include "context_menu_controller.hpp"
#include "settings_controller.hpp"
#include "print_preview_controller.hpp"
#include "bookmark_controller.hpp"
#include "supported_formats.hpp"

/// @brief Windows message posted when an external process opens a file via IPC (single-instance).
#define WM_APP_OPEN_FILE (WM_APP + 1)
/// @brief Windows message posted when background OCR searchable PDF baking finishes.
#define WM_APP_BAKE_PDF_DONE (WM_APP + 4)
/// @brief Windows message posted to initiate background OCR searchable PDF baking.
#define WM_APP_BAKE_PDF_START (WM_APP + 5)
/// @brief Windows message posted periodically with OCR baking progress.
#define WM_APP_BAKE_PDF_PROGRESS (WM_APP + 6)
/// @brief Windows message posted by SAPI when a word boundary or end-of-stream event occurs.
#define WM_APP_TTS_EVENT (WM_APP + 7)
/// @brief Windows message posted when a Save As or Decrypted Save operation completes.
#define WM_APP_SAVE_PDF_DONE (WM_APP + 8)
/// @brief Windows message posted when the modal print dialog closes and owner window can be re-enabled.
#define WM_APP_PRINT_DIALOG_DONE (WM_APP + 9)
/// @brief Windows message posted by the background print worker to display a status toast on the UI thread.
#define WM_APP_PRINT_STATUS (WM_APP + 10)
/// @brief Windows message posted when the native Printer Preferences dialog closes.
#define WM_APP_PRINTER_PREFS_DONE (WM_APP + 11)

extern const wchar_t* WINDOW_CLASS_NAME;

/// @brief Interactive tool mode for mouse cursor manipulation.
enum class ToolMode {
    TextSelect, ///< Marquee text selection and double-click word lookup
    Hand        ///< Click-and-drag viewport panning
};

/**
 * @class AppWindow
 * @brief Top-level Win32 application window orchestrating controllers, rendering, and background tasks.
 */
class AppWindow {
public:
    AppWindow();
    ~AppWindow();

    /**
     * @brief Creates the native Win32 window, registers window class, and initializes Direct2D.
     * @param hInstance Application instance handle.
     * @param nCmdShow Window display command (e.g. SW_SHOWDEFAULT).
     * @param initialFile Optional file path to open upon startup.
     * @return true if window creation succeeded.
     */
    bool Create(HINSTANCE hInstance, int nCmdShow, const std::wstring& initialFile = L"");

    /**
     * @brief Enters the Win32 message pump until WM_QUIT is received.
     * @return Exit code from WM_QUIT wParam.
     */
    int Run();

    /**
     * @brief Registers LightPDF file associations, ProgID, Applications key, and Capabilities in HKCU.
     */
    static void RegisterShellAssociations();

    /**
     * @brief Unregisters LightPDF file associations and removes shell registry entries from HKCU.
     */
    static void UnregisterShellAssociations();

    /**
     * @brief Displays the multi-select Open File dialog and enqueues selected documents.
     */
    void OpenFileDialog();

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleKeyDown(WPARAM wParam, LPARAM lParam);
    LRESULT HandleMouseEvent(UINT msg, WPARAM wParam, LPARAM lParam);

    void OpenTab(const std::wstring& path);
    void OpenRecentFile(size_t index);
    void ReopenClosedTab();
    void CloseTab(size_t index);
    void CloseOtherTabs(size_t keepIndex);
    void CloseTabsToTheRight(size_t index);
    void SelectTab(size_t index);
    void NextTab();
    void PrevTab();

    void OpenFile(const std::wstring& path) { OpenTab(path); }
    void PromptOpenFile() { OpenFileDialog(); }
    void PromptPrint();
    void OpenPrintPreview();
    void ClosePrintPreview();
    void HandlePrintPreviewClick(PrintPreviewUiId id, int dropdownIdx);
    void OpenPrinterPreferences();
    void ExecutePrintFromPreview();
    void PromptSystemPrint();
    void PromptSaveAsPdf();
    void PromptSaveSearchablePdf(bool forceSaveAs = false);
    void PromptSaveDecryptedPdf();
    bool DoesDocumentNeedOcr(DocumentTab* pTab);
    /// @brief Finds the index of an open tab displaying the given canonical file path.
    /// @param path File path to search for across open tabs.
    /// @return 0-based tab index if found, or -1 if not currently open.
    int FindTabIndexByPath(const std::wstring& path) const;
    /// @brief Reloads the specified open tab from a file path while preserving view state.
    /// @param tabIndex 0-based index of the tab to reload.
    /// @param targetPath File path to load into the tab.
    /// @param password Optional unlock password for encrypted PDFs.
    /// @return true if the tab was reloaded successfully; false otherwise.
    bool ReloadTabToFile(size_t tabIndex, const std::wstring& targetPath, const std::wstring& password = L"");
    bool ReloadOrSwitchActiveTabToFile(const std::wstring& targetPath, const std::wstring& password = L"");
    /// @brief Starts background searchable PDF OCR baking, staging to a temp file when overwriting an open document.
    /// @param srcPath Source PDF file path.
    /// @param targetPath Final destination PDF file path.
    /// @param overwriteOriginal True when updating the source file in place.
    void StartBakingSearchablePdf(const std::wstring& srcPath, const std::wstring& targetPath, bool overwriteOriginal);
    void CancelBakingSearchablePdf();
    void Render();
    void UpdateTitle();

    /// @brief Sets active tab zoom mode and propagates to user settings (0=FitPage, 1=FitWidth, 2=100%).
    void SetZoomMode(ZoomMode mode, float customZoom = 1.0f);
    void AdjustZoom(float factor, POINT mousePos);
    void RecalculateLayout();

    void NextPage(bool shouldRender = true);
    void PrevPage(bool shouldRender = true);
    void GoToPage(uint32_t pageIndex);

    void ToggleContinuousScroll();
    void ScrollContinuous(float deltaY);
    void ScrollSinglePage(float deltaY);
    void ScrollHorizontal(float deltaX);
    float GetTotalDocumentHeight(const DocumentTab* pTab) const;
    float GetPageYOffset(const DocumentTab* pTab, uint32_t pageIndex) const;
    uint32_t GetPageAtScrollOffset(const DocumentTab* pTab) const;

    void ToggleFullscreen();
    void ToggleLaserPointer();
    void CycleLaserColor();

    /**
     * @brief Rotates the active page by the given quarter-turn delta and updates layout cleanly.
     * @param deltaQuarterTurns Clockwise quarter-turn step delta (e.g. +1 CW, -1 CCW).
     */
    void RotateCurrentPage(int deltaQuarterTurns);

    /**
     * @brief Rotates all pages in the active document tab by the given quarter-turn delta.
     * @param deltaQuarterTurns Clockwise quarter-turn step delta (e.g. +1 CW, -1 CCW).
     */
    void RotateAllPages(int deltaQuarterTurns);

    /// @brief Resets all per-page live rotations on the active document tab back to 0 degrees.
    void ResetRotation();

    /**
     * @brief Evicts cached OCR-derived page text entries whose coordinate rotation no longer matches the tab's view rotation.
     * @param pTab Target document tab.
     */
    void EvictStaleOcrCacheForTab(DocumentTab* pTab);

    float GetTopOffset() const { return m_tabController.GetTopOffset(); }
    int HitTestTab(POINT pt, bool& outClose, bool& outAdd) const;
    std::vector<TabRenderInfo> GetTabRenderInfos() const;
    void UpdateTabRenderInfos(std::vector<TabRenderInfo>& infos) const;

    ScrollbarRenderInfo GetScrollbarInfo() const;
    bool HitTestScrollbar(POINT pt, bool& outThumb, ScrollbarRenderInfo* outInfo = nullptr) const;
    bool HitTestHud(POINT pt) const;
    void ShowScrollbar();
    void HandleScrollbarDrag(float mouseY);

    void UpdateContinuousOffsets(DocumentTab* pTab);

    SearchBarRenderInfo GetSearchBarInfo() const;
    const std::vector<SearchHighlight>& GetSearchHighlights() const;
    void InvalidateSearchHighlights() { m_searchController.InvalidateHighlights(); }
    int HitTestSearchBar(POINT pt) const;
    void TriggerSearch();
    void JumpToActiveMatch();
    void CloseSearch();
    void ScheduleSearchDebounce();

    void ShowDocumentProperties();
    void CloseDocumentProperties();
    void CopyPropertiesToClipboard();

    void ToggleOptionsOverlay();
    void CloseOptionsOverlay();
    void HandleOptionsClick(int hitId);
    void ApplySettingsToSession();
    /// @brief Synchronizes active tab reading mode and zoom mode with persistent AppSettings model.
    void SyncSettingsWithActiveTab();

    void ShowAboutOverlay();
    void CloseAboutOverlay();
    void ToggleAboutOverlay();
    void CopyAboutDiagnosticsToClipboard();
    std::wstring BuildSystemDiagnosticsString();
    OptionsOverlayRenderInfo GetOptionsInfo() const;

    void SetToolMode(ToolMode mode);
    /// @brief Displays a transient HUD toast message for the requested duration.
    /// @param text Message text to display.
    /// @param durationMs Display duration in milliseconds (defaults to 1500 ms).
    void ShowToast(const std::wstring& text, UINT durationMs = 1500);
    void ToggleReadAloud();
    void StopReadAloud();
    std::shared_ptr<PdfPageText> GetOrExtractPageText(DocumentTab* pTab, uint32_t pageIndex);
    bool HitTestPageText(const POINT& clientPt, uint32_t& outPage, size_t& outCharIndex, bool& outAfterChar);
    std::vector<SelectionHighlightSpan> GetSelectionSpans() const;
    void CopySelectionToClipboard();
    void SelectAll();
    void Deselect();
    void SetClipboardText(const std::wstring& text);
    void HandleContextMenu(POINT ptScreen);
    void ExecuteContextMenuCommand(UINT_PTR cmd, const ContextMenuData& data);
    bool TriggerDictionaryLookup(const std::wstring& query, const D2D1_RECT_F& anchorRect);
    void DismissDictionaryCard();
    bool HitTestDictionaryCard(POINT pt) const;
    std::wstring GetSelectedWordOrText(D2D1_RECT_F& outAnchorRect);
    void CopyDictionaryDefinitionToClipboard();
    void ClampCanvasOffsets(DocumentTab* pTab);

    HelpOverlayRenderInfo GetHelpInfo() const;

    /// @brief Toggles the unified Navigation overlay drawer on the specified tab.
    void ToggleBookmarkPane(BookmarkPaneTab targetTab = BookmarkPaneTab::Contents);

    /// @brief Switches the active tab inside the Navigation overlay drawer.
    void SwitchBookmarkPaneTab(BookmarkPaneTab targetTab);

    /// @brief Closes the Navigation overlay drawer, stops thumbnail timers, and frees thumbnail VRAM.
    void CloseBookmarkPane();

    /// @brief Lazily extracts and caches PDF /Outlines bookmarks for the given tab on first demand.
    void EnsureBookmarksLoaded(DocumentTab* pTab);

    /// @brief Lazily loads personal saved bookmarks from HKCU for the given tab on first demand.
    void EnsureUserBookmarksLoaded(DocumentTab* pTab);

    /// @brief Adds a personal bookmark for the active page (or removes it when toggleIfExists is true).
    void AddOrToggleCurrentPageBookmark(bool toggleIfExists = false);

    /// @brief Removes a personal bookmark at index and updates HKCU persistence immediately.
    void DeleteSavedBookmark(size_t index);

    /// @brief Schedules debounced or immediate incremental thumbnail rasterization.
    void ScheduleThumbnailWork(bool debounceScroll);

    /// @brief Stops any active thumbnail debounce or incremental rasterization timers.
    void StopThumbnailTimers();

    /// @brief Synchronizes Navigation drawer state with the currently active tab.
    void SyncBookmarksForActiveTab();

    /// @brief Navigates to the destination of a clicked bookmark entry and records jump history.
    void ActivateBookmark(const BookmarkEntry& entry);

    /// @brief Builds the immutable render snapshot for the Navigation overlay drawer.
    BookmarkPaneRenderInfo GetBookmarkPaneInfo();

    void RunDialogThread(std::function<void()> task);
    void CopyPdfAndEnqueueDone(const std::wstring& origPath, const std::wstring& targetPath, const std::wstring& password = L"", const std::wstring& successPrefix = L"");
    void RecordClosedTab(const DocumentTab& tab);
    /// @brief Persists recent page positions, rotations, open session tabs, and settings to HKCU.
    void PersistOpenTabsState();
    void OnActiveTabChanged();
    bool HandleModalKeyDown(WPARAM wParam, bool isCtrlDown, bool isShiftDown);
    bool HandleModalMouseDown(UINT msg, POINT pt, float dipScale, float dipX, float dipY);

    void EnqueueOpenFile(const std::wstring& path);
    /// @brief Queues a searchable PDF baking request onto the UI thread.
    /// @param srcPath Source PDF file path.
    /// @param targetPath Destination PDF file path.
    /// @param overwriteOriginal True when updating the source file in place.
    void EnqueueBakePdf(const std::wstring& srcPath, const std::wstring& targetPath, bool overwriteOriginal);

    DocumentTab* GetActiveTab() {
        return m_tabController.GetActiveTab();
    }
    const DocumentTab* GetActiveTab() const {
        return m_tabController.GetActiveTab();
    }

    HWND m_hwnd = nullptr;
    HINSTANCE m_hInstance = nullptr;

    D2DRenderer m_renderer;

    // Feature Controllers (Aggregated by value - Zero-Cost Abstraction)
    TabController m_tabController;
    SearchController m_searchController;
    SelectionController m_selectionController;
    ReadAloudController m_readAloudController;
    RecentFilesController m_recentController;
    SettingsController m_settingsController;
    PrintPreviewController m_printPreviewController;
    BookmarkController m_bookmarkController;
    bool m_thumbScrollDebouncing = false;

    bool m_justOpenedRecent = false;

    // Mouse Panning
    bool m_isPanning = false;
    POINT m_lastMousePos = { 0, 0 };

    // Fullscreen state
    bool m_isFullscreen = false;
    WINDOWPLACEMENT m_prevPlacement = { sizeof(WINDOWPLACEMENT) };

    // Presenter Mode & Laser Pointer state
    bool m_isLaserActive = false;
    LaserColor m_laserColor = LaserColor::Red;
    POINT m_laserPos = { 0, 0 };
    bool m_showPresenterBar = false;
    int m_presenterBarHoveredBtn = -1;

    // Help Overlay state
    bool m_showHelp = false;
    int m_helpActiveCategory = 0; // 0=All, 1=Navigation, 2=Zoom & View, 3=Tabs & Files, 4=Search & Tools
    int m_helpHoveredCategory = -1;
    int m_helpHoveredClose = 0;   // 0=none, 1=close

    // Go to Page state
    bool m_showGoToPage = false;
    std::wstring m_goToPageBuffer;

    // Document Properties state
    bool m_showProperties = false;
    int m_propsHoveredBtn = 0; // 0=body/none, 1=close, 2=copy, 3=ok
    uint64_t m_propsCopiedFeedbackTime = 0;
    DocumentPropertiesRenderInfo m_docPropsInfo;

    // Options / Preferences Modal state
    bool m_showOptions = false;
    int m_optionsActiveCategory = 0; // 0=View & Reading, 1=Selection & Speech, 2=Print & OCR, 3=System & Privacy
    int m_optionsHoveredId = 0;
    bool m_sessionPersisted = false;

    // About Modal state
    bool m_showAbout = false;
    int m_aboutHoveredId = 0;
    AboutOverlayRenderInfo m_aboutInfo;

    // Scrollbar state
    bool m_isDraggingScrollbar = false;
    float m_scrollbarDragThumbOffsetY = 0.0f;
    mutable float m_scrollbarDragThumbY = 0.0f;
    uint64_t m_lastScrollbarActiveTime = 0;
    float m_scrollbarAlpha = 0.0f;
    bool m_isScrollbarHovered = false;

    // Cursors
    HCURSOR m_cursorArrow = nullptr;
    HCURSOR m_cursorHand = nullptr;
    HCURSOR m_cursorIBeam = nullptr;
    HCURSOR m_cursorSizeAll = nullptr;

    // Tool Mode & Toast Feedback
    ToolMode m_toolMode = ToolMode::TextSelect;
    uint64_t m_hudToastTime = 0;
    UINT m_hudToastDurationMs = 1500;
    std::wstring m_hudToastText;

    // Password Prompt Modal state
    /// @brief Parameters for opening a password-protected PDF document.
    struct PendingPasswordRequest {
        std::wstring filePath;
        bool hasRestoreState = false;
        uint32_t restorePage = 0;
        float restoreZoom = 1.0f;
        ZoomMode restoreZoomMode = ZoomMode::FitPage;
        float restoreScrollY = 0.0f;
        bool restoreContinuous = true;
        std::vector<uint8_t> restoreRotations;
    };

    bool m_showPasswordOverlay = false;
    std::wstring m_passwordInput;
    std::wstring m_passwordError;
    bool m_passwordShowPlain = false;
    int m_passwordHoveredBtn = 0;
    PendingPasswordRequest m_activePasswordReq;
    std::deque<PendingPasswordRequest> m_pendingPasswordQueue;

    void PromptForPassword(const PendingPasswordRequest& req);
    void SubmitPasswordPrompt();
    void CancelPasswordPrompt();
    void ProcessNextPasswordRequest();

    // Hyperlink interaction state
    bool m_hasHoveredLink = false;
    uint32_t m_hoveredLinkPage = 0;
    PdfLink m_hoveredLink;
    bool m_isLinkMouseDown = false;
    POINT m_linkMouseDownPt = { 0, 0 };
    PdfLink m_mouseDownLink;

    void ClearHoveredLink();
    void ReleaseMouseInteractionState(bool releaseCapture = true);
    void ActivatePdfLink(const PdfLink& link);
    void PushNavHistory(DocumentTab* pTab);
    void NavigateBack();
    void NavigateForward();

    // File Open Dialog state
    std::atomic<bool> m_isDialogOpen{ false };
    std::thread m_dialogThread;

    // Printing state
    PrintUtils::PrintSessionTracker m_printSession;
    std::atomic<bool> m_cancelPrint{ false };
    std::thread m_printThread;
    std::thread m_printPrefsThread;
    std::mutex m_printPrefsMutex;
    std::vector<BYTE> m_pendingPrinterPrefsDevMode;
    std::mutex m_printStatusMutex;
    std::wstring m_pendingPrintToast;
    void PostPrintStatusToast(const std::wstring& message);

    // Searchable PDF Baking state
    std::atomic<bool> m_isBakingPdf{ false };
    std::atomic<bool> m_cancelBakingPdf{ false };
    std::thread m_bakePdfThread;

    // Safe cross-thread message queues (prevents raw pointer passing over Win32 messages)
    std::mutex m_pendingOpenFilesMutex;
    std::vector<std::wstring> m_pendingOpenFiles;

    /// @brief Source, target, and overwrite parameters for background searchable PDF baking.
    struct PendingBakeRequest {
        std::wstring srcPath;           ///< Original source PDF path
        std::wstring targetPath;        ///< Final destination PDF path
        bool overwriteOriginal = false; ///< True if updating the source file in place
    };
    std::mutex m_pendingBakeMutex;
    std::vector<PendingBakeRequest> m_pendingBakes;

    /// @brief Result payload passed from the background OCR baking thread to the UI thread.
    struct BakeCompletionResult {
        int status = 0;                 ///< 1 = success, 0 = error, 2 = cancelled, 3 = already digital
        bool overwriteOriginal = false; ///< True if updating the source file in place
        std::wstring srcPath;           ///< Original source file path
        std::wstring targetPath;        ///< Final destination PDF path
        std::wstring stagingPath;       ///< Temporary staged PDF path awaiting UI-thread atomic swap
        std::wstring errorDetail;       ///< Human-readable failure reason when status == 0
    };
    std::mutex m_bakeCompletionMutex;
    BakeCompletionResult m_bakeCompletion;

    /// @brief Background save/export completion result queued to main UI thread.
    struct PendingSaveCompletion {
        bool success = false;           ///< True if the write or staging step succeeded
        std::wstring targetPath;        ///< Final destination PDF path
        std::wstring password;          ///< Password to use when reopening the saved file
        std::wstring toastMessage;      ///< User-facing status notification
        bool overwriteOriginal = false; ///< True if atomically replacing an open source file
        std::wstring srcPath;           ///< Original source PDF path
        std::wstring stagingPath;       ///< Temporary staged file awaiting UI-thread atomic swap
        std::wstring origPassword;      ///< Original unlock password for rollback if swap fails
    };
    std::mutex m_pendingSaveDoneMutex;
    std::vector<PendingSaveCompletion> m_pendingSaveCompletions;
    /// @brief Queues a save/export completion notification onto the UI thread.
    /// @param success True if saving/staging succeeded.
    /// @param targetPath Final destination path.
    /// @param password Password to use when reloading the destination path.
    /// @param toastMessage Message displayed in the HUD toast.
    /// @param overwriteOriginal True if swapping over an open source file.
    /// @param srcPath Original source file path.
    /// @param stagingPath Temporary staged file path awaiting UI-thread swap.
    /// @param origPassword Original password to restore if an in-place swap fails.
    void EnqueueSaveDone(
        bool success,
        const std::wstring& targetPath,
        const std::wstring& password,
        const std::wstring& toastMessage,
        bool overwriteOriginal = false,
        const std::wstring& srcPath = L"",
        const std::wstring& stagingPath = L"",
        const std::wstring& origPassword = L""
    );
};
