/**
 * @file bookmark_controller.cpp
 * @brief Implementation of BookmarkController tabs, visible-row projection, thumbnail ranges, and HKCU saved bookmarks.
 */

#include "bookmark_controller.hpp"
#include <cwchar>
#include <cwctype>

BookmarkController::BookmarkController(const std::wstring& regRootKey)
    : m_regRootKey(regRootKey) {}

void BookmarkController::RebuildVisibleRows(const std::vector<BookmarkEntry>& items) {
    m_visibleIndices.clear();
    m_visibleIndices.reserve(items.size());

    int collapsedDepth = -1;
    for (size_t i = 0; i < items.size(); ++i) {
        const auto& item = items[i];
        if (collapsedDepth != -1 && item.depth > collapsedDepth) {
            continue;
        }
        collapsedDepth = -1;
        m_visibleIndices.push_back(i);
        if (item.hasChildren && !item.expanded) {
            collapsedDepth = item.depth;
        }
    }
}

bool BookmarkController::ToggleExpand(
    size_t itemIndex,
    std::vector<BookmarkEntry>& items,
    float dipHeight,
    float topOffset
) {
    if (itemIndex >= items.size() || !items[itemIndex].hasChildren) {
        return false;
    }
    items[itemIndex].expanded = !items[itemIndex].expanded;
    RebuildVisibleRows(items);
    if (m_activeTab == BookmarkPaneTab::Contents) {
        ClampScroll(dipHeight, topOffset, 0, 0);
    }
    return true;
}

float BookmarkController::GetContentHeight(uint32_t totalPages, size_t savedCount) const {
    switch (m_activeTab) {
    case BookmarkPaneTab::Thumbnails:
        return static_cast<float>(totalPages) * BookmarkPaneLayout::THUMB_CELL_HEIGHT;
    case BookmarkPaneTab::Contents:
        return static_cast<float>(m_visibleIndices.size()) * BookmarkPaneLayout::ROW_HEIGHT;
    case BookmarkPaneTab::Saved:
        return static_cast<float>(savedCount) * BookmarkPaneLayout::ROW_HEIGHT;
    }
    return 0.0f;
}

void BookmarkController::Scroll(float deltaY, float dipHeight, float topOffset, uint32_t totalPages, size_t savedCount) {
    size_t idx = static_cast<size_t>(m_activeTab);
    m_scrollY[idx] += deltaY;
    ClampScroll(dipHeight, topOffset, totalPages, savedCount);
}

void BookmarkController::ClampScroll(float dipHeight, float topOffset, uint32_t totalPages, size_t savedCount) {
    size_t idx = static_cast<size_t>(m_activeTab);
    bool hasSavedAction = (m_activeTab == BookmarkPaneTab::Saved);
    D2D1_RECT_F drawer = BookmarkPaneLayout::GetDrawerRect(BookmarkPaneLayout::DEFAULT_WIDTH + 40.0f, dipHeight, topOffset);
    D2D1_RECT_F listRect = BookmarkPaneLayout::GetListRect(drawer, m_showTabSwitcher, hasSavedAction);
    float listH = (std::max)(0.0f, listRect.bottom - listRect.top);
    float contentH = GetContentHeight(totalPages, savedCount);
    float maxScroll = (std::max)(0.0f, contentH - listH);
    m_scrollY[idx] = std::clamp(m_scrollY[idx], 0.0f, maxScroll);
}

void BookmarkController::EnsurePageVisibleInThumbnails(
    uint32_t pageIndex,
    uint32_t totalPages,
    float dipHeight,
    float topOffset
) {
    if (totalPages == 0) {
        m_scrollY[0] = 0.0f;
        return;
    }
    uint32_t clampedPage = (std::min)(pageIndex, totalPages - 1);
    D2D1_RECT_F drawer = BookmarkPaneLayout::GetDrawerRect(BookmarkPaneLayout::DEFAULT_WIDTH + 40.0f, dipHeight, topOffset);
    D2D1_RECT_F listRect = BookmarkPaneLayout::GetListRect(drawer, m_showTabSwitcher, false);
    float listH = (std::max)(0.0f, listRect.bottom - listRect.top);
    float cellTop = static_cast<float>(clampedPage) * BookmarkPaneLayout::THUMB_CELL_HEIGHT;
    float cellBot = cellTop + BookmarkPaneLayout::THUMB_CELL_HEIGHT;
    if (cellTop < m_scrollY[0] || cellBot > m_scrollY[0] + listH) {
        m_scrollY[0] = cellTop - (listH - BookmarkPaneLayout::THUMB_CELL_HEIGHT) * 0.5f;
    }
    float contentH = static_cast<float>(totalPages) * BookmarkPaneLayout::THUMB_CELL_HEIGHT;
    float maxScroll = (std::max)(0.0f, contentH - listH);
    m_scrollY[0] = std::clamp(m_scrollY[0], 0.0f, maxScroll);
}

void BookmarkController::GetVisibleThumbnailRange(
    uint32_t totalPages,
    float dipHeight,
    float topOffset,
    uint32_t& outFirst,
    uint32_t& outLast
) const {
    outFirst = 0;
    outLast = 0;
    if (totalPages == 0) return;

    D2D1_RECT_F drawer = BookmarkPaneLayout::GetDrawerRect(BookmarkPaneLayout::DEFAULT_WIDTH + 40.0f, dipHeight, topOffset);
    D2D1_RECT_F listRect = BookmarkPaneLayout::GetListRect(drawer, m_showTabSwitcher, false);
    float listH = (std::max)(0.0f, listRect.bottom - listRect.top);
    float sy = (std::max)(0.0f, m_scrollY[0]);

    uint32_t first = static_cast<uint32_t>(sy / BookmarkPaneLayout::THUMB_CELL_HEIGHT);
    uint32_t last = static_cast<uint32_t>((sy + listH) / BookmarkPaneLayout::THUMB_CELL_HEIGHT) + 1;
    if (first > totalPages) first = totalPages;
    if (last > totalPages) last = totalPages;
    outFirst = first;
    outLast = last;
}

bool BookmarkController::SetHover(
    int visibleRow,
    bool isChevron,
    bool isClose,
    int hoveredTab,
    bool hoveredAddSaved,
    bool hoveredDeleteSaved
) {
    bool changed = (m_hoveredVisibleRow != visibleRow) ||
                   (m_hoveredChevron != isChevron) ||
                   (m_hoveredClose != isClose) ||
                   (m_hoveredTab != hoveredTab) ||
                   (m_hoveredAddSaved != hoveredAddSaved) ||
                   (m_hoveredDeleteSaved != hoveredDeleteSaved);
    m_hoveredVisibleRow = visibleRow;
    m_hoveredChevron = isChevron;
    m_hoveredClose = isClose;
    m_hoveredTab = hoveredTab;
    m_hoveredAddSaved = hoveredAddSaved;
    m_hoveredDeleteSaved = hoveredDeleteSaved;
    return changed;
}

void BookmarkController::ClearHover() {
    m_hoveredVisibleRow = -1;
    m_hoveredChevron = false;
    m_hoveredClose = false;
    m_hoveredTab = -1;
    m_hoveredAddSaved = false;
    m_hoveredDeleteSaved = false;
}

int BookmarkController::FindActiveBookmarkIndex(const std::vector<BookmarkEntry>& items, uint32_t currentPage) {
    int bestIdx = -1;
    for (size_t i = 0; i < items.size(); ++i) {
        if (items[i].hasValidTarget && items[i].targetPage <= currentPage) {
            bestIdx = static_cast<int>(i);
        }
    }
    return bestIdx;
}

std::vector<BookmarkEntry> BookmarkController::ConvertOutlines(const std::vector<PdfOutlineItem>& outlines) {
    std::vector<BookmarkEntry> result;
    result.reserve(outlines.size());
    for (const auto& item : outlines) {
        result.push_back(BookmarkEntry::FromOutlineItem(item));
    }
    return result;
}

std::wstring BookmarkController::ComputeDocKeyName(const std::wstring& filePath) {
    std::wstring norm = PathUtils::NormalizePath(filePath);
    // 64-bit FNV-1a hash over lowercased UTF-16 code units
    uint64_t hash = 14695981039346656037ULL;
    for (wchar_t ch : norm) {
        wchar_t lc = static_cast<wchar_t>(towlower(ch));
        hash ^= static_cast<uint64_t>(lc & 0xFF);
        hash *= 1099511628211ULL;
        hash ^= static_cast<uint64_t>((lc >> 8) & 0xFF);
        hash *= 1099511628211ULL;
    }
    wchar_t buf[32] = {};
    swprintf_s(buf, L"Doc_%016llX", static_cast<unsigned long long>(hash));
    return std::wstring(buf);
}

std::vector<BookmarkEntry> BookmarkController::LoadUserBookmarks(const std::wstring& filePath) const {
    std::vector<BookmarkEntry> out;
    if (filePath.empty()) return out;

    std::wstring subKey = m_regRootKey + L"\\" + ComputeDocKeyName(filePath);
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, subKey.c_str(), 0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        return out;
    }

    DWORD count = 0;
    DWORD countBytes = sizeof(count);
    DWORD type = REG_DWORD;
    if (RegQueryValueExW(hKey, L"Count", nullptr, &type, reinterpret_cast<LPBYTE>(&count), &countBytes) != ERROR_SUCCESS || type != REG_DWORD) {
        RegCloseKey(hKey);
        return out;
    }
    if (count > MAX_SAVED_BOOKMARKS) count = static_cast<DWORD>(MAX_SAVED_BOOKMARKS);

    for (DWORD i = 0; i < count; ++i) {
        wchar_t valName[32] = {};
        swprintf_s(valName, L"Item_%u", i);
        wchar_t buf[512] = {};
        DWORD bufBytes = sizeof(buf);
        DWORD valType = REG_SZ;
        if (RegQueryValueExW(hKey, valName, nullptr, &valType, reinterpret_cast<LPBYTE>(buf), &bufBytes) == ERROR_SUCCESS && valType == REG_SZ) {
            // Format: "page|topDip|title"
            std::wstring payload(buf);
            size_t sep1 = payload.find(L'|');
            if (sep1 == std::wstring::npos) continue;
            size_t sep2 = payload.find(L'|', sep1 + 1);
            if (sep2 == std::wstring::npos) continue;

            std::wstring pageStr = payload.substr(0, sep1);
            std::wstring topStr = payload.substr(sep1 + 1, sep2 - sep1 - 1);
            std::wstring title = payload.substr(sep2 + 1);
            if (title.empty()) continue;

            BookmarkEntry entry;
            entry.targetPage = static_cast<uint32_t>(_wcstoui64(pageStr.c_str(), nullptr, 10));
            entry.targetTopDip = static_cast<float>(_wtof(topStr.c_str()));
            entry.title = std::move(title);
            entry.hasValidTarget = true;
            entry.source = BookmarkSource::UserSaved;
            entry.id = static_cast<uint64_t>(i + 1);
            out.push_back(std::move(entry));
        }
    }

    RegCloseKey(hKey);
    return out;
}

bool BookmarkController::SaveUserBookmarks(const std::wstring& filePath, const std::vector<BookmarkEntry>& bookmarks) const {
    if (filePath.empty()) return false;

    std::wstring subKey = m_regRootKey + L"\\" + ComputeDocKeyName(filePath);
    if (bookmarks.empty()) {
        LSTATUS delRes = RegDeleteTreeW(HKEY_CURRENT_USER, subKey.c_str());
        return (delRes == ERROR_SUCCESS || delRes == ERROR_FILE_NOT_FOUND);
    }

    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, subKey.c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) {
        return false;
    }

    std::wstring normPath = PathUtils::NormalizePath(filePath);
    DWORD pathBytes = static_cast<DWORD>((normPath.size() + 1) * sizeof(wchar_t));
    RegSetValueExW(hKey, L"FilePath", 0, REG_SZ, reinterpret_cast<const BYTE*>(normPath.c_str()), pathBytes);

    DWORD count = static_cast<DWORD>((std::min)(bookmarks.size(), MAX_SAVED_BOOKMARKS));
    RegSetValueExW(hKey, L"Count", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&count), sizeof(count));

    for (DWORD i = 0; i < count; ++i) {
        const auto& bm = bookmarks[i];
        std::wstring cleanTitle = bm.title;
        for (wchar_t& ch : cleanTitle) {
            if (ch == L'|' || ch == L'\r' || ch == L'\n' || ch == L'\t') ch = L' ';
        }
        if (cleanTitle.size() > 160) cleanTitle.resize(160);

        wchar_t valName[32] = {};
        swprintf_s(valName, L"Item_%u", i);
        wchar_t payload[512] = {};
        swprintf_s(payload, L"%u|%.1f|%s", bm.targetPage, bm.targetTopDip, cleanTitle.c_str());
        DWORD bytes = static_cast<DWORD>((wcslen(payload) + 1) * sizeof(wchar_t));
        RegSetValueExW(hKey, valName, 0, REG_SZ, reinterpret_cast<const BYTE*>(payload), bytes);
    }

    // Remove any stale slots beyond the current count
    for (DWORD i = count; i < MAX_SAVED_BOOKMARKS; ++i) {
        wchar_t valName[32] = {};
        swprintf_s(valName, L"Item_%u", i);
        if (RegDeleteValueW(hKey, valName) != ERROR_SUCCESS) break;
    }

    RegCloseKey(hKey);
    return true;
}

bool BookmarkController::AddUserBookmark(
    std::vector<BookmarkEntry>& bookmarks,
    uint32_t pageIndex,
    float topDip,
    const std::wstring& title
) {
    if (bookmarks.size() >= MAX_SAVED_BOOKMARKS) return false;

    std::wstring clean = title;
    for (wchar_t& ch : clean) {
        if (ch == L'|' || ch == L'\r' || ch == L'\n' || ch == L'\t') ch = L' ';
    }
    size_t first = clean.find_first_not_of(L" ");
    if (first == std::wstring::npos) {
        clean = L"Page " + std::to_wstring(pageIndex + 1);
    } else {
        size_t last = clean.find_last_not_of(L" ");
        clean = clean.substr(first, last - first + 1);
    }
    if (clean.size() > 160) clean.resize(160);

    for (const auto& existing : bookmarks) {
        if (existing.targetPage == pageIndex && existing.title == clean) {
            return false;
        }
    }

    uint64_t nextId = 1;
    for (const auto& existing : bookmarks) {
        if (existing.id >= nextId) nextId = existing.id + 1;
    }

    BookmarkEntry entry;
    entry.title = std::move(clean);
    entry.targetPage = pageIndex;
    entry.targetTopDip = topDip;
    entry.hasValidTarget = true;
    entry.source = BookmarkSource::UserSaved;
    entry.id = nextId;
    bookmarks.push_back(std::move(entry));

    std::stable_sort(bookmarks.begin(), bookmarks.end(), [](const BookmarkEntry& a, const BookmarkEntry& b) {
        if (a.targetPage != b.targetPage) return a.targetPage < b.targetPage;
        return a.id < b.id;
    });
    return true;
}

bool BookmarkController::RemoveUserBookmark(std::vector<BookmarkEntry>& bookmarks, size_t index) {
    if (index >= bookmarks.size()) return false;
    bookmarks.erase(bookmarks.begin() + static_cast<ptrdiff_t>(index));
    return true;
}

std::wstring BookmarkController::BuildDefaultSavedTitle(uint32_t pageIndex, const std::vector<BookmarkEntry>& outlines) {
    std::wstring base = L"Page " + std::to_wstring(pageIndex + 1);
    int activeIdx = FindActiveBookmarkIndex(outlines, pageIndex);
    if (activeIdx >= 0 && static_cast<size_t>(activeIdx) < outlines.size()) {
        std::wstring sec = outlines[static_cast<size_t>(activeIdx)].title;
        if (!sec.empty()) {
            if (sec.size() > 36) sec = sec.substr(0, 35) + L"\x2026";
            base += L" \x2014 " + sec;
        }
    }
    return base;
}

BookmarkHitId BookmarkController::HitTest(
    D2D1_POINT_2F ptDip,
    float dipWidth,
    float dipHeight,
    float topOffset,
    uint32_t totalPages,
    size_t savedCount,
    int& outIndex
) const {
    outIndex = -1;
    if (!m_isOpen) return BM_HIT_OUTSIDE;

    D2D1_RECT_F drawer = BookmarkPaneLayout::GetDrawerRect(dipWidth, dipHeight, topOffset);
    if (!DpiUtils::PointInRect(ptDip.x, ptDip.y, drawer)) {
        return BM_HIT_OUTSIDE;
    }

    if (DpiUtils::PointInRect(ptDip.x, ptDip.y, BookmarkPaneLayout::GetCloseBtnRect(drawer))) {
        return BM_HIT_CLOSE_BTN;
    }

    if (m_showTabSwitcher) {
        if (DpiUtils::PointInRect(ptDip.x, ptDip.y, BookmarkPaneLayout::GetTabRect(drawer, 0))) {
            return BM_HIT_TAB_THUMBNAILS;
        }
        if (DpiUtils::PointInRect(ptDip.x, ptDip.y, BookmarkPaneLayout::GetTabRect(drawer, 1))) {
            return BM_HIT_TAB_CONTENTS;
        }
        if (DpiUtils::PointInRect(ptDip.x, ptDip.y, BookmarkPaneLayout::GetTabRect(drawer, 2))) {
            return BM_HIT_TAB_SAVED;
        }
    }

    bool hasSavedAction = (m_activeTab == BookmarkPaneTab::Saved);
    if (hasSavedAction && DpiUtils::PointInRect(ptDip.x, ptDip.y, BookmarkPaneLayout::GetAddSavedBtnRect(drawer))) {
        return BM_HIT_ADD_SAVED_BTN;
    }

    D2D1_RECT_F listRect = BookmarkPaneLayout::GetListRect(drawer, m_showTabSwitcher, hasSavedAction);
    if (DpiUtils::PointInRect(ptDip.x, ptDip.y, listRect)) {
        float listH = listRect.bottom - listRect.top;
        float contentH = GetContentHeight(totalPages, savedCount);
        bool hasScrollbar = (contentH > listH);
        if (hasScrollbar && ptDip.x >= listRect.right - BookmarkPaneLayout::SCROLLBAR_WIDTH - 2.0f) {
            return BM_HIT_SCROLLBAR;
        }

        float sy = m_scrollY[static_cast<size_t>(m_activeTab)];
        float relY = (ptDip.y - listRect.top) + sy;
        if (relY < 0.0f) return BM_HIT_PANEL;

        if (m_activeTab == BookmarkPaneTab::Thumbnails) {
            uint32_t pageIdx = static_cast<uint32_t>(relY / BookmarkPaneLayout::THUMB_CELL_HEIGHT);
            if (pageIdx < totalPages) {
                outIndex = static_cast<int>(pageIdx);
                return BM_HIT_THUMB_ITEM;
            }
        } else if (m_activeTab == BookmarkPaneTab::Contents) {
            size_t rowIdx = static_cast<size_t>(relY / BookmarkPaneLayout::ROW_HEIGHT);
            if (rowIdx < m_visibleIndices.size()) {
                outIndex = static_cast<int>(rowIdx);
                return BM_HIT_ROW;
            }
        } else if (m_activeTab == BookmarkPaneTab::Saved) {
            size_t rowIdx = static_cast<size_t>(relY / BookmarkPaneLayout::ROW_HEIGHT);
            if (rowIdx < savedCount) {
                outIndex = static_cast<int>(rowIdx);
                D2D1_RECT_F rowRect = BookmarkPaneLayout::GetRowRect(listRect, rowIdx, sy);
                if (DpiUtils::PointInRect(ptDip.x, ptDip.y, BookmarkPaneLayout::GetDeleteBtnRect(rowRect, hasScrollbar))) {
                    return BM_HIT_DELETE_SAVED_BTN;
                }
                return BM_HIT_ROW;
            }
        }
    }

    return BM_HIT_PANEL;
}

BookmarkPaneRenderInfo BookmarkController::BuildRenderInfo(
    const std::vector<BookmarkEntry>* pItems,
    bool isEncryptedUnavailable,
    uint32_t currentPage,
    uint32_t totalPages,
    uintptr_t docIdentity,
    float topOffset
) const {
    BookmarkPaneRenderInfo info;
    info.visible = m_isOpen;
    info.topOffset = topOffset;
    info.showTabSwitcher = m_showTabSwitcher;
    info.activeTab = m_activeTab;
    info.isEncryptedUnavailable = isEncryptedUnavailable;
    info.pItems = pItems;
    info.pVisibleIndices = &m_visibleIndices;
    info.scrollY = m_scrollY[static_cast<size_t>(m_activeTab)];
    info.hoveredVisibleRow = m_hoveredVisibleRow;
    info.hoveredChevron = m_hoveredChevron;
    info.hoveredClose = m_hoveredClose;
    info.hoveredTab = m_hoveredTab;
    info.hoveredAddSaved = m_hoveredAddSaved;
    info.hoveredDeleteSaved = m_hoveredDeleteSaved;
    info.activeItemIndex = (pItems && !pItems->empty())
        ? FindActiveBookmarkIndex(*pItems, currentPage)
        : -1;
    info.currentPage = currentPage;
    info.totalPages = totalPages;
    info.docIdentity = docIdentity;
    return info;
}
