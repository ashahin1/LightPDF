/**
 * @file print_preview_controller.hpp
 * @brief State controller for the interactive Direct2D Print Preview dialog and system printer enumeration.
 */

#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <d2d1.h>
#include <string>
#include <vector>
#include <cstdint>
#include "common_utils.hpp"

/// @brief Dropdown currently expanded inside the Print Preview sidebar.
enum class PrintPreviewDropdown {
    None,     ///< No dropdown open
    Printer,  ///< Installed printers dropdown list
    PaperSize ///< Standard paper presets dropdown list
};

/// @brief Text input field currently focused inside the Print Preview sidebar.
enum class PrintPreviewEditField {
    None,      ///< No text input focused
    PageRange, ///< Custom page range input box
    Copies     ///< Copy count numeric input box
};

/// @brief Interactive hit-test identifiers for all controls inside the Print Preview modal.
enum class PrintPreviewUiId {
    None,            ///< Outside interactive controls
    CloseModal,      ///< Top-right [×] close button
    Backdrop,        ///< Modal backdrop scrim outside card
    CardBody,        ///< Neutral interior area of modal card
    PreviewPrev,     ///< Previous preview page button
    PreviewNext,     ///< Next preview page button
    PrinterDropdown, ///< Printer selector dropdown button
    PrinterPrefs,    ///< Native printer Preferences... button
    PaperDropdown,   ///< Paper size selector dropdown button
    DropdownItem,    ///< Individual row inside expanded dropdown popup
    PagesAll,        ///< All pages pill
    PagesCurrent,    ///< Current page pill
    PagesCustom,     ///< Custom range pill
    PagesRangeInput, ///< Custom range text input box
    OrientAuto,      ///< Auto (per-page) orientation pill
    OrientPortrait,  ///< Force portrait orientation pill
    OrientLandscape, ///< Force landscape orientation pill
    ScaleFit,        ///< Fit to printable area pill
    ScaleActual,     ///< Actual size (100%) pill
    MarginNone,      ///< No extra margin pill
    MarginNarrow,    ///< Narrow 0.25 in margin pill
    MarginNormal,    ///< Normal 0.50 in margin pill
    ColorOriginal,   ///< Color output pill
    ColorGrayscale,  ///< Grayscale output pill
    CopiesMinus,     ///< Decrement copies button
    CopiesInput,     ///< Editable copies input box
    CopiesPlus,      ///< Increment copies button
    CollateToggle,   ///< Collated printing toggle pill
    SystemDialog,    ///< Fallback System Print Dialog button
    ExecutePrint     ///< Primary Print action button
};

/// @brief Recorded interactive bounding box for Print Preview hit-testing.
struct PrintPreviewHitBox {
    PrintPreviewUiId id = PrintPreviewUiId::None; ///< Control identifier
    int itemIndex = -1;                           ///< Row index when id == DropdownItem
    D2D1_RECT_F rect = {};                        ///< Control rectangle in DIPs
};

/// @brief Complete mutable state snapshot driving the Direct2D Print Preview dialog.
struct PrintPreviewState {
    bool visible = false;                                                     ///< Whether modal is open
    std::wstring docName;                                                     ///< Display filename of captured tab
    uint32_t totalPages = 0;                                                  ///< Total page count of captured document
    uint32_t currentDocPage = 0;                                              ///< Active 0-based page when opened
    std::vector<std::wstring> printers;                                       ///< Enumerated system printer names
    int selectedPrinterIdx = 0;                                               ///< Selected printer index
    std::vector<BYTE> customDevMode;                                          ///< Driver DEVMODE saved from Preferences dialog
    int paperPresetIdx = 0;                                                   ///< Index into PrintUtils::GetPaperPresets()
    PrintUtils::PrintPageRangeMode rangeMode = PrintUtils::PrintPageRangeMode::All; ///< Selected page range mode
    std::wstring rangeInput;                                                  ///< Raw text inside Custom range box
    std::wstring rangeError;                                                  ///< Inline validation error text (empty when valid)
    std::vector<uint32_t> resolvedPages;                                      ///< Deduplicated 0-based pages to preview & print
    size_t previewPos = 0;                                                    ///< 0-based position inside resolvedPages
    PrintUtils::PrintOrientationMode orientation = PrintUtils::PrintOrientationMode::Auto; ///< Orientation mode
    PrintUtils::PrintScaleMode scaleMode = PrintUtils::PrintScaleMode::FitToPage;          ///< Scaling mode
    PrintUtils::PrintMarginMode marginMode = PrintUtils::PrintMarginMode::None;            ///< Extra margin mode
    PrintUtils::PrintColorMode colorMode = PrintUtils::PrintColorMode::Color;              ///< Color output mode
    DWORD copies = 1;                                                         ///< Requested copy count [1..999]
    std::wstring copiesBuffer;                                                ///< Temporary buffer while editing copies
    bool collate = true;                                                      ///< True for collated order (1,2, 1,2)
    PrintPreviewDropdown openDropdown = PrintPreviewDropdown::None;           ///< Active expanded dropdown popup
    int dropdownScrollOffset = 0;                                             ///< Scroll offset for long printer dropdowns
    PrintPreviewEditField activeEditField = PrintPreviewEditField::None;      ///< Currently focused text input
    PrintPreviewUiId hoveredId = PrintPreviewUiId::None;                      ///< Currently hovered control identifier
    int hoveredDropdownIdx = -1;                                              ///< Hovered item index in active dropdown
};

/// @brief Persistent default settings applied when opening Print Preview.
struct PrintPreviewDefaults {
    int paperPresetIdx = 0; ///< Default paper preset index (0..4)
    PrintUtils::PrintOrientationMode orientation = PrintUtils::PrintOrientationMode::Auto; ///< Default orientation
    PrintUtils::PrintScaleMode scaleMode = PrintUtils::PrintScaleMode::FitToPage;          ///< Default scaling mode
    PrintUtils::PrintMarginMode marginMode = PrintUtils::PrintMarginMode::None;            ///< Default extra margins
    PrintUtils::PrintColorMode colorMode = PrintUtils::PrintColorMode::Color;              ///< Default color mode
};

/**
 * @class PrintPreviewController
 * @brief Manages interactive Print Preview settings, validation, page navigation, and spool scheduling.
 */
class PrintPreviewController {
public:
    PrintPreviewController() = default;
    ~PrintPreviewController() = default;

    /**
     * @brief Opens the Print Preview dialog for a captured document tab snapshot.
     * @param docName Display filename of the document.
     * @param totalPages Total page count of the document.
     * @param currentPage Currently viewed 0-based document page index.
     * @param printers List of available system printers.
     * @param defaultPrinterIdx Index of the default printer in @p printers.
     * @param defaults Persistent default paper, orientation, scale, margin, and color settings.
     */
    void Open(
        const std::wstring& docName,
        uint32_t totalPages,
        uint32_t currentPage,
        const std::vector<std::wstring>& printers,
        int defaultPrinterIdx,
        const PrintPreviewDefaults& defaults = {}
    );

    /**
     * @brief Closes Print Preview and clears transient edit/dropdown/driver buffers.
     */
    void Close();

    /// @brief Returns whether the Print Preview dialog is currently visible.
    bool IsOpen() const { return m_state.visible; }

    /// @brief Returns immutable reference to current Print Preview state.
    const PrintPreviewState& GetState() const { return m_state; }

    /// @brief Returns mutable reference to current Print Preview state.
    PrintPreviewState& GetMutableState() { return m_state; }

    /**
     * @brief Recomputes resolvedPages and rangeError according to the active rangeMode and rangeInput.
     */
    void RebuildResolvedPages();

    /**
     * @brief Sets the page selection mode (All, Current, or Custom) and refreshes preview pages.
     * @param mode Target page range mode.
     */
    void SetRangeMode(PrintUtils::PrintPageRangeMode mode);

    /**
     * @brief Replaces the custom range text, switches to Custom mode, and refreshes validation immediately.
     * @param text Custom range expression string.
     */
    void SetRangeText(const std::wstring& text);

    /**
     * @brief Focuses the specified text input field and seeds its edit buffer when applicable.
     * @param field Edit field to focus.
     */
    void FocusEditField(PrintPreviewEditField field);

    /**
     * @brief Commits any pending text edit (such as copy count) and clears focus.
     */
    void CommitActiveEdit();

    /**
     * @brief Processes a printable character typed while a Print Preview input box is focused.
     * @param ch Typed Unicode character.
     * @return true if the character was consumed and state changed.
     */
    bool HandleChar(wchar_t ch);

    /**
     * @brief Processes Backspace while a Print Preview input box is focused.
     * @return true if state changed.
     */
    bool HandleBackspace();

    /**
     * @brief Appends pasted clipboard text into the active input field.
     * @param text Clipboard text string.
     * @return true if any character was accepted.
     */
    bool HandlePaste(const std::wstring& text);

    /**
     * @brief Sets the orientation mode (Auto, Portrait, or Landscape).
     * @param mode Desired orientation mode.
     */
    void SetOrientation(PrintUtils::PrintOrientationMode mode);

    /**
     * @brief Sets the page scaling mode (FitToPage or ActualSize).
     * @param mode Desired scaling mode.
     */
    void SetScaleMode(PrintUtils::PrintScaleMode mode);

    /**
     * @brief Sets the extra print margin mode (None, Narrow, or Normal).
     * @param mode Desired margin mode.
     */
    void SetMarginMode(PrintUtils::PrintMarginMode mode);

    /**
     * @brief Sets the color output mode (Color or Grayscale).
     * @param mode Desired color mode.
     */
    void SetColorMode(PrintUtils::PrintColorMode mode);

    /**
     * @brief Selects a standard paper size preset by index.
     * @param presetIdx Index into PrintUtils::GetPaperPresets().
     */
    void SetPaperPreset(int presetIdx);

    /**
     * @brief Selects a printer by index and clears any driver-specific customDevMode from a previous printer.
     * @param printerIdx Index into printers list.
     */
    void SelectPrinter(int printerIdx);

    /**
     * @brief Applies an updated driver DEVMODE returned from Printer Preferences and syncs paper/orientation if specified.
     * @param devModeBytes Raw serialized DEVMODEW buffer from DocumentPropertiesW.
     */
    void ApplyCustomDevMode(const std::vector<BYTE>& devModeBytes);

    /**
     * @brief Adjusts copy count by a signed delta, clamping cleanly to [1, 999].
     * @param delta Signed increment or decrement value.
     */
    void AdjustCopies(int delta);

    /**
     * @brief Toggles collated printing order on or off.
     */
    void ToggleCollate();

    /**
     * @brief Toggles or closes the expanded dropdown popup.
     * @param dropdown Target dropdown identifier.
     */
    void ToggleDropdown(PrintPreviewDropdown dropdown);

    /**
     * @brief Scrolls the currently open dropdown list (if taller than visible rows).
     * @param delta Signed scroll step.
     */
    void ScrollDropdown(int delta);

    /**
     * @brief Navigates to the previous page inside resolvedPages.
     * @return true if previewPos changed.
     */
    bool PrevPreviewPage();

    /**
     * @brief Navigates to the next page inside resolvedPages.
     * @return true if previewPos changed.
     */
    bool NextPreviewPage();

    /**
     * @brief Returns the 0-based document page currently shown in the preview pane.
     * @return Document page index (falls back to currentDocPage when resolvedPages is empty).
     */
    uint32_t GetCurrentPreviewDocPage() const;

    /**
     * @brief Returns the selected printer name (empty if none available).
     * @return Wide string printer name.
     */
    std::wstring GetSelectedPrinterName() const;

    /**
     * @brief Computes effective paper orientation (DMORIENT_PORTRAIT/DMORIENT_LANDSCAPE) for a page size.
     * @param effectivePageSize Rotated page size in points / DIPs.
     * @return DMORIENT_LANDSCAPE or DMORIENT_PORTRAIT.
     */
    short GetEffectiveOrientationForSize(D2D1_SIZE_F effectivePageSize) const;

    /**
     * @brief Returns whether the current preview settings are valid and ready to print.
     * @return true if at least one valid page is resolved, rangeError is empty, and copies >= 1.
     */
    bool CanExecutePrint() const;

    /**
     * @brief Builds the final ordered list of 0-based page indices for spooling.
     * @return Scheduled page indices honoring resolvedPages, copies, and collate.
     */
    std::vector<uint32_t> BuildFinalSchedule() const;

    /**
     * @brief Enumerates installed local and network printers and identifies the system default printer.
     * @param outPrinters Receives installed printer names (guaranteed non-empty via fallback).
     * @param outDefaultIdx Receives 0-based index of the default printer in @p outPrinters.
     */
    static void EnumerateSystemPrinters(std::vector<std::wstring>& outPrinters, int& outDefaultIdx);

private:
    PrintPreviewState m_state;
};
