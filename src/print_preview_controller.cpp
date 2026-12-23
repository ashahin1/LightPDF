/**
 * @file print_preview_controller.cpp
 * @brief Implementation of PrintPreviewController state transitions, range validation, and Win32 printer enumeration.
 */

#include "print_preview_controller.hpp"
#include <winspool.h>
#include <algorithm>
#include <cwctype>

void PrintPreviewController::Open(
    const std::wstring& docName,
    uint32_t totalPages,
    uint32_t currentPage,
    const std::vector<std::wstring>& printers,
    int defaultPrinterIdx,
    const PrintPreviewDefaults& defaults
) {
    m_state = PrintPreviewState{};
    m_state.visible = true;
    m_state.docName = docName;
    m_state.totalPages = totalPages;
    m_state.currentDocPage = (totalPages > 0) ? (std::min)(currentPage, totalPages - 1) : 0;

    m_state.printers = printers;
    if (m_state.printers.empty()) {
        m_state.printers.push_back(L"Microsoft Print to PDF");
    }
    m_state.selectedPrinterIdx = std::clamp(defaultPrinterIdx, 0, static_cast<int>(m_state.printers.size()) - 1);

    int maxPaperIdx = static_cast<int>(PrintUtils::GetPaperPresets().size()) - 1;
    m_state.paperPresetIdx = (maxPaperIdx >= 0) ? std::clamp(defaults.paperPresetIdx, 0, maxPaperIdx) : 0;
    m_state.rangeMode = PrintUtils::PrintPageRangeMode::All;
    m_state.rangeInput = (totalPages > 0) ? (L"1-" + std::to_wstring(totalPages)) : L"";
    m_state.orientation = defaults.orientation;
    m_state.scaleMode = defaults.scaleMode;
    m_state.marginMode = defaults.marginMode;
    m_state.colorMode = defaults.colorMode;
    m_state.copies = 1;
    m_state.collate = true;

    RebuildResolvedPages();

    // Start preview on the currently viewed page when printing All pages
    auto it = std::find(m_state.resolvedPages.begin(), m_state.resolvedPages.end(), m_state.currentDocPage);
    if (it != m_state.resolvedPages.end()) {
        m_state.previewPos = static_cast<size_t>(std::distance(m_state.resolvedPages.begin(), it));
    } else {
        m_state.previewPos = 0;
    }
}

void PrintPreviewController::Close() {
    m_state.visible = false;
    m_state.openDropdown = PrintPreviewDropdown::None;
    m_state.activeEditField = PrintPreviewEditField::None;
    m_state.hoveredId = PrintPreviewUiId::None;
    m_state.hoveredDropdownIdx = -1;
    m_state.copiesBuffer.clear();
    m_state.customDevMode.clear();
}

void PrintPreviewController::RebuildResolvedPages() {
    m_state.resolvedPages.clear();
    m_state.rangeError.clear();

    if (m_state.totalPages == 0) {
        m_state.rangeError = L"Document has no pages.";
        m_state.previewPos = 0;
        return;
    }

    switch (m_state.rangeMode) {
    case PrintUtils::PrintPageRangeMode::All:
        m_state.resolvedPages.reserve(m_state.totalPages);
        for (uint32_t p = 0; p < m_state.totalPages; ++p) {
            m_state.resolvedPages.push_back(p);
        }
        break;
    case PrintUtils::PrintPageRangeMode::Current:
        m_state.resolvedPages.push_back((std::min)(m_state.currentDocPage, m_state.totalPages - 1));
        break;
    case PrintUtils::PrintPageRangeMode::Custom:
        PrintUtils::ParsePageRange(m_state.rangeInput, m_state.totalPages, m_state.resolvedPages, &m_state.rangeError);
        break;
    }

    if (m_state.resolvedPages.empty()) {
        m_state.previewPos = 0;
    } else if (m_state.previewPos >= m_state.resolvedPages.size()) {
        m_state.previewPos = m_state.resolvedPages.size() - 1;
    }
}

void PrintPreviewController::SetRangeMode(PrintUtils::PrintPageRangeMode mode) {
    CommitActiveEdit();
    m_state.rangeMode = mode;
    if (mode == PrintUtils::PrintPageRangeMode::Custom) {
        if (m_state.rangeInput.empty() && m_state.totalPages > 0) {
            m_state.rangeInput = L"1-" + std::to_wstring(m_state.totalPages);
        }
        m_state.activeEditField = PrintPreviewEditField::PageRange;
    }
    RebuildResolvedPages();
    m_state.previewPos = 0;
}

void PrintPreviewController::SetRangeText(const std::wstring& text) {
    m_state.rangeMode = PrintUtils::PrintPageRangeMode::Custom;
    m_state.rangeInput = text;
    RebuildResolvedPages();
    m_state.previewPos = 0;
}

void PrintPreviewController::FocusEditField(PrintPreviewEditField field) {
    if (m_state.activeEditField == field) return;
    CommitActiveEdit();
    m_state.openDropdown = PrintPreviewDropdown::None;
    m_state.activeEditField = field;
    if (field == PrintPreviewEditField::Copies) {
        m_state.copiesBuffer = std::to_wstring(m_state.copies);
    } else if (field == PrintPreviewEditField::PageRange) {
        m_state.rangeMode = PrintUtils::PrintPageRangeMode::Custom;
        RebuildResolvedPages();
    }
}

void PrintPreviewController::CommitActiveEdit() {
    if (m_state.activeEditField == PrintPreviewEditField::Copies) {
        if (!m_state.copiesBuffer.empty()) {
            long val = _wtol(m_state.copiesBuffer.c_str());
            m_state.copies = static_cast<DWORD>(std::clamp(val, 1L, 999L));
        }
        m_state.copiesBuffer.clear();
    }
    m_state.activeEditField = PrintPreviewEditField::None;
}

bool PrintPreviewController::HandleChar(wchar_t ch) {
    if (ch < 32 || ch == 127) return false;

    if (m_state.activeEditField == PrintPreviewEditField::Copies) {
        if (ch >= L'0' && ch <= L'9' && m_state.copiesBuffer.size() < 3) {
            m_state.copiesBuffer.push_back(ch);
            long val = _wtol(m_state.copiesBuffer.c_str());
            if (val >= 1) {
                m_state.copies = static_cast<DWORD>(std::clamp(val, 1L, 999L));
            }
            return true;
        }
        return false;
    }

    if (m_state.activeEditField == PrintPreviewEditField::PageRange) {
        bool allowed = std::iswdigit(ch) || std::iswalpha(ch) ||
                       ch == L'-' || ch == L',' || ch == L';' || ch == L' ';
        if (allowed && m_state.rangeInput.size() < 96) {
            m_state.rangeInput.push_back(ch);
            m_state.rangeMode = PrintUtils::PrintPageRangeMode::Custom;
            RebuildResolvedPages();
            return true;
        }
        return false;
    }

    return false;
}

bool PrintPreviewController::HandleBackspace() {
    if (m_state.activeEditField == PrintPreviewEditField::Copies) {
        if (!m_state.copiesBuffer.empty()) {
            m_state.copiesBuffer.pop_back();
            if (!m_state.copiesBuffer.empty()) {
                long val = _wtol(m_state.copiesBuffer.c_str());
                if (val >= 1) {
                    m_state.copies = static_cast<DWORD>(std::clamp(val, 1L, 999L));
                }
            }
            return true;
        }
        return false;
    }

    if (m_state.activeEditField == PrintPreviewEditField::PageRange) {
        if (!m_state.rangeInput.empty()) {
            m_state.rangeInput.pop_back();
            m_state.rangeMode = PrintUtils::PrintPageRangeMode::Custom;
            RebuildResolvedPages();
            return true;
        }
        return false;
    }

    return false;
}

bool PrintPreviewController::HandlePaste(const std::wstring& text) {
    bool changed = false;
    for (wchar_t ch : text) {
        if (ch == L'\r' || ch == L'\n') continue;
        if (HandleChar(ch)) {
            changed = true;
        }
    }
    return changed;
}

void PrintPreviewController::SetOrientation(PrintUtils::PrintOrientationMode mode) {
    CommitActiveEdit();
    m_state.orientation = mode;
}

void PrintPreviewController::SetScaleMode(PrintUtils::PrintScaleMode mode) {
    CommitActiveEdit();
    m_state.scaleMode = mode;
}

void PrintPreviewController::SetMarginMode(PrintUtils::PrintMarginMode mode) {
    CommitActiveEdit();
    m_state.marginMode = mode;
}

void PrintPreviewController::SetColorMode(PrintUtils::PrintColorMode mode) {
    CommitActiveEdit();
    m_state.colorMode = mode;
}

void PrintPreviewController::SetPaperPreset(int presetIdx) {
    const auto& presets = PrintUtils::GetPaperPresets();
    if (!presets.empty()) {
        m_state.paperPresetIdx = std::clamp(presetIdx, 0, static_cast<int>(presets.size()) - 1);
    }
    m_state.openDropdown = PrintPreviewDropdown::None;
    m_state.hoveredDropdownIdx = -1;
}

void PrintPreviewController::SelectPrinter(int printerIdx) {
    if (!m_state.printers.empty()) {
        int clamped = std::clamp(printerIdx, 0, static_cast<int>(m_state.printers.size()) - 1);
        if (clamped != m_state.selectedPrinterIdx) {
            m_state.selectedPrinterIdx = clamped;
            m_state.customDevMode.clear();
        }
    }
    m_state.openDropdown = PrintPreviewDropdown::None;
    m_state.hoveredDropdownIdx = -1;
}

void PrintPreviewController::ApplyCustomDevMode(const std::vector<BYTE>& devModeBytes) {
    if (devModeBytes.size() < sizeof(DEVMODEW)) return;
    m_state.customDevMode = devModeBytes;

    const auto* pDm = reinterpret_cast<const DEVMODEW*>(m_state.customDevMode.data());
    if ((pDm->dmFields & DM_PAPERSIZE) != 0) {
        const auto& presets = PrintUtils::GetPaperPresets();
        for (size_t i = 0; i < presets.size(); ++i) {
            if (presets[i].dmPaperCode == pDm->dmPaperSize) {
                m_state.paperPresetIdx = static_cast<int>(i);
                break;
            }
        }
    }
    if ((pDm->dmFields & DM_ORIENTATION) != 0) {
        if (pDm->dmOrientation == DMORIENT_LANDSCAPE) {
            m_state.orientation = PrintUtils::PrintOrientationMode::Landscape;
        } else if (pDm->dmOrientation == DMORIENT_PORTRAIT) {
            m_state.orientation = PrintUtils::PrintOrientationMode::Portrait;
        }
    }
}

void PrintPreviewController::AdjustCopies(int delta) {
    CommitActiveEdit();
    int next = static_cast<int>(m_state.copies) + delta;
    m_state.copies = static_cast<DWORD>(std::clamp(next, 1, 999));
}

void PrintPreviewController::ToggleCollate() {
    CommitActiveEdit();
    m_state.collate = !m_state.collate;
}

void PrintPreviewController::ToggleDropdown(PrintPreviewDropdown dropdown) {
    CommitActiveEdit();
    if (m_state.openDropdown == dropdown) {
        m_state.openDropdown = PrintPreviewDropdown::None;
    } else {
        m_state.openDropdown = dropdown;
        m_state.dropdownScrollOffset = 0;
    }
    m_state.hoveredDropdownIdx = -1;
}

void PrintPreviewController::ScrollDropdown(int delta) {
    if (m_state.openDropdown == PrintPreviewDropdown::None) return;
    int itemCount = (m_state.openDropdown == PrintPreviewDropdown::Printer)
        ? static_cast<int>(m_state.printers.size())
        : static_cast<int>(PrintUtils::GetPaperPresets().size());
    constexpr int MAX_VISIBLE_ROWS = 7;
    int maxOffset = (std::max)(0, itemCount - MAX_VISIBLE_ROWS);
    m_state.dropdownScrollOffset = std::clamp(m_state.dropdownScrollOffset + delta, 0, maxOffset);
}

bool PrintPreviewController::PrevPreviewPage() {
    if (m_state.resolvedPages.size() <= 1) return false;
    if (m_state.previewPos > 0) {
        --m_state.previewPos;
        return true;
    }
    return false;
}

bool PrintPreviewController::NextPreviewPage() {
    if (m_state.resolvedPages.size() <= 1) return false;
    if (m_state.previewPos + 1 < m_state.resolvedPages.size()) {
        ++m_state.previewPos;
        return true;
    }
    return false;
}

uint32_t PrintPreviewController::GetCurrentPreviewDocPage() const {
    if (!m_state.resolvedPages.empty()) {
        size_t idx = (std::min)(m_state.previewPos, m_state.resolvedPages.size() - 1);
        return m_state.resolvedPages[idx];
    }
    return m_state.currentDocPage;
}

std::wstring PrintPreviewController::GetSelectedPrinterName() const {
    if (m_state.printers.empty()) return L"";
    int idx = std::clamp(m_state.selectedPrinterIdx, 0, static_cast<int>(m_state.printers.size()) - 1);
    return m_state.printers[idx];
}

short PrintPreviewController::GetEffectiveOrientationForSize(D2D1_SIZE_F effectivePageSize) const {
    if (m_state.orientation == PrintUtils::PrintOrientationMode::Portrait) {
        return DMORIENT_PORTRAIT;
    }
    if (m_state.orientation == PrintUtils::PrintOrientationMode::Landscape) {
        return DMORIENT_LANDSCAPE;
    }
    return PrintUtils::DetectOrientation(effectivePageSize);
}

bool PrintPreviewController::CanExecutePrint() const {
    return m_state.rangeError.empty() && !m_state.resolvedPages.empty() && m_state.copies >= 1 && m_state.copies <= 999;
}

std::vector<uint32_t> PrintPreviewController::BuildFinalSchedule() const {
    if (!CanExecutePrint()) return {};
    return PrintUtils::BuildPrintPageSchedule(m_state.resolvedPages, m_state.copies, m_state.collate);
}

void PrintPreviewController::EnumerateSystemPrinters(std::vector<std::wstring>& outPrinters, int& outDefaultIdx) {
    outPrinters.clear();
    outDefaultIdx = 0;

    DWORD flags = PRINTER_ENUM_LOCAL | PRINTER_ENUM_CONNECTIONS;
    DWORD bytesNeeded = 0;
    DWORD numPrinters = 0;
    EnumPrintersW(flags, nullptr, 2, nullptr, 0, &bytesNeeded, &numPrinters);
    if (bytesNeeded > 0) {
        std::vector<BYTE> buffer(bytesNeeded);
        if (EnumPrintersW(flags, nullptr, 2, buffer.data(), bytesNeeded, &bytesNeeded, &numPrinters)) {
            const auto* pInfo = reinterpret_cast<const PRINTER_INFO_2W*>(buffer.data());
            for (DWORD i = 0; i < numPrinters; ++i) {
                if (pInfo[i].pPrinterName && pInfo[i].pPrinterName[0] != L'\0') {
                    outPrinters.push_back(pInfo[i].pPrinterName);
                }
            }
        }
    }

    if (outPrinters.empty()) {
        outPrinters.push_back(L"Microsoft Print to PDF");
    }

    wchar_t defaultPrinter[256] = {};
    DWORD size = static_cast<DWORD>(_countof(defaultPrinter));
    if (GetDefaultPrinterW(defaultPrinter, &size) && defaultPrinter[0] != L'\0') {
        for (size_t i = 0; i < outPrinters.size(); ++i) {
            if (_wcsicmp(outPrinters[i].c_str(), defaultPrinter) == 0) {
                outDefaultIdx = static_cast<int>(i);
                break;
            }
        }
    }
}
