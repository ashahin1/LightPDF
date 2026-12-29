/**
 * @file ui_views.cpp
 * @brief Implementation of Direct2D modular UI drawing routines for tab bar, scrollbar, search toolbar, and modal overlays.
 */

#include "ui_views.hpp"
#include "settings_controller.hpp"
#include "common_utils.hpp"
#include <algorithm>
#include <cmath>
#include <tuple>

namespace UIViews {

namespace {
inline void DrawModalCardChrome(
    ID2D1DeviceContext* ctx,
    float dipWidth,
    float dipHeight,
    const D2D1_RECT_F& card,
    ID2D1Brush* brushBackdrop,
    ID2D1Brush* brushShadow,
    ID2D1Brush* brushCardBg,
    ID2D1Brush* brushBorder,
    float radius = 12.0f,
    float borderWidth = 1.5f,
    float shadowOffset = 6.0f
) {
    if (!ctx) return;
    if (brushBackdrop) {
        ctx->FillRectangle(D2D1::RectF(0.0f, 0.0f, dipWidth, dipHeight), brushBackdrop);
    }
    if (brushShadow) {
        D2D1_RECT_F shadow = D2D1::RectF(card.left + shadowOffset, card.top + shadowOffset, card.right + shadowOffset + 2.0f, card.bottom + shadowOffset + 2.0f);
        ctx->FillRoundedRectangle(D2D1::RoundedRect(shadow, radius, radius), brushShadow);
    }
    if (brushCardBg) {
        ctx->FillRoundedRectangle(D2D1::RoundedRect(card, radius, radius), brushCardBg);
    }
    if (brushBorder) {
        ctx->DrawRoundedRectangle(D2D1::RoundedRect(card, radius, radius), brushBorder, borderWidth);
    }
}
} // namespace

// =========================================================================
// 1. TabStrip View
// =========================================================================
void TabStripView::Render(
    ID2D1DeviceContext* ctx,
    const std::vector<TabRenderInfo>& tabs,
    bool isAddHovered,
    float dipWidth,
    const TabStripResources& res
) {
    if (tabs.size() <= 1 || !ctx) return;

    float barH = 34.0f;

    // 1. Tab Bar Background
    D2D1_RECT_F barRect = D2D1::RectF(0.0f, 0.0f, dipWidth, barH);
    ctx->FillRectangle(barRect, res.brushTabBarBg);

    // 2. Bottom Divider Line
    ctx->DrawLine(
        D2D1::Point2F(0.0f, barH),
        D2D1::Point2F(dipWidth, barH),
        res.brushTabBorder,
        1.0f
    );

    float availW = dipWidth - 44.0f;
    float tabW = std::clamp(availW / (float)tabs.size(), 100.0f, 220.0f);

    for (size_t i = 0; i < tabs.size(); ++i) {
        float tx = (float)i * tabW;
        D2D1_RECT_F tabRect = D2D1::RectF(tx, 3.0f, tx + tabW, barH);

        if (tabs[i].isActive) {
            ctx->FillRectangle(tabRect, res.brushTabActiveBg);

            // Top accent indicator bar
            D2D1_RECT_F accentRect = D2D1::RectF(tx, 1.0f, tx + tabW, 3.0f);
            ctx->FillRectangle(accentRect, res.brushTabAccent);

            // Subtle vertical borders
            ctx->DrawLine(D2D1::Point2F(tx, 3.0f), D2D1::Point2F(tx, barH), res.brushTabBorder, 1.0f);
            ctx->DrawLine(D2D1::Point2F(tx + tabW, 3.0f), D2D1::Point2F(tx + tabW, barH), res.brushTabBorder, 1.0f);
        } else {
            if (tabs[i].isHovered) {
                ctx->FillRectangle(tabRect, res.brushTabHoverBg);
            } else {
                ctx->FillRectangle(tabRect, res.brushTabInactiveBg);
            }
            // Vertical separator between inactive tabs
            ctx->DrawLine(D2D1::Point2F(tx + tabW, 9.0f), D2D1::Point2F(tx + tabW, barH - 9.0f), res.brushTabBorder, 1.0f);
        }

        // Tab Title Text
        D2D1_RECT_F textRect = D2D1::RectF(tx + 12.0f, 4.0f, tx + tabW - 28.0f, barH);
        ID2D1SolidColorBrush* textBrush = tabs[i].isActive ? res.brushTabText : res.brushTabTextInactive;
        const std::wstring& title = tabs[i].title.empty() ? L"Untitled" : tabs[i].title;
        ctx->DrawText(
            title.c_str(),
            (UINT32)title.length(),
            res.textFormatTab,
            textRect,
            textBrush
        );

        // Close Button '×' (U+00D7)
        D2D1_RECT_F closeRect = D2D1::RectF(tx + tabW - 24.0f, 9.0f, tx + tabW - 8.0f, 25.0f);
        if (tabs[i].isCloseHovered) {
            ctx->FillRoundedRectangle(D2D1::RoundedRect(closeRect, 3.0f, 3.0f), res.brushTabCloseHover);
        }
        const wchar_t* closeStr = L"\x00D7";
        ctx->DrawText(
            closeStr,
            1,
            res.textFormatTabClose,
            closeRect,
            tabs[i].isCloseHovered ? res.brushTabText : (tabs[i].isActive ? res.brushTabText : res.brushTabTextInactive)
        );
    }

    // '+' Add Tab button
    float addX = (float)tabs.size() * tabW + 6.0f;
    D2D1_RECT_F addRect = D2D1::RectF(addX, 7.0f, addX + 22.0f, 27.0f);
    if (isAddHovered) {
        ctx->FillRoundedRectangle(D2D1::RoundedRect(addRect, 4.0f, 4.0f), res.brushTabHoverBg);
    }
    const wchar_t* addStr = L"+";
    ctx->DrawText(
        addStr,
        1,
        res.textFormatTabAdd,
        addRect,
        isAddHovered ? res.brushTabText : res.brushTabTextInactive
    );
}

// =========================================================================
// 2. ScrollBar View
// =========================================================================
void ScrollBarView::Render(
    ID2D1DeviceContext* ctx,
    const ScrollbarRenderInfo& scrollbar,
    float dipWidth,
    const ScrollBarResources& res
) {
    if (!scrollbar.visible || scrollbar.alpha <= 0.001f || !ctx) return;

    float width = (scrollbar.isHovered || scrollbar.isDragging) ? 10.0f : 7.0f;
    float x = dipWidth - width - 4.0f;

    // 1. Draw Track
    D2D1_RECT_F trackRect = D2D1::RectF(x, scrollbar.trackY, x + width, scrollbar.trackY + scrollbar.trackH);
    D2D1_ROUNDED_RECT roundedTrack = D2D1::RoundedRect(trackRect, width * 0.5f, width * 0.5f);

    if (res.brushScrollbarTrack) {
        res.brushScrollbarTrack->SetOpacity(scrollbar.alpha * 0.08f);
        ctx->FillRoundedRectangle(roundedTrack, res.brushScrollbarTrack);
    }

    // 2. Draw Thumb
    D2D1_RECT_F thumbRect = D2D1::RectF(x, scrollbar.thumbY, x + width, scrollbar.thumbY + scrollbar.thumbH);
    D2D1_ROUNDED_RECT roundedThumb = D2D1::RoundedRect(thumbRect, width * 0.5f, width * 0.5f);

    ID2D1SolidColorBrush* pThumbBrush = (scrollbar.isDragging || scrollbar.isHovered)
        ? res.brushScrollbarThumbHover
        : res.brushScrollbarThumb;
    if (pThumbBrush) {
        pThumbBrush->SetOpacity(scrollbar.alpha * ((scrollbar.isDragging || scrollbar.isHovered) ? 0.70f : 0.40f));
        ctx->FillRoundedRectangle(roundedThumb, pThumbBrush);
    }

    // 3. Floating Tooltip while dragging: e.g. "Page 14 / 80"
    if (scrollbar.isDragging && scrollbar.totalPages > 0) {
        wchar_t tipText[64];
        swprintf_s(tipText, L"Page %u / %u", scrollbar.hoverPage + 1, scrollbar.totalPages);
        float tipW = 110.0f;
        float tipH = 26.0f;
        float tipX = x - tipW - 10.0f;
        float tipY = std::clamp(scrollbar.thumbY + (scrollbar.thumbH - tipH) * 0.5f, scrollbar.trackY, scrollbar.trackY + scrollbar.trackH - tipH);

        D2D1_RECT_F tipRect = D2D1::RectF(tipX, tipY, tipX + tipW, tipY + tipH);
        D2D1_ROUNDED_RECT roundedTip = D2D1::RoundedRect(tipRect, 6.0f, 6.0f);

        ctx->FillRoundedRectangle(roundedTip, res.brushHudBg);
        ctx->DrawRoundedRectangle(roundedTip, res.brushHudBorder, 1.0f);
        ctx->DrawText(
            tipText,
            (UINT32)wcslen(tipText),
            res.textFormatHud,
            tipRect,
            res.brushHudText
        );
    }
}

// =========================================================================
// 3. GoToPage Overlay View
// =========================================================================
void GoToPageOverlayView::Render(
    ID2D1DeviceContext* ctx,
    const std::wstring& buffer,
    uint32_t totalPages,
    float dipWidth,
    float dipHeight,
    const GoToPageOverlayResources& res
) {
    if (!ctx) return;

    // 1. Dim background
    D2D1_RECT_F backdropRect = D2D1::RectF(0.0f, 0.0f, dipWidth, dipHeight);
    ctx->FillRectangle(backdropRect, res.brushHelpBackdrop);

    // 2. Centered Card
    float cardW = 320.0f;
    float cardH = 150.0f;
    float cardX = (dipWidth - cardW) * 0.5f;
    float cardY = (dipHeight - cardH) * 0.5f;

    D2D1_RECT_F cardRect = D2D1::RectF(cardX, cardY, cardX + cardW, cardY + cardH);
    D2D1_ROUNDED_RECT roundedCard = D2D1::RoundedRect(cardRect, 12.0f, 12.0f);

    // Drop shadow
    D2D1_RECT_F cardShadow = D2D1::RectF(cardX + 4.0f, cardY + 4.0f, cardX + cardW + 6.0f, cardY + cardH + 6.0f);
    ctx->FillRoundedRectangle(D2D1::RoundedRect(cardShadow, 12.0f, 12.0f), res.brushPageShadow);

    // Card background & cyan accent border
    ctx->FillRoundedRectangle(roundedCard, res.brushHelpCardBg);
    ctx->DrawRoundedRectangle(roundedCard, res.brushTabAccent, 1.5f);

    // Title: "Go to Page"
    D2D1_RECT_F titleRect = D2D1::RectF(cardX, cardY + 14.0f, cardX + cardW, cardY + 36.0f);
    const wchar_t* titleStr = L"Go to Page";
    ctx->DrawText(titleStr, (UINT32)wcslen(titleStr), res.textFormatHelpTitle, titleRect, res.brushHudText);

    // Input Box in center
    float boxW = 200.0f;
    float boxH = 42.0f;
    float boxX = cardX + (cardW - boxW) * 0.5f;
    float boxY = cardY + 46.0f;

    D2D1_RECT_F boxRect = D2D1::RectF(boxX, boxY, boxX + boxW, boxY + boxH);
    D2D1_ROUNDED_RECT roundedBox = D2D1::RoundedRect(boxRect, 6.0f, 6.0f);
    ctx->FillRoundedRectangle(roundedBox, res.brushGoToPageBox);
    ctx->DrawRoundedRectangle(roundedBox, res.brushTabBorder, 1.0f);

    // Display string: e.g. "42|  / 150"
    wchar_t displayText[64];
    if (buffer.empty()) {
        if (totalPages > 0) swprintf_s(displayText, L"|  / %u", totalPages);
        else swprintf_s(displayText, L"|");
    } else {
        if (totalPages > 0) swprintf_s(displayText, L"%s|  / %u", buffer.c_str(), totalPages);
        else swprintf_s(displayText, L"%s|", buffer.c_str());
    }

    ctx->DrawText(
        displayText,
        (UINT32)wcslen(displayText),
        res.textFormatGoToPageInput,
        boxRect,
        res.brushHudText
    );

    // Subtitle / Hint: "Press Enter to jump • Esc to cancel"
    D2D1_RECT_F subRect = D2D1::RectF(cardX, cardY + 104.0f, cardX + cardW, cardY + 130.0f);
    const wchar_t* subStr = L"Enter to jump  \x2022  Esc to cancel";
    ctx->DrawText(subStr, (UINT32)wcslen(subStr), res.textFormatHelpSub, subRect, res.brushHelpSubText);
}

// =========================================================================
// 4. SearchBar View
// =========================================================================
void SearchBarView::Render(
    ID2D1DeviceContext* ctx,
    IDWriteFactory* dwriteFactory,
    const SearchBarRenderInfo& searchBar,
    float dipWidth,
    const SearchBarResources& res,
    SearchBarCache& cache
) {
    if (!searchBar.visible || !ctx) return;

    D2D1_RECT_F barRect = SearchBarLayout::GetBarRect(dipWidth, searchBar.hasTabs);

    // Drop shadow
    D2D1_RECT_F shadowRect = D2D1::RectF(barRect.left + 3.0f, barRect.top + 3.0f, barRect.right + 4.0f, barRect.bottom + 4.0f);
    ctx->FillRoundedRectangle(D2D1::RoundedRect(shadowRect, 6.0f, 6.0f), res.brushPageShadow);

    // Search Bar Card Background & Border
    D2D1_ROUNDED_RECT roundedBar = D2D1::RoundedRect(barRect, 6.0f, 6.0f);
    ctx->FillRoundedRectangle(roundedBar, res.brushHudBg);
    ctx->DrawRoundedRectangle(roundedBar, res.brushHudBorder, 1.0f);

    // 1. Search Query Input Area
    D2D1_RECT_F inputRect = SearchBarLayout::GetInputRect(barRect);
    if (searchBar.query.empty()) {
        const wchar_t* placeholder = L"Find in document...";
        ctx->DrawText(
            placeholder,
            (UINT32)wcslen(placeholder),
            res.textFormatSearchInput,
            inputRect,
            res.brushTabTextInactive
        );
    } else {
        bool hasArabic = false;
        for (wchar_t ch : searchBar.query) {
            if ((ch >= 0x0600 && ch <= 0x06FF) || (ch >= 0xFB50 && ch <= 0xFEFF)) {
                hasArabic = true;
                break;
            }
        }

        if (hasArabic && dwriteFactory) {
            float boxW = inputRect.right - inputRect.left;
            float boxH = inputRect.bottom - inputRect.top;
            if (!cache.layout || cache.query != searchBar.query ||
                std::abs(cache.layoutW - boxW) > 1.0f || std::abs(cache.layoutH - boxH) > 1.0f) {
                cache.layout.Reset();
                cache.query = searchBar.query;
                cache.layoutW = boxW;
                cache.layoutH = boxH;
                cache.caretX = 0;
                if (SUCCEEDED(dwriteFactory->CreateTextLayout(
                    searchBar.query.c_str(),
                    (UINT32)searchBar.query.length(),
                    res.textFormatSearchInput,
                    boxW,
                    boxH,
                    &cache.layout))) {
                    DWRITE_HIT_TEST_METRICS htm = {};
                    FLOAT caretY = 0;
                    cache.layout->HitTestTextPosition((UINT32)searchBar.query.length(), FALSE, &cache.caretX, &caretY, &htm);
                }
            }

            if (cache.layout) {
                ctx->DrawTextLayout(
                    D2D1::Point2F(inputRect.left, inputRect.top),
                    cache.layout.Get(),
                    res.brushHudText
                );
                float cx = inputRect.left + cache.caretX;
                if (cx >= inputRect.left && cx <= inputRect.right) {
                    ctx->DrawLine(
                        D2D1::Point2F(cx, inputRect.top + 3.0f),
                        D2D1::Point2F(cx, inputRect.bottom - 3.0f),
                        res.brushHudText,
                        1.5f
                    );
                }
            }
        } else {
            std::wstring queryWithCursor = searchBar.query + L"|";
            ctx->DrawText(
                queryWithCursor.c_str(),
                (UINT32)queryWithCursor.length(),
                res.textFormatSearchInput,
                inputRect,
                res.brushHudText
            );
        }
    }

    // 2. Match Count Badge
    D2D1_RECT_F badgeRect = SearchBarLayout::GetBadgeRect(barRect);
    if (searchBar.isSearching) {
        const wchar_t* searchingStr = L"Searching...";
        ctx->DrawText(
            searchingStr,
            (UINT32)wcslen(searchingStr),
            res.textFormatSearchBadge,
            badgeRect,
            res.brushHelpKeyText
        );
    } else if (!searchBar.query.empty() && !searchBar.isDebouncing) {
        wchar_t badgeText[64];
        if (searchBar.totalMatches == 0) {
            swprintf_s(badgeText, L"0 / 0");
            ctx->DrawText(
                badgeText,
                (UINT32)wcslen(badgeText),
                res.textFormatSearchBadge,
                badgeRect,
                res.brushTabTextInactive
            );
        } else {
            swprintf_s(badgeText, L"%u of %u", searchBar.activeMatch, searchBar.totalMatches);
            ctx->DrawText(
                badgeText,
                (UINT32)wcslen(badgeText),
                res.textFormatSearchBadge,
                badgeRect,
                res.brushHelpKeyText
            );
        }
    }

    // 3. Subtle Vertical Separator
    float sepX = barRect.left + 227.0f;
    ctx->DrawLine(
        D2D1::Point2F(sepX, barRect.top + 7.0f),
        D2D1::Point2F(sepX, barRect.bottom - 7.0f),
        res.brushHudBorder,
        1.0f
    );

    // 4. Previous Button (▲)
    D2D1_RECT_F prevRect = SearchBarLayout::GetPrevBtnRect(barRect);
    if (searchBar.isPrevHovered) {
        ctx->FillRoundedRectangle(D2D1::RoundedRect(prevRect, 4.0f, 4.0f), res.brushSearchBtnBg);
    }
    const wchar_t* prevIcon = L"\x25B2";
    ctx->DrawText(
        prevIcon,
        1,
        res.textFormatSearchBtn,
        prevRect,
        searchBar.isPrevHovered ? res.brushHudText : res.brushTabTextInactive
    );

    // 5. Next Button (▼)
    D2D1_RECT_F nextRect = SearchBarLayout::GetNextBtnRect(barRect);
    if (searchBar.isNextHovered) {
        ctx->FillRoundedRectangle(D2D1::RoundedRect(nextRect, 4.0f, 4.0f), res.brushSearchBtnBg);
    }
    const wchar_t* nextIcon = L"\x25BC";
    ctx->DrawText(
        nextIcon,
        1,
        res.textFormatSearchBtn,
        nextRect,
        searchBar.isNextHovered ? res.brushHudText : res.brushTabTextInactive
    );

    // 6. Match Case Button (Aa)
    D2D1_RECT_F caseRect = SearchBarLayout::GetCaseBtnRect(barRect);
    if (searchBar.matchCase) {
        ctx->FillRoundedRectangle(D2D1::RoundedRect(caseRect, 4.0f, 4.0f), res.brushSearchBtnActive);
        ctx->DrawRoundedRectangle(D2D1::RoundedRect(caseRect, 4.0f, 4.0f), res.brushTabAccent, 1.0f);
    } else if (searchBar.isCaseHovered) {
        ctx->FillRoundedRectangle(D2D1::RoundedRect(caseRect, 4.0f, 4.0f), res.brushSearchBtnBg);
    }
    const wchar_t* caseText = L"Aa";
    ctx->DrawText(
        caseText,
        2,
        res.textFormatSearchBtn,
        caseRect,
        searchBar.matchCase ? res.brushHelpKeyText : (searchBar.isCaseHovered ? res.brushHudText : res.brushTabTextInactive)
    );

    // 7. OCR Toggle Button (OCR)
    D2D1_RECT_F ocrRect = SearchBarLayout::GetOcrBtnRect(barRect);
    if (searchBar.ocrEnabled) {
        ctx->FillRoundedRectangle(D2D1::RoundedRect(ocrRect, 4.0f, 4.0f), res.brushSearchBtnActive);
        ctx->DrawRoundedRectangle(D2D1::RoundedRect(ocrRect, 4.0f, 4.0f), res.brushTabAccent, 1.0f);
    } else if (searchBar.isOcrHovered) {
        ctx->FillRoundedRectangle(D2D1::RoundedRect(ocrRect, 4.0f, 4.0f), res.brushSearchBtnBg);
    }
    const wchar_t* ocrText = L"OCR";
    ctx->DrawText(
        ocrText,
        3,
        res.textFormatSearchBtn,
        ocrRect,
        searchBar.ocrEnabled ? res.brushHelpKeyText : (searchBar.isOcrHovered ? res.brushHudText : res.brushTabTextInactive)
    );

    // 8. Close Button (✕)
    D2D1_RECT_F closeRect = SearchBarLayout::GetCloseBtnRect(barRect);
    if (searchBar.isCloseHovered) {
        ctx->FillRoundedRectangle(D2D1::RoundedRect(closeRect, 4.0f, 4.0f), res.brushTabCloseHover);
    }
    const wchar_t* closeIcon = L"\x2715";
    ctx->DrawText(
        closeIcon,
        1,
        res.textFormatSearchBtn,
        closeRect,
        searchBar.isCloseHovered ? res.brushHudText : res.brushTabTextInactive
    );
}

// =========================================================================
// 5. HelpOverlay View
// =========================================================================
int HelpOverlayView::HitTest(POINT pt, UINT width, UINT height, float dpi) {
    float dipScale = DpiUtils::Scale(dpi);
    D2D1_POINT_2F ptDip = DpiUtils::ToDip(pt, dpi);
    float dipWidth = (float)width * dipScale;
    float dipHeight = (float)height * dipScale;

    D2D1_RECT_F card = HelpOverlayLayout::GetCardRect(dipWidth, dipHeight);
    if (DpiUtils::PointInRect(ptDip.x, ptDip.y, HelpOverlayLayout::GetCloseBtnRect(card))) {
        return 100; // Close button
    }

    for (int i = 0; i < 5; ++i) {
        if (DpiUtils::PointInRect(ptDip.x, ptDip.y, HelpOverlayLayout::GetCategoryTabRect(card, i))) {
            return i; // Category tab 0..4
        }
    }

    if (DpiUtils::PointInRect(ptDip.x, ptDip.y, card)) {
        return 999; // Inside card body
    }

    return -1; // Outside card (backdrop)
}

void HelpOverlayView::Render(
    ID2D1DeviceContext* ctx,
    const HelpOverlayRenderInfo& help,
    float dipWidth,
    float dipHeight,
    const HelpOverlayResources& res
) {
    if (!ctx) return;

    D2D1_RECT_F card = HelpOverlayLayout::GetCardRect(dipWidth, dipHeight);
    DrawModalCardChrome(ctx, dipWidth, dipHeight, card, res.brushHelpBackdrop, res.brushPageShadow, res.brushHelpCardBg, res.brushHelpCardBorder);

    // 3. Header: Title and Close Button [×]
    D2D1_RECT_F titleRect = D2D1::RectF(card.left, card.top + 14.0f, card.right, card.top + 38.0f);
    const wchar_t* titleStr = L"Keyboard & Mouse Shortcuts";
    ctx->DrawText(titleStr, (UINT32)wcslen(titleStr), res.textFormatHelpTitle, titleRect, res.brushHudText);

    // Close Button [×]
    D2D1_RECT_F closeRect = HelpOverlayLayout::GetCloseBtnRect(card);
    if (help.hoveredClose == 1) {
        ctx->FillRoundedRectangle(D2D1::RoundedRect(closeRect, 4.0f, 4.0f), res.brushTabCloseHover);
    }
    const wchar_t* closeGlyph = L"\x00D7";
    ctx->DrawText(
        closeGlyph,
        1,
        res.textFormatTabClose,
        closeRect,
        (help.hoveredClose == 1) ? res.brushHudText : res.brushHelpSubText
    );

    // 4. Category Tabs
    static const wchar_t* tabLabels[5] = {
        L"All (42)",
        L"Navigation (11)",
        L"Zoom & View (10)",
        L"Tabs & Files (10)",
        L"Search & Tools (11)"
    };

    for (int i = 0; i < 5; ++i) {
        D2D1_RECT_F tabRect = HelpOverlayLayout::GetCategoryTabRect(card, i);
        D2D1_ROUNDED_RECT rTab = D2D1::RoundedRect(tabRect, 4.0f, 4.0f);

        if (help.activeCategory == i) {
            // Active tab pill
            ctx->FillRoundedRectangle(rTab, res.brushSearchBtnActive);
            ctx->DrawRoundedRectangle(rTab, res.brushTabAccent, 1.0f);
            ctx->DrawText(
                tabLabels[i],
                (UINT32)wcslen(tabLabels[i]),
                res.textFormatSearchBtn,
                tabRect,
                res.brushHudText
            );
        } else if (help.hoveredCategory == i) {
            // Hovered inactive tab
            ctx->FillRoundedRectangle(rTab, res.brushTabHoverBg);
            ctx->DrawText(
                tabLabels[i],
                (UINT32)wcslen(tabLabels[i]),
                res.textFormatSearchBtn,
                tabRect,
                res.brushHudText
            );
        } else {
            // Inactive tab
            ctx->DrawText(
                tabLabels[i],
                (UINT32)wcslen(tabLabels[i]),
                res.textFormatSearchBtn,
                tabRect,
                res.brushTabTextInactive
            );
        }
    }

    // Divider line under tabs
    ctx->DrawLine(
        D2D1::Point2F(card.left + 24.0f, card.top + 78.0f),
        D2D1::Point2F(card.right - 24.0f, card.top + 78.0f),
        res.brushHelpCardBorder,
        1.0f
    );

    // Shortcuts Data Categorized
    struct ShortcutItem {
        const wchar_t* key;
        const wchar_t* desc;
    };

    static const ShortcutItem navItems[] = {
        { L"PgDn / Space",          L"Advance to next page" },
        { L"PgUp / Shift+Space",    L"Go to previous page" },
        { L"Right / Left Arrow",    L"Next / Previous page" },
        { L"Alt + \x2190 / \x2192", L"Back / Forward link history" },
        { L"Home / End",            L"Jump to first / last page" },
        { L"Ctrl + B / Shift+B",    L"Bookmarks / Page Thumbnails pane" },
        { L"Mouse Wheel",           L"Scroll page vertically" },
        { L"Middle Drag / Space",   L"Smooth pan / drag document" },
        { L"H",                     L"Hand Tool (toggle drag pan)" },
        { L"V / S",                 L"Text Selection Tool" },
        { L"1 .. 9",                L"Open recent document (when shown)" }
    };

    static const ShortcutItem zoomItems[] = {
        { L"Ctrl + Wheel / +/-",    L"Zoom in / out centered on cursor" },
        { L"Ctrl + 0",              L"Fit full page to window" },
        { L"Ctrl + 1",              L"Actual size (100% zoom)" },
        { L"Ctrl + 2",              L"Fit page width to window" },
        { L"Ctrl + 3",              L"Toggle continuous vertical scroll" },
        { L"Double Click",          L"Fit Page / Fit Width" },
        { L"F11",                   L"Toggle borderless fullscreen" },
        { L"Scrollbar Drag",        L"Scrub through document pages" },
        { L"R / Shift + R",         L"Rotate page 90\x00B0 CW / CCW" },
        { L"Ctrl + Shift + R",      L"Rotate all pages 90\x00B0 CW" }
    };

    static const ShortcutItem tabItems[] = {
        { L"Ctrl + O / Ctrl + T",   L"Open PDF document in new tab" },
        { L"Ctrl + Shift + T",      L"Reopen last closed tab" },
        { L"Ctrl + H",              L"Recent Documents Switcher" },
        { L"Ctrl + S / Shift+S",    L"Save As / Bake OCR / Unlock PDF" },
        { L"Ctrl + W",              L"Close active tab" },
        { L"Ctrl + Tab",            L"Switch to next tab" },
        { L"Ctrl + Shift+Tab",      L"Switch to previous tab" },
        { L"Alt + 1..9",            L"Jump directly to tab 1 through 9" },
        { L"Middle Click Tab",      L"Close clicked tab" },
        { L"Drag & Drop",           L"Open dropped PDF files as tabs" }
    };

    static const ShortcutItem toolItems[] = {
        { L"Ctrl + F",              L"Find text in document (search)" },
        { L"F3 / Shift + F3",       L"Next / previous search match" },
        { L"Ctrl + R",              L"Read Aloud (toggle speech)" },
        { L"Ctrl + [ / ]",          L"Speech rate (slower / faster)" },
        { L"L / C",                 L"Laser pointer (toggle / color)" },
        { L"Ctrl + C",              L"Copy selected text to clipboard" },
        { L"D / Double-Click",      L"Offline English-Arabic Dictionary" },
        { L"Ctrl + I",              L"Cycle page theme (Night / Sepia)" },
        { L"Ctrl + G / Ctrl + D",   L"Go to page / Document properties" },
        { L"Ctrl + P",              L"Print Preview & Print document" },
        { L"Ctrl + ,",              L"Options & Preferences dialog" }
    };

    if (help.activeCategory == 0) {
        // Mode 0: All shortcuts in balanced 2-column layout
        float col1Left = card.left + 24.0f;
        float divX = card.left + 424.0f;
        float col2Left = card.left + 438.0f;
        float keyColW = 168.0f;
        float gap = 10.0f;
        float descColW = 210.0f;
        float rowH = 19.5f;
        float headerH = 18.0f;

        // Vertical divider line between columns (anchored dynamically)
        ctx->DrawLine(
            D2D1::Point2F(divX, card.top + 84.0f),
            D2D1::Point2F(divX, card.bottom - 48.0f),
            res.brushTabBorder,
            1.0f
        );

        auto drawSection = [&](float colX, float startY, const wchar_t* title, const ShortcutItem* items, size_t count) -> float {
            D2D1_RECT_F headRect = D2D1::RectF(colX, startY, colX + 382.0f, startY + headerH);
            ctx->DrawText(title, (UINT32)wcslen(title), res.textFormatHelpSection, headRect, res.brushPropsAccent);

            float y = startY + headerH + 3.0f;
            for (size_t i = 0; i < count; ++i) {
                D2D1_RECT_F keyRect = D2D1::RectF(colX, y, colX + keyColW, y + rowH);
                D2D1_RECT_F descRect = D2D1::RectF(colX + keyColW + gap, y, colX + keyColW + gap + descColW, y + rowH);

                ctx->DrawText(items[i].key, (UINT32)wcslen(items[i].key), res.textFormatHelpColKey, keyRect, res.brushHelpKeyText);
                ctx->DrawText(items[i].desc, (UINT32)wcslen(items[i].desc), res.textFormatHelpColDesc, descRect, res.brushHelpDescText);
                y += rowH;
            }
            return y;
        };

        // Left Column: Navigation (10) + Tabs & Files (10)
        float curY1 = drawSection(col1Left, card.top + 86.0f, L"NAVIGATION", navItems, sizeof(navItems) / sizeof(navItems[0]));
        drawSection(col1Left, curY1 + 10.0f, L"TABS & FILES", tabItems, sizeof(tabItems) / sizeof(tabItems[0]));

        // Right Column: Zoom & View (10) + Search & Tools (11)
        float curY2 = drawSection(col2Left, card.top + 86.0f, L"ZOOM & VIEW", zoomItems, sizeof(zoomItems) / sizeof(zoomItems[0]));
        drawSection(col2Left, curY2 + 10.0f, L"SEARCH & TOOLS", toolItems, sizeof(toolItems) / sizeof(toolItems[0]));
    } else {
        // Modes 1..4: Single category view with spacious row badges
        const ShortcutItem* catItems = nullptr;
        size_t catCount = 0;

        switch (help.activeCategory) {
        case 1:
            catItems = navItems;
            catCount = sizeof(navItems) / sizeof(navItems[0]);
            break;
        case 2:
            catItems = zoomItems;
            catCount = sizeof(zoomItems) / sizeof(zoomItems[0]);
            break;
        case 3:
            catItems = tabItems;
            catCount = sizeof(tabItems) / sizeof(tabItems[0]);
            break;
        case 4:
            catItems = toolItems;
            catCount = sizeof(toolItems) / sizeof(toolItems[0]);
            break;
        }

        if (catItems && catCount > 0) {
            float startY = card.top + 90.0f;
            float availH = (card.bottom - 50.0f) - startY;
            float rowH = (std::min)(36.0f, availH / (float)catCount);
            float rowW = card.right - card.left - 48.0f;

            for (size_t i = 0; i < catCount; ++i) {
                float y = startY + (float)i * rowH;

                // Subtle alternating row background
                if (i % 2 == 1) {
                    D2D1_RECT_F altRect = D2D1::RectF(card.left + 24.0f, y, card.left + 24.0f + rowW, y + rowH - 4.0f);
                    ctx->FillRoundedRectangle(D2D1::RoundedRect(altRect, 4.0f, 4.0f), res.brushHelpRowAlt);
                }

                // Keycap badge
                float keycapX = card.left + 32.0f;
                float keycapW = 210.0f;
                float keycapH = 26.0f;
                float keycapY = y + (rowH - keycapH) * 0.5f;
                D2D1_RECT_F keycapRect = D2D1::RectF(keycapX, keycapY, keycapX + keycapW, keycapY + keycapH);
                D2D1_ROUNDED_RECT rKeycap = D2D1::RoundedRect(keycapRect, 4.0f, 4.0f);

                ctx->FillRoundedRectangle(rKeycap, res.brushHelpKeycapBg);
                ctx->DrawRoundedRectangle(rKeycap, res.brushHelpKeycapBorder, 1.0f);

                ctx->DrawText(
                    catItems[i].key,
                    (UINT32)wcslen(catItems[i].key),
                    res.textFormatHelpSingleKey,
                    keycapRect,
                    res.brushHelpKeyText
                );

                // Description
                float descX = keycapX + keycapW + 20.0f;
                float descW = card.right - 32.0f - descX;
                D2D1_RECT_F descRect = D2D1::RectF(descX, keycapY, descX + descW, keycapY + keycapH);

                ctx->DrawText(
                    catItems[i].desc,
                    (UINT32)wcslen(catItems[i].desc),
                    res.textFormatHelpSingleDesc,
                    descRect,
                    res.brushHelpDescText
                );
            }
        }
    }

    // 5. Footer: Divider line and Keyboard Hints (anchored dynamically to card bottom)
    float footerLineY = card.bottom - 44.0f;
    float footerTextY = card.bottom - 36.0f;

    ctx->DrawLine(
        D2D1::Point2F(card.left + 24.0f, footerLineY),
        D2D1::Point2F(card.right - 24.0f, footerLineY),
        res.brushHelpCardBorder,
        1.0f
    );

    D2D1_RECT_F footLeftRect = D2D1::RectF(card.left + 24.0f, footerTextY, card.left + 420.0f, footerTextY + 22.0f);
    const wchar_t* footLeftStr = L"Switch tabs: 1\x2013\x0035, Tab / Shift+Tab, or \x2190 \x2192";
    ctx->DrawText(footLeftStr, (UINT32)wcslen(footLeftStr), res.textFormatHelpFooterLeft, footLeftRect, res.brushHelpSubText);

    D2D1_RECT_F footRightRect = D2D1::RectF(card.right - 240.0f, footerTextY, card.right - 24.0f, footerTextY + 22.0f);
    const wchar_t* footRightStr = L"Press Esc or F1 to close";
    ctx->DrawText(footRightStr, (UINT32)wcslen(footRightStr), res.textFormatHelpFooterRight, footRightRect, res.brushHelpSubText);
}

// =========================================================================
// 6. DocProperties View
// =========================================================================
int DocPropertiesView::HitTest(POINT pt, UINT width, UINT height, float dpi) {
    float dipScale = DpiUtils::Scale(dpi);
    D2D1_POINT_2F ptDip = DpiUtils::ToDip(pt, dpi);
    float dipWidth = (float)width * dipScale;
    float dipHeight = (float)height * dipScale;

    D2D1_RECT_F card = DocumentPropertiesLayout::GetCardRect(dipWidth, dipHeight);
    if (DpiUtils::PointInRect(ptDip.x, ptDip.y, DocumentPropertiesLayout::GetCloseBtnRect(card))) return 1;
    if (DpiUtils::PointInRect(ptDip.x, ptDip.y, DocumentPropertiesLayout::GetCopyBtnRect(card))) return 2;
    if (DpiUtils::PointInRect(ptDip.x, ptDip.y, DocumentPropertiesLayout::GetOkBtnRect(card))) return 3;
    if (DpiUtils::PointInRect(ptDip.x, ptDip.y, card)) return 0;
    return -1;
}

void DocPropertiesView::Render(
    ID2D1DeviceContext* ctx,
    const DocumentPropertiesRenderInfo& props,
    float dipWidth,
    float dipHeight,
    const DocPropertiesResources& res
) {
    if (!ctx) return;

    D2D1_RECT_F card = DocumentPropertiesLayout::GetCardRect(dipWidth, dipHeight);
    DrawModalCardChrome(ctx, dipWidth, dipHeight, card, res.brushHelpBackdrop, res.brushPageShadow, res.brushHelpCardBg, res.brushHelpCardBorder);

    // 3. Header
    D2D1_RECT_F titleRect = D2D1::RectF(card.left + 24.0f, card.top + 16.0f, card.right - 50.0f, card.top + 42.0f);
    const wchar_t* titleText = L"Document Properties";
    ctx->DrawText(titleText, (UINT32)wcslen(titleText), res.textFormatHelpTitle, titleRect, res.brushHudText);

    // Close button [×]
    D2D1_RECT_F closeRect = DocumentPropertiesLayout::GetCloseBtnRect(card);
    if (props.hoveredBtn == 1) {
        ctx->FillRoundedRectangle(D2D1::RoundedRect(closeRect, 4.0f, 4.0f), res.brushPropsSecBtnHover);
    }
    const wchar_t* closeGlyph = L"\x00D7";
    ctx->DrawText(closeGlyph, 1, res.textFormatTabClose, closeRect, (props.hoveredBtn == 1) ? res.brushHudText : res.brushHelpSubText);

    // Header divider line
    ctx->DrawLine(
        D2D1::Point2F(card.left + 24.0f, card.top + 48.0f),
        D2D1::Point2F(card.right - 24.0f, card.top + 48.0f),
        res.brushHelpCardBorder,
        1.0f
    );

    // 4. Section 1: Document Information
    D2D1_RECT_F sec1Rect = D2D1::RectF(card.left + 24.0f, card.top + 56.0f, card.right - 24.0f, card.top + 78.0f);
    const wchar_t* sec1Title = L"Document Information";
    ctx->DrawText(sec1Title, (UINT32)wcslen(sec1Title), res.textFormatPropsSection, sec1Rect, res.brushPropsAccent);

    struct FieldPair {
        const wchar_t* label;
        const std::wstring& value;
    };

    FieldPair sec1Fields[] = {
        { L"Title:",    props.title },
        { L"Author:",   props.author },
        { L"Subject:",  props.subject },
        { L"Keywords:", props.keywords },
        { L"Creator:",  props.creator },
        { L"Producer:", props.producer }
    };

    float y0 = card.top + 84.0f;
    float rowH = 28.0f;
    float labelW = 96.0f;
    float gap = 14.0f;

    for (int i = 0; i < 6; ++i) {
        float rowY = y0 + i * rowH;
        D2D1_RECT_F lRect = D2D1::RectF(card.left + 24.0f, rowY, card.left + 24.0f + labelW, rowY + rowH);
        D2D1_RECT_F vRect = D2D1::RectF(card.left + 24.0f + labelW + gap, rowY, card.right - 24.0f, rowY + rowH);

        ctx->DrawText(sec1Fields[i].label, (UINT32)wcslen(sec1Fields[i].label), res.textFormatPropsLabel, lRect, res.brushHelpSubText);
        
        ID2D1SolidColorBrush* valBrush = (sec1Fields[i].value == L"—") ? res.brushHelpSubText : res.brushHudText;
        ctx->DrawText(sec1Fields[i].value.c_str(), (UINT32)sec1Fields[i].value.size(), res.textFormatTab, vRect, valBrush);
    }

    // Divider between sections
    ctx->DrawLine(
        D2D1::Point2F(card.left + 24.0f, card.top + 262.0f),
        D2D1::Point2F(card.right - 24.0f, card.top + 262.0f),
        res.brushHelpCardBorder,
        1.0f
    );

    // 5. Section 2: File & Page Details
    D2D1_RECT_F sec2Rect = D2D1::RectF(card.left + 24.0f, card.top + 270.0f, card.right - 24.0f, card.top + 292.0f);
    const wchar_t* sec2Title = L"File & Page Details";
    ctx->DrawText(sec2Title, (UINT32)wcslen(sec2Title), res.textFormatPropsSection, sec2Rect, res.brushPropsAccent);

    FieldPair sec2Fields[] = {
        { L"Total Pages:", props.totalPages },
        { L"File Size:",   props.fileSize },
        { L"PDF Format:",  props.pdfFormat },
        { L"Page Size:",   props.pageSize },
        { L"Created:",     props.created },
        { L"Modified:",    props.modified }
    };

    float y1 = card.top + 298.0f;
    for (int i = 0; i < 6; ++i) {
        float rowY = y1 + i * rowH;
        D2D1_RECT_F lRect = D2D1::RectF(card.left + 24.0f, rowY, card.left + 24.0f + labelW, rowY + rowH);
        D2D1_RECT_F vRect = D2D1::RectF(card.left + 24.0f + labelW + gap, rowY, card.right - 24.0f, rowY + rowH);

        ctx->DrawText(sec2Fields[i].label, (UINT32)wcslen(sec2Fields[i].label), res.textFormatPropsLabel, lRect, res.brushHelpSubText);

        ID2D1SolidColorBrush* valBrush = (sec2Fields[i].value == L"—") ? res.brushHelpSubText : res.brushHudText;
        ctx->DrawText(sec2Fields[i].value.c_str(), (UINT32)sec2Fields[i].value.size(), res.textFormatTab, vRect, valBrush);
    }

    // Footer divider line
    ctx->DrawLine(
        D2D1::Point2F(card.left + 24.0f, card.top + 480.0f),
        D2D1::Point2F(card.right - 24.0f, card.top + 480.0f),
        res.brushHelpCardBorder,
        1.0f
    );

    // 6. Buttons
    D2D1_RECT_F copyRect = DocumentPropertiesLayout::GetCopyBtnRect(card);
    D2D1_RECT_F okRect = DocumentPropertiesLayout::GetOkBtnRect(card);

    // Copy All button
    ID2D1SolidColorBrush* copyBg = (props.hoveredBtn == 2) ? res.brushPropsSecBtnHover : res.brushPropsSecBtn;
    ctx->FillRoundedRectangle(D2D1::RoundedRect(copyRect, 6.0f, 6.0f), copyBg);
    ctx->DrawRoundedRectangle(D2D1::RoundedRect(copyRect, 6.0f, 6.0f), res.brushHelpCardBorder, 1.0f);

    if (props.copyFeedback) {
        const wchar_t* copiedText = L"Copied!";
        ctx->DrawText(copiedText, (UINT32)wcslen(copiedText), res.textFormatTabClose, copyRect, res.brushPropsSuccess);
    } else {
        const wchar_t* copyText = L"Copy All";
        ctx->DrawText(copyText, (UINT32)wcslen(copyText), res.textFormatTabClose, copyRect, res.brushHudText);
    }

    // OK button
    ID2D1SolidColorBrush* okBg = (props.hoveredBtn == 3) ? res.brushPropsBtnHover : res.brushPropsBtn;
    ctx->FillRoundedRectangle(D2D1::RoundedRect(okRect, 6.0f, 6.0f), okBg);

    const wchar_t* okText = L"OK";
    ctx->DrawText(okText, (UINT32)wcslen(okText), res.textFormatTabClose, okRect, res.brushPageBg);
}

// =========================================================================
// 7. DictionaryCard View
// =========================================================================
void DictionaryCardView::Render(
    ID2D1DeviceContext* ctx,
    IDWriteFactory* dwriteFactory,
    const DictionaryCardRenderInfo& dictCard,
    float dipWidth,
    float dipHeight,
    float topOffset,
    const DictionaryCardResources& res
) {
    if (!ctx || !dictCard.visible) return;

    float maxDefWidth = DictionaryCardLayout::WIDTH - 32.0f;
    float defHeight = 36.0f;

    // Measure definition text layout height dynamically
    Microsoft::WRL::ComPtr<IDWriteTextLayout> defLayout;
    if (dwriteFactory && !dictCard.definition.empty()) {
        HRESULT hr = dwriteFactory->CreateTextLayout(
            dictCard.definition.c_str(),
            (UINT32)dictCard.definition.length(),
            res.textFormatDictDef,
            maxDefWidth,
            1000.0f,
            &defLayout
        );
        if (SUCCEEDED(hr) && defLayout) {
            // Check for Arabic characters to set BiDi RTL reading direction
            bool hasArabic = false;
            for (wchar_t ch : dictCard.definition) {
                if (ch >= 0x0600 && ch <= 0x06FF) {
                    hasArabic = true;
                    break;
                }
            }
            if (hasArabic) {
                defLayout->SetReadingDirection(DWRITE_READING_DIRECTION_RIGHT_TO_LEFT);
                defLayout->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
            }

            DWRITE_TEXT_METRICS tm;
            if (SUCCEEDED(defLayout->GetMetrics(&tm))) {
                defHeight = (std::max)(28.0f, tm.height);
            }
        }
    }

    // Position the card container
    D2D1_RECT_F card = DictionaryCardLayout::CalculateCardRect(
        dictCard.anchorRect, defHeight, dipWidth, dipHeight, topOffset
    );

    // Drop shadow
    D2D1_RECT_F shadowRect = D2D1::RectF(card.left + 4.0f, card.top + 4.0f, card.right + 6.0f, card.bottom + 6.0f);
    ctx->FillRoundedRectangle(D2D1::RoundedRect(shadowRect, 8.0f, 8.0f), res.brushPageShadow);

    // Card background & crisp border
    ctx->FillRoundedRectangle(D2D1::RoundedRect(card, 8.0f, 8.0f), res.brushDictCardBg);
    ctx->DrawRoundedRectangle(D2D1::RoundedRect(card, 8.0f, 8.0f), res.brushDictCardBorder, 1.5f);

    // 1. Header: Word Title
    float badgeWidth = 0.0f;
    if (!dictCard.categoryTag.empty()) {
        badgeWidth = (float)(dictCard.categoryTag.length() * 7 + 18);
        badgeWidth = std::clamp(badgeWidth, 80.0f, 180.0f);
    }
    float wordRight = card.right - badgeWidth - 20.0f;
    D2D1_RECT_F wordRect = D2D1::RectF(card.left + 16.0f, card.top + 10.0f, (std::max)(card.left + 20.0f, wordRight), card.top + 34.0f);
    ctx->DrawText(
        dictCard.word.c_str(),
        (UINT32)dictCard.word.length(),
        res.textFormatDictWord,
        wordRect,
        res.brushHudText
    );

    // 2. Category Badge Pill
    if (!dictCard.categoryTag.empty() && res.brushDictTagBg && res.brushDictTagText) {
        D2D1_COLOR_F textColor;
        D2D1_COLOR_F bgColor;
        switch (dictCard.category) {
        case 1: // Architecture: Amber/Orange
            textColor = D2D1::ColorF(0.98f, 0.65f, 0.20f, 1.0f);
            bgColor = D2D1::ColorF(0.98f, 0.65f, 0.20f, 0.18f);
            break;
        case 2: // Networks/IoT/WSN: Cyan/Blue
            textColor = D2D1::ColorF(0.25f, 0.75f, 0.98f, 1.0f);
            bgColor = D2D1::ColorF(0.25f, 0.75f, 0.98f, 0.18f);
            break;
        case 3: // AI/Vision: Purple/Violet
            textColor = D2D1::ColorF(0.75f, 0.45f, 0.98f, 1.0f);
            bgColor = D2D1::ColorF(0.75f, 0.45f, 0.98f, 0.18f);
            break;
        case 4: // Cybersecurity: Coral/Red
            textColor = D2D1::ColorF(0.98f, 0.40f, 0.40f, 1.0f);
            bgColor = D2D1::ColorF(0.98f, 0.40f, 0.40f, 0.18f);
            break;
        case 5: // Academic/ABET/NCAAA: Emerald
            textColor = D2D1::ColorF(0.25f, 0.85f, 0.50f, 1.0f);
            bgColor = D2D1::ColorF(0.25f, 0.85f, 0.50f, 0.18f);
            break;
        case 6: // QA: Gold
            textColor = D2D1::ColorF(0.96f, 0.82f, 0.25f, 1.0f);
            bgColor = D2D1::ColorF(0.96f, 0.82f, 0.25f, 0.18f);
            break;
        case 7: // Algorithms & Optimization: Mint / Cyan Teal
            textColor = D2D1::ColorF(0.12f, 0.88f, 0.72f, 1.0f);
            bgColor = D2D1::ColorF(0.12f, 0.88f, 0.72f, 0.18f);
            break;
        default: // General
            textColor = D2D1::ColorF(0.55f, 0.78f, 0.98f, 1.0f);
            bgColor = D2D1::ColorF(0.55f, 0.78f, 0.98f, 0.15f);
            break;
        }

        D2D1_RECT_F badgeRect = D2D1::RectF(card.right - badgeWidth - 14.0f, card.top + 12.0f, card.right - 14.0f, card.top + 32.0f);
        res.brushDictTagBg->SetColor(bgColor);
        ctx->FillRoundedRectangle(D2D1::RoundedRect(badgeRect, 4.0f, 4.0f), res.brushDictTagBg);
        res.brushDictTagText->SetColor(textColor);
        ctx->DrawText(
            dictCard.categoryTag.c_str(),
            (UINT32)dictCard.categoryTag.length(),
            res.textFormatDictTag,
            badgeRect,
            res.brushDictTagText
        );
    }

    // 3. Subtle Header Divider Line
    ctx->DrawLine(
        D2D1::Point2F(card.left + 16.0f, card.top + 38.0f),
        D2D1::Point2F(card.right - 16.0f, card.top + 38.0f),
        res.brushDictCardBorder,
        1.0f
    );

    // 4. Definition Content
    D2D1_RECT_F defRect = D2D1::RectF(card.left + 16.0f, card.top + 46.0f, card.right - 16.0f, card.top + 46.0f + defHeight);
    if (defLayout) {
        ctx->DrawTextLayout(
            D2D1::Point2F(defRect.left, defRect.top),
            defLayout.Get(),
            res.brushDictDefText
        );
    } else {
        ctx->DrawText(
            dictCard.definition.c_str(),
            (UINT32)dictCard.definition.length(),
            res.textFormatDictDef,
            defRect,
            res.brushDictDefText
        );
    }

    // 5. Footer Hint
    D2D1_RECT_F hintRect = D2D1::RectF(card.left + 16.0f, card.bottom - 22.0f, card.right - 16.0f, card.bottom - 6.0f);
    const wchar_t* hint = L"Esc: dismiss \x2022 Ctrl+C: copy \x2022 100% Offline Lexicon";
    ctx->DrawText(
        hint,
        (UINT32)wcslen(hint),
        res.textFormatDictHint,
        hintRect,
        res.brushDictHintText
    );
}

// =========================================================================
// 8. PresenterBar View
// =========================================================================
void PresenterBarView::Render(
    ID2D1DeviceContext* ctx,
    const PresenterBarRenderInfo& presenterBar,
    float dipWidth,
    float dipHeight,
    const PresenterBarResources& res
) {
    if (!presenterBar.visible || !ctx) return;

    D2D1_RECT_F barRect = PresenterBarLayout::GetBarRect(dipWidth, dipHeight);
    D2D1_ROUNDED_RECT roundedBar = D2D1::RoundedRect(barRect, 22.0f, 22.0f);

    // Drop shadow
    D2D1_RECT_F shadowRect = D2D1::RectF(barRect.left + 3.0f, barRect.top + 3.0f, barRect.right + 4.0f, barRect.bottom + 4.0f);
    ctx->FillRoundedRectangle(D2D1::RoundedRect(shadowRect, 22.0f, 22.0f), res.brushPageShadow);

    // Background & border
    ctx->FillRoundedRectangle(roundedBar, res.brushHudBg);
    ctx->DrawRoundedRectangle(roundedBar, res.brushHudBorder, 1.0f);

    // Buttons
    D2D1_RECT_F btnPrev = PresenterBarLayout::GetPrevBtnRect(barRect);
    D2D1_RECT_F pageInfoRect = PresenterBarLayout::GetPageInfoRect(barRect);
    D2D1_RECT_F btnNext = PresenterBarLayout::GetNextBtnRect(barRect);
    D2D1_RECT_F btnLaser = PresenterBarLayout::GetLaserBtnRect(barRect);
    D2D1_RECT_F btnColor = PresenterBarLayout::GetColorBtnRect(barRect);
    D2D1_RECT_F btnExit = PresenterBarLayout::GetExitBtnRect(barRect);

    // Highlight hovered / active buttons
    auto drawButtonBg = [&](const D2D1_RECT_F& r, int btnIdx, bool isActive = false) {
        if (isActive) {
            ctx->FillRoundedRectangle(D2D1::RoundedRect(r, 14.0f, 14.0f), res.brushPresenterBtnActive);
        } else if (presenterBar.hoveredBtn == btnIdx) {
            ctx->FillRoundedRectangle(D2D1::RoundedRect(r, 14.0f, 14.0f), res.brushPresenterBtnHover);
        }
    };

    drawButtonBg(btnPrev, 0);
    drawButtonBg(btnNext, 1);
    drawButtonBg(btnLaser, 2, presenterBar.isLaserActive);
    drawButtonBg(btnColor, 3);
    drawButtonBg(btnExit, 4);

    // Button Labels
    ctx->DrawText(L"◀", 1, res.textFormatPresenter, btnPrev, res.brushHudText);

    wchar_t pageBuf[32];
    swprintf_s(pageBuf, L"%u / %u", presenterBar.currentPage + 1, presenterBar.totalPages);
    ctx->DrawText(pageBuf, (UINT32)wcslen(pageBuf), res.textFormatPresenter, pageInfoRect, res.brushHudText);

    ctx->DrawText(L"▶", 1, res.textFormatPresenter, btnNext, res.brushHudText);
    ctx->DrawText(L"Laser", 5, res.textFormatPresenter, btnLaser, res.brushHudText);

    // Color indicator dot
    D2D1_POINT_2F dotCenter = D2D1::Point2F((btnColor.left + btnColor.right) * 0.5f, (btnColor.top + btnColor.bottom) * 0.5f);
    D2D1_COLOR_F dotColor = D2D1::ColorF(1.0f, 0.2f, 0.2f);
    switch (presenterBar.laserColor) {
    case LaserColor::Red:   dotColor = D2D1::ColorF(1.0f, 0.2f, 0.2f); break;
    case LaserColor::Green: dotColor = D2D1::ColorF(0.0f, 1.0f, 0.35f); break;
    case LaserColor::Cyan:  dotColor = D2D1::ColorF(0.0f, 0.85f, 1.0f); break;
    case LaserColor::Gold:  dotColor = D2D1::ColorF(1.0f, 0.75f, 0.0f); break;
    }
    if (res.brushLaserCore) {
        res.brushLaserCore->SetColor(dotColor);
        ctx->FillEllipse(D2D1::Ellipse(dotCenter, 6.0f, 6.0f), res.brushLaserCore);
    }

    ctx->DrawText(L"⛶", 1, res.textFormatPresenter, btnExit, res.brushHudText);
}

int PresenterBarView::HitTest(POINT pt, UINT width, UINT height, float dpi) {
    float dipScale = DpiUtils::Scale(dpi);
    D2D1_POINT_2F ptDip = DpiUtils::ToDip(pt, dpi);
    float dipW = (float)width * dipScale;
    float dipH = (float)height * dipScale;

    D2D1_RECT_F bar = PresenterBarLayout::GetBarRect(dipW, dipH);
    if (!DpiUtils::PointInRect(ptDip.x, ptDip.y, bar)) {
        return -1;
    }

    if (DpiUtils::PointInRect(ptDip.x, ptDip.y, PresenterBarLayout::GetPrevBtnRect(bar))) return 0;
    if (DpiUtils::PointInRect(ptDip.x, ptDip.y, PresenterBarLayout::GetNextBtnRect(bar))) return 1;
    if (DpiUtils::PointInRect(ptDip.x, ptDip.y, PresenterBarLayout::GetLaserBtnRect(bar))) return 2;
    if (DpiUtils::PointInRect(ptDip.x, ptDip.y, PresenterBarLayout::GetColorBtnRect(bar))) return 3;
    if (DpiUtils::PointInRect(ptDip.x, ptDip.y, PresenterBarLayout::GetExitBtnRect(bar))) return 4;

    return 100; // Inside bar body
}

// =========================================================================
// 9. TtsBar View (Read Aloud Floating HUD)
// =========================================================================

void TtsBarView::Render(
    ID2D1DeviceContext* ctx,
    const TtsBarRenderInfo& ttsBar,
    float dipWidth,
    float topOffset,
    const TtsBarResources& res
) {
    if (!ctx || !ttsBar.visible) return;

    D2D1_RECT_F bar = TtsBarLayout::GetBarRect(dipWidth, topOffset);

    // Main bar background and border
    if (res.brushTtsBarBg) {
        ctx->FillRoundedRectangle(D2D1::RoundedRect(bar, 8.0f, 8.0f), res.brushTtsBarBg);
    }
    if (res.brushTtsBarBorder) {
        ctx->DrawRoundedRectangle(D2D1::RoundedRect(bar, 8.0f, 8.0f), res.brushTtsBarBorder, 1.0f);
    }

    auto drawButton = [&](int btnIdx, const wchar_t* symbol, IDWriteTextFormat* fmt) {
        D2D1_RECT_F btnRect = TtsBarLayout::GetBtnRect(bar, btnIdx);
        if (ttsBar.hoveredBtn == btnIdx && res.brushTtsBarBtnHover) {
            ctx->FillRoundedRectangle(D2D1::RoundedRect(btnRect, 4.0f, 4.0f), res.brushTtsBarBtnHover);
        }
        if (fmt && res.brushTtsBarText) {
            ctx->DrawText(symbol, (UINT32)wcslen(symbol), fmt, btnRect, res.brushTtsBarText);
        }
    };

    // Button 0: Prev sentence ⏮
    drawButton(0, L"\x23EE", res.textFormatTtsBar);

    // Button 1: Play/Pause ▶ / ⏸
    drawButton(1, ttsBar.isPaused ? L"\x25B6" : L"\x23F8", res.textFormatTtsBar);

    // Button 2: Next sentence ⏭
    drawButton(2, L"\x23ED", res.textFormatTtsBar);

    // Middle Voice & Status display
    D2D1_RECT_F voiceRect = TtsBarLayout::GetVoiceInfoRect(bar);
    std::wstring voiceText = ttsBar.voiceName;
    if (ttsBar.isPaused) {
        voiceText += L" (Paused)";
    }
    if (res.textFormatTtsBar && res.brushTtsBarText) {
        ctx->DrawText(
            voiceText.c_str(),
            (UINT32)voiceText.length(),
            res.textFormatTtsBar,
            voiceRect,
            res.brushTtsBarText
        );
    }

    // Button 3: Speed rate pill (e.g. "1.0x", "1.2x")
    drawButton(3, ttsBar.rateLabel.c_str(), res.textFormatTtsSpeed ? res.textFormatTtsSpeed : res.textFormatTtsBar);

    // Button 4: Close [✕]
    drawButton(4, L"\x2715", res.textFormatTtsBar);
}

int TtsBarView::HitTest(POINT pt, UINT width, [[maybe_unused]] UINT height, float dpi, float topOffset) {
    float dipScale = DpiUtils::Scale(dpi);
    D2D1_POINT_2F ptDip = DpiUtils::ToDip(pt, dpi);
    float dipW = (float)width * dipScale;

    D2D1_RECT_F bar = TtsBarLayout::GetBarRect(dipW, topOffset);
    if (!DpiUtils::PointInRect(ptDip.x, ptDip.y, bar)) {
        return -1;
    }

    for (int i = 0; i < 5; ++i) {
        if (DpiUtils::PointInRect(ptDip.x, ptDip.y, TtsBarLayout::GetBtnRect(bar, i))) return i;
    }

    return 100; // Inside bar body
}

// =========================================================================
// 10. RecentFiles Views (Dashboard & Quick Switcher)
// =========================================================================

void RecentDashboardView::Render(
    ID2D1DeviceContext* ctx,
    float dipWidth,
    float dipHeight,
    const RecentRenderInfo& info,
    const std::wstring& errorMessage,
    const RecentFilesResources& res
) {
    if (!ctx) return;

    // 1. Error Message Precedence: If an explicit error/info message exists, render it
    if (!errorMessage.empty()) {
        if (res.textFormatBlank && res.brushText) {
            D2D1_RECT_F layoutRect = D2D1::RectF(20.0f, 20.0f, dipWidth - 20.0f, dipHeight - 20.0f);
            ctx->DrawText(
                errorMessage.c_str(),
                static_cast<UINT32>(errorMessage.length()),
                res.textFormatBlank,
                layoutRect,
                res.brushText
            );
        }
        return;
    }

    // 2. Empty History Fallback: Render familiar original welcome text
    if (info.items.empty()) {
        if (res.textFormatBlank && res.brushText) {
            D2D1_RECT_F layoutRect = D2D1::RectF(20.0f, 20.0f, dipWidth - 20.0f, dipHeight - 20.0f);
            const wchar_t* welcomeMsg = L"Drag and drop a PDF file here,\ndouble-click to browse, or press Ctrl+O\n\n(Press F1 for keyboard shortcuts)";
            ctx->DrawText(
                welcomeMsg,
                static_cast<UINT32>(wcslen(welcomeMsg)),
                res.textFormatBlank,
                layoutRect,
                res.brushText
            );
        }
        return;
    }

    // 3. Render Modern Recent Documents Dashboard
    size_t count = info.items.size();
    RecentItemLayout firstLayout = RecentFilesController::CalculateDashboardCardLayout(dipWidth, dipHeight, 0, count);

    // Section Header (above first card)
    float headerY = (std::max)(16.0f, firstLayout.itemRect.top - 54.0f);
    D2D1_RECT_F titleRect = D2D1::RectF(firstLayout.itemRect.left, headerY, firstLayout.itemRect.right, headerY + 28.0f);
    D2D1_RECT_F subRect = D2D1::RectF(firstLayout.itemRect.left, headerY + 26.0f, firstLayout.itemRect.right, headerY + 46.0f);

    if (res.textFormatTitle && res.brushText) {
        const wchar_t* titleStr = L"LightPDF";
        ctx->DrawText(titleStr, static_cast<UINT32>(wcslen(titleStr)), res.textFormatTitle, titleRect, res.brushText);
    }
    if (res.textFormatSub && res.brushTextDim) {
        const wchar_t* subStr = L"Recent Documents \u2014 Press 1-9 to open directly, or drop any file";
        ctx->DrawText(subStr, static_cast<UINT32>(wcslen(subStr)), res.textFormatSub, subRect, res.brushTextDim);
    }

    // Render cards
    for (size_t i = 0; i < count; ++i) {
        RecentItemLayout layout = RecentFilesController::CalculateDashboardCardLayout(dipWidth, dipHeight, i, count);
        const auto& item = info.items[i];
        bool isHovered = (info.dashboardHoveredIndex == static_cast<int>(i));
        bool isRemoveHovered = isHovered && (info.dashboardHoveredRemove == static_cast<int>(i));

        // Card Background
        ID2D1SolidColorBrush* bgBrush = isHovered ? (res.brushHoverBg ? res.brushHoverBg : res.brushCardBg) : res.brushCardBg;
        if (bgBrush) {
            ctx->FillRectangle(layout.itemRect, bgBrush);
        }
        if (res.brushBorder) {
            ctx->DrawRectangle(layout.itemRect, isHovered ? (res.brushAccent ? res.brushAccent : res.brushBorder) : res.brushBorder, 1.0f);
        }

        // Digit Pill Badge: [1]..[9]
        if (res.brushAccent) {
            ctx->FillRectangle(layout.badgeRect, res.brushAccent);
        }
        wchar_t badgeChar[2] = { static_cast<wchar_t>(L'1' + i), L'\0' };
        if (res.textFormatBadge && res.brushText) {
            ctx->DrawText(badgeChar, 1, res.textFormatBadge, layout.badgeRect, res.brushText);
        }

        // Document Title
        if (res.textFormatItemTitle && res.brushText) {
            ctx->DrawText(item.fileName.c_str(), static_cast<UINT32>(item.fileName.length()), res.textFormatItemTitle, layout.titleRect, res.brushText);
        }

        // Document Subtitle (Path & Page progress)
        std::wstring meta = item.filePath;
        if (item.totalPages > 0) {
            meta += L" \x2022 Page " + std::to_wstring(item.lastPage + 1) + L" of " + std::to_wstring(item.totalPages);
        }
        if (res.textFormatItemSub && res.brushTextDim) {
            ctx->DrawText(meta.c_str(), static_cast<UINT32>(meta.length()), res.textFormatItemSub, layout.subRect, res.brushTextDim);
        }

        // Remove [✕] button on hover
        if (isHovered && res.brushCloseHover) {
            if (isRemoveHovered) {
                ctx->FillRectangle(layout.removeBtnRect, res.brushCloseHover);
            }
            if (res.textFormatBadge && res.brushTextDim) {
                ctx->DrawText(L"\x2715", 1, res.textFormatBadge, layout.removeBtnRect, isRemoveHovered ? res.brushText : res.brushTextDim);
            }
        }
    }

    // Bottom Action Hint
    RecentItemLayout lastLayout = RecentFilesController::CalculateDashboardCardLayout(dipWidth, dipHeight, count - 1, count);
    D2D1_RECT_F hintRect = D2D1::RectF(lastLayout.itemRect.left, lastLayout.itemRect.bottom + 14.0f, lastLayout.itemRect.right, lastLayout.itemRect.bottom + 34.0f);
    if (res.textFormatItemSub && res.brushTextDim) {
        const wchar_t* hintStr = L"Double-click blank canvas or press Ctrl+O to browse for another file \x2022 F1 for help";
        ctx->DrawText(hintStr, static_cast<UINT32>(wcslen(hintStr)), res.textFormatItemSub, hintRect, res.brushTextDim);
    }
}

void RecentSwitcherView::Render(
    ID2D1DeviceContext* ctx,
    float dipWidth,
    float dipHeight,
    const RecentRenderInfo& info,
    const RecentFilesResources& res
) {
    if (!ctx || !info.showSwitcher) return;

    // 1. Fullscreen Dimmed Backdrop
    if (res.brushBackdrop) {
        D2D1_RECT_F full = D2D1::RectF(0.0f, 0.0f, dipWidth, dipHeight);
        ctx->FillRectangle(full, res.brushBackdrop);
    }

    // 2. Centered Modal Card
    D2D1_RECT_F card = RecentFilesController::CalculateSwitcherCardRect(dipWidth, dipHeight);
    if (res.brushCardBg) {
        ctx->FillRectangle(card, res.brushCardBg);
    }
    if (res.brushBorder) {
        ctx->DrawRectangle(card, res.brushBorder, 1.0f);
    }

    // Title Bar
    D2D1_RECT_F titleR = D2D1::RectF(card.left + 16.0f, card.top + 12.0f, card.right - 16.0f, card.top + 34.0f);
    D2D1_RECT_F hintR = D2D1::RectF(card.left + 16.0f, card.top + 34.0f, card.right - 16.0f, card.top + 52.0f);

    if (res.textFormatTitle && res.brushText) {
        const wchar_t* t = L"Recent Documents";
        ctx->DrawText(t, static_cast<UINT32>(wcslen(t)), res.textFormatTitle, titleR, res.brushText);
    }
    if (res.textFormatSub && res.brushTextDim) {
        const wchar_t* h = L"\x2191\x2193 Navigate \x2022 Enter Open \x2022 Delete Remove \x2022 Esc Close";
        ctx->DrawText(h, static_cast<UINT32>(wcslen(h)), res.textFormatSub, hintR, res.brushTextDim);
    }

    // Divider Line
    if (res.brushBorder) {
        ctx->DrawLine(
            D2D1::Point2F(card.left + 14.0f, card.top + 56.0f),
            D2D1::Point2F(card.right - 14.0f, card.top + 56.0f),
            res.brushBorder,
            1.0f
        );
    }

    if (info.items.empty()) {
        D2D1_RECT_F emptyR = D2D1::RectF(card.left + 16.0f, card.top + 90.0f, card.right - 16.0f, card.top + 140.0f);
        if (res.textFormatSub && res.brushTextDim) {
            const wchar_t* noDocs = L"No recent documents found.";
            ctx->DrawText(noDocs, static_cast<UINT32>(wcslen(noDocs)), res.textFormatSub, emptyR, res.brushTextDim);
        }
        return;
    }

    size_t count = info.items.size();
    for (size_t i = 0; i < count; ++i) {
        D2D1_RECT_F itemR = RecentFilesController::CalculateSwitcherItemRect(card, i);
        const auto& item = info.items[i];
        bool isSelected = (info.switcherSelectedIndex == static_cast<int>(i));
        bool isHovered = (info.switcherHoveredIndex == static_cast<int>(i));

        // Row Highlight
        if (isSelected && res.brushActiveBg) {
            ctx->FillRectangle(itemR, res.brushActiveBg);
            if (res.brushAccent) {
                // Accent indicator line on left edge
                ctx->FillRectangle(D2D1::RectF(itemR.left, itemR.top, itemR.left + 3.0f, itemR.bottom), res.brushAccent);
            }
        } else if (isHovered && res.brushHoverBg) {
            ctx->FillRectangle(itemR, res.brushHoverBg);
        }

        // Number Badge
        D2D1_RECT_F badgeR = D2D1::RectF(itemR.left + 8.0f, itemR.top + 4.0f, itemR.left + 26.0f, itemR.bottom - 4.0f);
        wchar_t badgeChar[2] = { static_cast<wchar_t>(L'1' + i), L'\0' };
        if (res.textFormatBadge && (isSelected ? res.brushAccent : res.brushTextDim)) {
            ctx->DrawText(badgeChar, 1, res.textFormatBadge, badgeR, isSelected ? res.brushAccent : res.brushTextDim);
        }

        // Title
        D2D1_RECT_F titleTextR = D2D1::RectF(itemR.left + 32.0f, itemR.top + 2.0f, itemR.right - 100.0f, itemR.bottom - 2.0f);
        if (res.textFormatItemTitle && res.brushText) {
            ctx->DrawText(item.fileName.c_str(), static_cast<UINT32>(item.fileName.length()), res.textFormatItemTitle, titleTextR, res.brushText);
        }

        // Page info on right side
        if (item.totalPages > 0 && res.textFormatItemSub && res.brushTextDim) {
            D2D1_RECT_F pageR = D2D1::RectF(itemR.right - 96.0f, itemR.top + 4.0f, itemR.right - 8.0f, itemR.bottom - 4.0f);
            std::wstring pStr = L"Page " + std::to_wstring(item.lastPage + 1) + L"/" + std::to_wstring(item.totalPages);
            ctx->DrawText(pStr.c_str(), static_cast<UINT32>(pStr.length()), res.textFormatItemSub, pageR, res.brushTextDim);
        }
    }
}

// =========================================================================
// 11. PasswordOverlay View Implementation
// =========================================================================

void PasswordOverlayView::Render(
    ID2D1DeviceContext* ctx,
    const PasswordOverlayRenderInfo& info,
    float dipWidth,
    float dipHeight,
    const PasswordOverlayResources& res
) {
    if (!ctx || !info.visible) return;

    D2D1_RECT_F card = PasswordOverlayLayout::GetCardRect(dipWidth, dipHeight);
    DrawModalCardChrome(ctx, dipWidth, dipHeight, card, res.brushBackdrop, res.brushPageShadow, res.brushCardBg, res.brushBorder, 10.0f, 1.0f, 3.0f);

    // 3. Header Title: "Password Protected"
    D2D1_RECT_F titleRect = D2D1::RectF(card.left + 20.0f, card.top + 14.0f, card.right - 44.0f, card.top + 40.0f);
    if (res.textFormatTitle && res.brushText) {
        const wchar_t* titleStr = L"Password Protected";
        ctx->DrawText(titleStr, (UINT32)wcslen(titleStr), res.textFormatTitle, titleRect, res.brushText);
    }

    // 4. Close [X] Button (Hit ID = 1)
    D2D1_RECT_F closeBtnRect = PasswordOverlayLayout::GetCloseBtnRect(card);
    if (info.hoveredButton == 1 && res.brushCloseHover) {
        ctx->FillRoundedRectangle(D2D1::RoundedRect(closeBtnRect, 4.0f, 4.0f), res.brushCloseHover);
    }
    if (res.textFormatClose) {
        ctx->DrawText(L"'15", 1, res.textFormatClose, closeBtnRect, res.brushText);
    }

    // 5. Subtitle prompt with filename
    D2D1_RECT_F subRect = D2D1::RectF(card.left + 20.0f, card.top + 44.0f, card.right - 20.0f, card.top + 78.0f);
    std::wstring subPrompt = L"This document is encrypted. Enter password to view:";
    if (!info.fileName.empty()) {
        subPrompt = L"Enter password to unlock "" + info.fileName + L"":";
    }
    if (res.textFormatSub && res.brushSubText) {
        ctx->DrawText(subPrompt.c_str(), (UINT32)subPrompt.length(), res.textFormatSub, subRect, res.brushSubText);
    }

    // 6. Password Input Box
    D2D1_RECT_F inputBox = PasswordOverlayLayout::GetInputBoxRect(card);
    if (res.brushInputBox) {
        ctx->FillRoundedRectangle(D2D1::RoundedRect(inputBox, 6.0f, 6.0f), res.brushInputBox);
    }
    ID2D1SolidColorBrush* inputBorderBrush = (!info.errorMessage.empty() && res.brushCloseHover)
        ? res.brushCloseHover
        : res.brushAccent;
    if (inputBorderBrush) {
        ctx->DrawRoundedRectangle(D2D1::RoundedRect(inputBox, 6.0f, 6.0f), inputBorderBrush, 1.5f);
    }

    // Input text / mask (SEC-13)
    D2D1_RECT_F textRect = D2D1::RectF(inputBox.left + 10.0f, inputBox.top, inputBox.right - 8.0f, inputBox.bottom);
    if (info.passwordLength == 0 && info.passwordInput.empty()) {
        const wchar_t* placeholder = L"Enter password...";
        if (res.textFormatInput && res.brushSubText) {
            ctx->DrawText(placeholder, (UINT32)wcslen(placeholder), res.textFormatInput, textRect, res.brushSubText);
        }
    } else {
        std::wstring displayStr;
        if (!info.showPassword) {
            size_t len = info.passwordLength > 0 ? info.passwordLength : info.passwordInput.length();
            displayStr.assign(len, (wchar_t)0x25CF); // Bullet / dot
        } else {
            displayStr = info.passwordInput;
        }
        displayStr += L"|";
        if (res.textFormatInput && res.brushText) {
            ctx->DrawText(displayStr.c_str(), (UINT32)displayStr.length(), res.textFormatInput, textRect, res.brushText);
        }
    }

    // 7. Show/Hide Toggle Button (Hit ID = 2)
    D2D1_RECT_F toggleBtn = PasswordOverlayLayout::GetToggleShowBtnRect(card);
    ID2D1SolidColorBrush* toggleBg = (info.hoveredButton == 2 && res.brushSecBtnHover)
        ? res.brushSecBtnHover
        : (info.showPassword ? res.brushSecBtnHover : res.brushSecBtn);
    if (toggleBg) {
        ctx->FillRoundedRectangle(D2D1::RoundedRect(toggleBtn, 6.0f, 6.0f), toggleBg);
    }
    if (res.brushBorder) {
        ctx->DrawRoundedRectangle(D2D1::RoundedRect(toggleBtn, 6.0f, 6.0f), res.brushBorder, 1.0f);
    }
    const wchar_t* toggleText = info.showPassword ? L"Hide" : L"Show";
    if (res.textFormatBtn && res.brushText) {
        ctx->DrawText(toggleText, (UINT32)wcslen(toggleText), res.textFormatBtn, toggleBtn, res.brushText);
    }

    // 8. Error Message (if any)
    if (!info.errorMessage.empty() && res.textFormatSub && res.brushCloseHover) {
        D2D1_RECT_F errRect = PasswordOverlayLayout::GetErrorRect(card);
        ctx->DrawText(info.errorMessage.c_str(), (UINT32)info.errorMessage.length(), res.textFormatSub, errRect, res.brushCloseHover);
    }

    // 9. Cancel Button (Hit ID = 4)
    D2D1_RECT_F cancelBtn = PasswordOverlayLayout::GetCancelBtnRect(card);
    ID2D1SolidColorBrush* cancelBg = (info.hoveredButton == 4 && res.brushSecBtnHover)
        ? res.brushSecBtnHover
        : res.brushSecBtn;
    if (cancelBg) {
        ctx->FillRoundedRectangle(D2D1::RoundedRect(cancelBtn, 6.0f, 6.0f), cancelBg);
    }
    if (res.brushBorder) {
        ctx->DrawRoundedRectangle(D2D1::RoundedRect(cancelBtn, 6.0f, 6.0f), res.brushBorder, 1.0f);
    }
    if (res.textFormatBtn && res.brushText) {
        const wchar_t* cancelStr = L"Cancel";
        ctx->DrawText(cancelStr, (UINT32)wcslen(cancelStr), res.textFormatBtn, cancelBtn, res.brushText);
    }

    // 10. Unlock Button (Hit ID = 3)
    D2D1_RECT_F unlockBtn = PasswordOverlayLayout::GetUnlockBtnRect(card);
    ID2D1SolidColorBrush* unlockBg = (info.hoveredButton == 3 && res.brushPrimaryBtnHover)
        ? res.brushPrimaryBtnHover
        : res.brushPrimaryBtn;
    if (unlockBg) {
        ctx->FillRoundedRectangle(D2D1::RoundedRect(unlockBtn, 6.0f, 6.0f), unlockBg);
    }
    if (res.textFormatBtn && res.brushText) {
        const wchar_t* unlockStr = L"Unlock";
        ctx->DrawText(unlockStr, (UINT32)wcslen(unlockStr), res.textFormatBtn, unlockBtn, res.brushText);
    }
}

int PasswordOverlayView::HitTest(POINT pt, UINT width, UINT height, float dpi) {
    float dipScale = DpiUtils::Scale(dpi);
    D2D1_POINT_2F ptDip = DpiUtils::ToDip(pt, dpi);
    float dipW = (float)width * dipScale;
    float dipH = (float)height * dipScale;

    D2D1_RECT_F card = PasswordOverlayLayout::GetCardRect(dipW, dipH);
    if (!DpiUtils::PointInRect(ptDip.x, ptDip.y, card)) {
        return -1; // Outside card
    }

    if (DpiUtils::PointInRect(ptDip.x, ptDip.y, PasswordOverlayLayout::GetCloseBtnRect(card))) return 1;
    if (DpiUtils::PointInRect(ptDip.x, ptDip.y, PasswordOverlayLayout::GetToggleShowBtnRect(card))) return 2;
    if (DpiUtils::PointInRect(ptDip.x, ptDip.y, PasswordOverlayLayout::GetUnlockBtnRect(card))) return 3;
    if (DpiUtils::PointInRect(ptDip.x, ptDip.y, PasswordOverlayLayout::GetCancelBtnRect(card))) return 4;
    if (DpiUtils::PointInRect(ptDip.x, ptDip.y, PasswordOverlayLayout::GetInputBoxRect(card))) return 5;

    return 100; // Inside card body
}

// =========================================================================
// 12. OptionsOverlay View Implementation
// =========================================================================

int OptionsOverlayView::HitTest(POINT pt, UINT width, UINT height, float dpi, int activeCategory) {
    float dipScale = DpiUtils::Scale(dpi);
    D2D1_POINT_2F ptDip = DpiUtils::ToDip(pt, dpi);
    float dipW = (float)width * dipScale;
    float dipH = (float)height * dipScale;

    D2D1_RECT_F card = OptionsOverlayLayout::GetCardRect(dipW, dipH);
    if (!DpiUtils::PointInRect(ptDip.x, ptDip.y, card)) {
        return OPT_HIT_OUTSIDE;
    }

    auto inRect = [&](const D2D1_RECT_F& r) {
        return DpiUtils::PointInRect(ptDip.x, ptDip.y, r);
    };

    if (inRect(OptionsOverlayLayout::GetCloseBtnRect(card))) return OPT_HIT_CLOSE_BTN;
    if (inRect(OptionsOverlayLayout::GetResetBtnRect(card))) return OPT_HIT_RESET_BTN;
    if (inRect(OptionsOverlayLayout::GetDoneBtnRect(card)))  return OPT_HIT_DONE_BTN;

    for (int i = 0; i < 4; ++i) {
        if (inRect(OptionsOverlayLayout::GetCategoryTabRect(card, i))) {
            return OPT_HIT_TAB_VIEW + i;
        }
    }

    if (activeCategory == 0) {
        for (int b = 0; b < 3; ++b) {
            if (inRect(OptionsOverlayLayout::GetSegmentedBtnRect(card, 0, b, 3))) return OPT_HIT_ZOOM_FIT_PAGE + b;
        }
        for (int b = 0; b < 2; ++b) {
            if (inRect(OptionsOverlayLayout::GetSegmentedBtnRect(card, 1, b, 2))) return OPT_HIT_SCROLL_SINGLE + b;
        }
        for (int b = 0; b < 3; ++b) {
            if (inRect(OptionsOverlayLayout::GetSegmentedBtnRect(card, 2, b, 3))) return OPT_HIT_THEME_ORIG + b;
        }
        if (inRect(OptionsOverlayLayout::GetToggleRect(card, 3))) return OPT_HIT_REMEMBER_PAGE;
        if (inRect(OptionsOverlayLayout::GetToggleRect(card, 4))) return OPT_HIT_RESTORE_TABS;
        if (inRect(OptionsOverlayLayout::GetToggleRect(card, 5))) return OPT_HIT_REMEMBER_ROTATIONS;
    } else if (activeCategory == 1) {
        if (inRect(OptionsOverlayLayout::GetToggleRect(card, 0))) return OPT_HIT_DBLCLK_LOOKUP;
        if (inRect(OptionsOverlayLayout::GetToggleRect(card, 1))) return OPT_HIT_RCLICK_SELECT;
        for (int b = 0; b < 5; ++b) {
            if (inRect(OptionsOverlayLayout::GetSegmentedBtnRect(card, 2, b, 5))) return OPT_HIT_TTS_075X + b;
        }
        for (int b = 0; b < 4; ++b) {
            if (inRect(OptionsOverlayLayout::GetSegmentedBtnRect(card, 3, b, 4))) return OPT_HIT_LASER_RED + b;
        }
        if (inRect(OptionsOverlayLayout::GetToggleRect(card, 4))) return OPT_HIT_AUTO_OCR;
    } else if (activeCategory == 2) {
        for (int b = 0; b < 5; ++b) {
            if (inRect(OptionsOverlayLayout::GetSegmentedBtnRect(card, 0, b, 5))) return OPT_HIT_PRINT_PAPER_A4 + b;
        }
        for (int b = 0; b < 3; ++b) {
            if (inRect(OptionsOverlayLayout::GetSegmentedBtnRect(card, 1, b, 3))) return OPT_HIT_PRINT_ORIENT_AUTO + b;
        }
        for (int b = 0; b < 2; ++b) {
            if (inRect(OptionsOverlayLayout::GetSegmentedBtnRect(card, 2, b, 2))) return OPT_HIT_PRINT_SCALE_FIT + b;
        }
        for (int b = 0; b < 3; ++b) {
            if (inRect(OptionsOverlayLayout::GetSegmentedBtnRect(card, 3, b, 3))) return OPT_HIT_PRINT_MARGIN_NONE + b;
        }
        for (int b = 0; b < 2; ++b) {
            if (inRect(OptionsOverlayLayout::GetSegmentedBtnRect(card, 4, b, 2))) return OPT_HIT_PRINT_COLOR_ORIG + b;
        }
        for (int b = 0; b < 3; ++b) {
            if (inRect(OptionsOverlayLayout::GetSegmentedBtnRect(card, 5, b, 3))) return OPT_HIT_OCR_LANG_AUTO + b;
        }
    } else if (activeCategory == 3) {
        if (inRect(OptionsOverlayLayout::GetSegmentedBtnRect(card, 0, 0, 2))) return OPT_HIT_SET_DEFAULT;
        if (inRect(OptionsOverlayLayout::GetSegmentedBtnRect(card, 0, 1, 2))) return OPT_HIT_UNREGISTER;
        if (inRect(OptionsOverlayLayout::GetToggleRect(card, 1))) return OPT_HIT_KEEP_RECENT;
        if (inRect(OptionsOverlayLayout::GetSegmentedBtnRect(card, 2, 1, 2))) return OPT_HIT_CLEAR_RECENT;
        if (inRect(OptionsOverlayLayout::GetSegmentedBtnRect(card, 3, 0, 2))) return OPT_HIT_DICT_OPEN_USER;
        if (inRect(OptionsOverlayLayout::GetSegmentedBtnRect(card, 3, 1, 2))) return OPT_HIT_DICT_RELOAD_USER;
    }

    return OPT_HIT_CARD_BODY;
}

void OptionsOverlayView::Render(
    ID2D1DeviceContext* ctx,
    const OptionsOverlayRenderInfo& info,
    float dipWidth,
    float dipHeight,
    const OptionsOverlayResources& res
) {
    if (!ctx || !info.visible) return;

    D2D1_RECT_F card = OptionsOverlayLayout::GetCardRect(dipWidth, dipHeight);
    DrawModalCardChrome(ctx, dipWidth, dipHeight, card, res.brushBackdrop, res.brushPageShadow, res.brushCardBg, res.brushBorder);

    // 3. Header Title & Close Button
    D2D1_RECT_F titleRect = D2D1::RectF(card.left + 24.0f, card.top + 14.0f, card.right - 50.0f, card.top + 40.0f);
    if (res.textFormatTitle && res.brushText) {
        const wchar_t* titleStr = L"Options & Preferences";
        ctx->DrawText(titleStr, (UINT32)wcslen(titleStr), res.textFormatTitle, titleRect, res.brushText);
    }

    D2D1_RECT_F closeRect = OptionsOverlayLayout::GetCloseBtnRect(card);
    if (info.hoveredId == OPT_HIT_CLOSE_BTN && res.brushCloseHover) {
        ctx->FillRoundedRectangle(D2D1::RoundedRect(closeRect, 4.0f, 4.0f), res.brushCloseHover);
    }
    if (res.textFormatClose) {
        ctx->DrawText(L"\x00D7", 1, res.textFormatClose, closeRect,
            (info.hoveredId == OPT_HIT_CLOSE_BTN) ? res.brushText : res.brushSubText);
    }

    // 4. Category Tabs
    static const wchar_t* tabLabels[4] = {
        L"View & Reading",
        L"Selection & Speech",
        L"Print & OCR",
        L"System & Privacy"
    };
    for (int i = 0; i < 4; ++i) {
        D2D1_RECT_F tabR = OptionsOverlayLayout::GetCategoryTabRect(card, i);
        D2D1_ROUNDED_RECT rrTab = D2D1::RoundedRect(tabR, 5.0f, 5.0f);
        bool isAct = (info.activeCategory == i);
        bool isHov = (info.hoveredId == (OPT_HIT_TAB_VIEW + i));

        if (isAct && res.brushBtnActive) {
            ctx->FillRoundedRectangle(rrTab, res.brushBtnActive);
            if (res.brushAccent) ctx->DrawRoundedRectangle(rrTab, res.brushAccent, 1.0f);
        } else if (isHov && res.brushTabHoverBg) {
            ctx->FillRoundedRectangle(rrTab, res.brushTabHoverBg);
        }
        if (res.textFormatBtn) {
            ctx->DrawText(tabLabels[i], (UINT32)wcslen(tabLabels[i]), res.textFormatBtn, tabR,
                (isAct || isHov) ? res.brushText : res.brushSubText);
        }
    }

    if (res.brushBorder) {
        ctx->DrawLine(
            D2D1::Point2F(card.left + 24.0f, card.top + 86.0f),
            D2D1::Point2F(card.right - 24.0f, card.top + 86.0f),
            res.brushBorder, 1.0f
        );
    }

    // Helper lambdas for rows, segmented pills, and toggles
    auto drawRowHeader = [&](int rowIdx, const wchar_t* title, const wchar_t* desc) {
        D2D1_RECT_F row = OptionsOverlayLayout::GetRowRect(card, rowIdx);
        if (res.brushRowBg) {
            ctx->FillRoundedRectangle(D2D1::RoundedRect(row, 8.0f, 8.0f), res.brushRowBg);
        }
        D2D1_RECT_F tR = D2D1::RectF(row.left + 14.0f, row.top + 8.0f, row.right - 300.0f, row.top + 28.0f);
        D2D1_RECT_F dR = D2D1::RectF(row.left + 14.0f, row.top + 28.0f, row.right - 300.0f, row.bottom - 6.0f);
        if (res.textFormatLabel && res.brushText) {
            ctx->DrawText(title, (UINT32)wcslen(title), res.textFormatLabel, tR, res.brushText);
        }
        if (res.textFormatSub && res.brushSubText) {
            ctx->DrawText(desc, (UINT32)wcslen(desc), res.textFormatSub, dR, res.brushSubText);
        }
    };

    auto drawSegmentedBtn = [&](int rowIdx, int btnIdx, int totalBtns, const wchar_t* label, bool isSelected, int hitId) {
        D2D1_RECT_F r = OptionsOverlayLayout::GetSegmentedBtnRect(card, rowIdx, btnIdx, totalBtns);
        D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(r, 5.0f, 5.0f);
        bool isHov = (info.hoveredId == hitId);

        if (isSelected && res.brushBtnActive) {
            ctx->FillRoundedRectangle(rr, res.brushBtnActive);
            if (res.brushAccent) ctx->DrawRoundedRectangle(rr, res.brushAccent, 1.2f);
        } else {
            ID2D1SolidColorBrush* bg = isHov ? res.brushBtnHover : res.brushBtnBg;
            if (bg) ctx->FillRoundedRectangle(rr, bg);
            if (res.brushBorder) ctx->DrawRoundedRectangle(rr, res.brushBorder, 1.0f);
        }
        if (res.textFormatBtn) {
            ctx->DrawText(label, (UINT32)wcslen(label), res.textFormatBtn, r,
                (isSelected || isHov) ? res.brushText : res.brushSubText);
        }
    };

    auto drawToggle = [&](int rowIdx, bool isOn, int hitId) {
        D2D1_RECT_F r = OptionsOverlayLayout::GetToggleRect(card, rowIdx);
        D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(r, 14.0f, 14.0f);
        bool isHov = (info.hoveredId == hitId);

        if (isOn && res.brushBtnActive) {
            ctx->FillRoundedRectangle(rr, res.brushBtnActive);
            if (res.brushAccent) ctx->DrawRoundedRectangle(rr, res.brushAccent, 1.2f);
        } else {
            ID2D1SolidColorBrush* bg = isHov ? res.brushBtnHover : res.brushBtnBg;
            if (bg) ctx->FillRoundedRectangle(rr, bg);
            if (res.brushBorder) ctx->DrawRoundedRectangle(rr, res.brushBorder, 1.0f);
        }
        const wchar_t* txt = isOn ? L"ON" : L"OFF";
        if (res.textFormatBtn) {
            ctx->DrawText(txt, (UINT32)wcslen(txt), res.textFormatBtn, r,
                isOn ? res.brushText : res.brushSubText);
        }
    };

    // 5. Active Category Rows
    const auto& s = info.settings;
    if (info.activeCategory == 0) {
        drawRowHeader(0, L"Default Zoom Mode", L"Initial zoom level when opening a new document tab");
        drawSegmentedBtn(0, 0, 3, L"Fit Page",  s.defaultZoomMode == 0, OPT_HIT_ZOOM_FIT_PAGE);
        drawSegmentedBtn(0, 1, 3, L"Fit Width", s.defaultZoomMode == 1, OPT_HIT_ZOOM_FIT_WIDTH);
        drawSegmentedBtn(0, 2, 3, L"100%",      s.defaultZoomMode == 2, OPT_HIT_ZOOM_100);

        drawRowHeader(1, L"Default Scroll Layout", L"Vertical page flow mode for newly opened documents");
        drawSegmentedBtn(1, 0, 2, L"Single Page", !s.defaultContinuous, OPT_HIT_SCROLL_SINGLE);
        drawSegmentedBtn(1, 1, 2, L"Continuous",   s.defaultContinuous, OPT_HIT_SCROLL_CONT);

        drawRowHeader(2, L"Page Color Theme", L"Color filter for rendered PDF pages (Ctrl+I to cycle)");
        drawSegmentedBtn(2, 0, 3, L"Original",   s.pageTheme == PageTheme::Original, OPT_HIT_THEME_ORIG);
        drawSegmentedBtn(2, 1, 3, L"Night Dark", s.pageTheme == PageTheme::Night,    OPT_HIT_THEME_NIGHT);
        drawSegmentedBtn(2, 2, 3, L"Sepia",      s.pageTheme == PageTheme::Sepia,    OPT_HIT_THEME_SEPIA);

        drawRowHeader(3, L"Resume Last Read Page", L"Reopen previously viewed documents at their last read page");
        drawToggle(3, s.rememberLastPage, OPT_HIT_REMEMBER_PAGE);

        drawRowHeader(4, L"Restore Open Tabs on Launch", L"Reopen previously active tabs when starting without a file");
        drawToggle(4, s.restoreOpenTabs, OPT_HIT_RESTORE_TABS);

        drawRowHeader(5, L"Remember Page Rotations", L"Save and restore per-page rotations for recent documents");
        drawToggle(5, s.rememberPageRotations, OPT_HIT_REMEMBER_ROTATIONS);
    } else if (info.activeCategory == 1) {
        drawRowHeader(0, L"Double-Click Word Lookup", L"Automatically show offline EN-AR dictionary card on double-click");
        drawToggle(0, s.doubleClickLookup, OPT_HIT_DBLCLK_LOOKUP);

        drawRowHeader(1, L"Right-Click Auto-Select Word", L"Select nearest word when right-clicking unselected text");
        drawToggle(1, s.rightClickAutoSelect, OPT_HIT_RCLICK_SELECT);

        drawRowHeader(2, L"Default Read Aloud Speed", L"Initial speech synthesis rate when starting Read Aloud (Ctrl+R)");
        drawSegmentedBtn(2, 0, 5, L"0.75x", s.defaultTtsRate == -2, OPT_HIT_TTS_075X);
        drawSegmentedBtn(2, 1, 5, L"1.0x",  s.defaultTtsRate == 0,  OPT_HIT_TTS_100X);
        drawSegmentedBtn(2, 2, 5, L"1.25x", s.defaultTtsRate == 1,  OPT_HIT_TTS_125X);
        drawSegmentedBtn(2, 3, 5, L"1.5x",  s.defaultTtsRate == 2,  OPT_HIT_TTS_150X);
        drawSegmentedBtn(2, 4, 5, L"2.0x",  s.defaultTtsRate == 4,  OPT_HIT_TTS_200X);

        drawRowHeader(3, L"Default Laser Pointer Color", L"Initial laser color when activating presenter mode (L)");
        drawSegmentedBtn(3, 0, 4, L"Red",   s.defaultLaserColor == 0, OPT_HIT_LASER_RED);
        drawSegmentedBtn(3, 1, 4, L"Green", s.defaultLaserColor == 1, OPT_HIT_LASER_GREEN);
        drawSegmentedBtn(3, 2, 4, L"Cyan",  s.defaultLaserColor == 2, OPT_HIT_LASER_CYAN);
        drawSegmentedBtn(3, 3, 4, L"Gold",  s.defaultLaserColor == 3, OPT_HIT_LASER_GOLD);

        drawRowHeader(4, L"Auto-Enable OCR on Search", L"Automatically enable OCR fallback when searching scanned PDFs");
        drawToggle(4, s.autoOcrSearch, OPT_HIT_AUTO_OCR);
    } else if (info.activeCategory == 2) {
        drawRowHeader(0, L"Default Paper Size", L"Initial paper preset selected in Print Preview (Ctrl+P)");
        drawSegmentedBtn(0, 0, 5, L"A4",     s.defaultPrintPaper == 0, OPT_HIT_PRINT_PAPER_A4);
        drawSegmentedBtn(0, 1, 5, L"Letter", s.defaultPrintPaper == 1, OPT_HIT_PRINT_PAPER_LETTER);
        drawSegmentedBtn(0, 2, 5, L"Legal",  s.defaultPrintPaper == 2, OPT_HIT_PRINT_PAPER_LEGAL);
        drawSegmentedBtn(0, 3, 5, L"A3",     s.defaultPrintPaper == 3, OPT_HIT_PRINT_PAPER_A3);
        drawSegmentedBtn(0, 4, 5, L"A5",     s.defaultPrintPaper == 4, OPT_HIT_PRINT_PAPER_A5);

        drawRowHeader(1, L"Default Orientation", L"Initial page orientation mode in Print Preview");
        drawSegmentedBtn(1, 0, 3, L"Auto",      s.defaultPrintOrientation == PrintUtils::PrintOrientationMode::Auto,      OPT_HIT_PRINT_ORIENT_AUTO);
        drawSegmentedBtn(1, 1, 3, L"Portrait",  s.defaultPrintOrientation == PrintUtils::PrintOrientationMode::Portrait,  OPT_HIT_PRINT_ORIENT_PORT);
        drawSegmentedBtn(1, 2, 3, L"Landscape", s.defaultPrintOrientation == PrintUtils::PrintOrientationMode::Landscape, OPT_HIT_PRINT_ORIENT_LAND);

        drawRowHeader(2, L"Default Print Scale", L"Fit pages to printable bounds or print at actual size");
        drawSegmentedBtn(2, 0, 2, L"Fit",  s.defaultPrintScale == PrintUtils::PrintScaleMode::FitToPage,  OPT_HIT_PRINT_SCALE_FIT);
        drawSegmentedBtn(2, 1, 2, L"100%", s.defaultPrintScale == PrintUtils::PrintScaleMode::ActualSize, OPT_HIT_PRINT_SCALE_ACTUAL);

        drawRowHeader(3, L"Default Print Margins", L"Extra whitespace added inside printable paper area");
        drawSegmentedBtn(3, 0, 3, L"None",   s.defaultPrintMargins == PrintUtils::PrintMarginMode::None,   OPT_HIT_PRINT_MARGIN_NONE);
        drawSegmentedBtn(3, 1, 3, L"Narrow", s.defaultPrintMargins == PrintUtils::PrintMarginMode::Narrow, OPT_HIT_PRINT_MARGIN_NARROW);
        drawSegmentedBtn(3, 2, 3, L"Normal", s.defaultPrintMargins == PrintUtils::PrintMarginMode::Normal, OPT_HIT_PRINT_MARGIN_NORMAL);

        drawRowHeader(4, L"Default Print Color", L"Initial color output mode in Print Preview");
        drawSegmentedBtn(4, 0, 2, L"Color",     s.defaultPrintColor == PrintUtils::PrintColorMode::Color,     OPT_HIT_PRINT_COLOR_ORIG);
        drawSegmentedBtn(4, 1, 2, L"Grayscale", s.defaultPrintColor == PrintUtils::PrintColorMode::Grayscale, OPT_HIT_PRINT_COLOR_GRAY);

        drawRowHeader(5, L"OCR Language Engine", L"Language engine mode for scanned PDF search, TTS, and baking");
        drawSegmentedBtn(5, 0, 3, L"Bilingual", s.ocrLanguage == OcrLanguagePreference::AutoBilingual, OPT_HIT_OCR_LANG_AUTO);
        drawSegmentedBtn(5, 1, 3, L"Arabic",    s.ocrLanguage == OcrLanguagePreference::ArabicOnly,    OPT_HIT_OCR_LANG_AR);
        drawSegmentedBtn(5, 2, 3, L"English",   s.ocrLanguage == OcrLanguagePreference::EnglishOnly,   OPT_HIT_OCR_LANG_EN);
    } else if (info.activeCategory == 3) {
        drawRowHeader(0, L"Default PDF Viewer", L"Register LightPDF in Windows Default Apps for .pdf files");
        drawSegmentedBtn(0, 0, 2, L"Set Default", false, OPT_HIT_SET_DEFAULT);
        drawSegmentedBtn(0, 1, 2, L"Unregister",  false, OPT_HIT_UNREGISTER);

        drawRowHeader(1, L"Keep Recent Files History", L"Track recently opened PDF documents on the welcome screen");
        drawToggle(1, s.keepRecentHistory, OPT_HIT_KEEP_RECENT);

        std::wstring histDesc = L"Remove all saved entries from recent list (" + std::to_wstring(info.recentCount) + L" stored)";
        drawRowHeader(2, L"Clear Recent History", histDesc.c_str());
        drawSegmentedBtn(2, 1, 2, L"Clear History", false, OPT_HIT_CLEAR_RECENT);

        std::wstring dictDesc = std::to_wstring(info.dictEntryCount) + L" terms (+" + std::to_wstring(info.userTermCount) + L" custom) \x2022 dict\\user_terms.txt";
        drawRowHeader(3, L"Custom Dictionary Terms", dictDesc.c_str());
        drawSegmentedBtn(3, 0, 2, L"Edit File", false, OPT_HIT_DICT_OPEN_USER);
        drawSegmentedBtn(3, 1, 2, L"Reload",    false, OPT_HIT_DICT_RELOAD_USER);
    }

    // 6. Footer Divider & Action Buttons
    if (res.brushBorder) {
        ctx->DrawLine(
            D2D1::Point2F(card.left + 24.0f, card.bottom - 54.0f),
            D2D1::Point2F(card.right - 24.0f, card.bottom - 54.0f),
            res.brushBorder, 1.0f
        );
    }

    D2D1_RECT_F resetRect = OptionsOverlayLayout::GetResetBtnRect(card);
    ID2D1SolidColorBrush* resetBg = (info.hoveredId == OPT_HIT_RESET_BTN) ? res.brushBtnHover : res.brushBtnBg;
    if (resetBg) ctx->FillRoundedRectangle(D2D1::RoundedRect(resetRect, 6.0f, 6.0f), resetBg);
    if (res.brushBorder) ctx->DrawRoundedRectangle(D2D1::RoundedRect(resetRect, 6.0f, 6.0f), res.brushBorder, 1.0f);
    if (res.textFormatBtn && res.brushText) {
        const wchar_t* resetStr = L"Reset Defaults";
        ctx->DrawText(resetStr, (UINT32)wcslen(resetStr), res.textFormatBtn, resetRect, res.brushText);
    }

    D2D1_RECT_F doneRect = OptionsOverlayLayout::GetDoneBtnRect(card);
    ID2D1SolidColorBrush* doneBg = (info.hoveredId == OPT_HIT_DONE_BTN) ? res.brushPrimaryBtnHover : res.brushPrimaryBtn;
    if (doneBg) ctx->FillRoundedRectangle(D2D1::RoundedRect(doneRect, 6.0f, 6.0f), doneBg);
    if (res.textFormatBtn && res.brushCardBg) {
        const wchar_t* doneStr = L"Done";
        ctx->DrawText(doneStr, (UINT32)wcslen(doneStr), res.textFormatBtn, doneRect, res.brushCardBg);
    }
}

// =========================================================================
// 13. About Overlay View
// =========================================================================

D2D1_RECT_F AboutOverlayLayout::GetCardRect(float dipWidth, float dipHeight) {
    float left = (std::max)(10.0f, (dipWidth - CARD_W) * 0.5f);
    float top = (std::max)(10.0f, (dipHeight - CARD_H) * 0.5f);
    return D2D1::RectF(left, top, left + CARD_W, top + CARD_H);
}

D2D1_RECT_F AboutOverlayLayout::GetCloseBtnRect(D2D1_RECT_F card) {
    return D2D1::RectF(card.right - 38.0f, card.top + 14.0f, card.right - 14.0f, card.top + 38.0f);
}

D2D1_RECT_F AboutOverlayLayout::GetGithubBtnRect(D2D1_RECT_F card) {
    return D2D1::RectF(card.left + 24.0f, card.bottom - 48.0f, card.left + 144.0f, card.bottom - 18.0f);
}

D2D1_RECT_F AboutOverlayLayout::GetCopyInfoBtnRect(D2D1_RECT_F card) {
    return D2D1::RectF(card.left + 154.0f, card.bottom - 48.0f, card.left + 304.0f, card.bottom - 18.0f);
}

D2D1_RECT_F AboutOverlayLayout::GetOkBtnRect(D2D1_RECT_F card) {
    return D2D1::RectF(card.right - 104.0f, card.bottom - 48.0f, card.right - 24.0f, card.bottom - 18.0f);
}

int AboutOverlayView::HitTest(POINT pt, UINT width, UINT height, float dpi) {
    float dipScale = DpiUtils::Scale(dpi);
    D2D1_POINT_2F ptDip = DpiUtils::ToDip(pt, dpi);
    float dipWidth = (float)width * dipScale;
    float dipHeight = (float)height * dipScale;

    D2D1_RECT_F card = AboutOverlayLayout::GetCardRect(dipWidth, dipHeight);
    if (!DpiUtils::PointInRect(ptDip.x, ptDip.y, card)) return ABOUT_HIT_OUTSIDE;

    if (DpiUtils::PointInRect(ptDip.x, ptDip.y, AboutOverlayLayout::GetCloseBtnRect(card))) return ABOUT_HIT_CLOSE_BTN;
    if (DpiUtils::PointInRect(ptDip.x, ptDip.y, AboutOverlayLayout::GetGithubBtnRect(card))) return ABOUT_HIT_GITHUB_BTN;
    if (DpiUtils::PointInRect(ptDip.x, ptDip.y, AboutOverlayLayout::GetCopyInfoBtnRect(card))) return ABOUT_HIT_COPY_INFO_BTN;
    if (DpiUtils::PointInRect(ptDip.x, ptDip.y, AboutOverlayLayout::GetOkBtnRect(card))) return ABOUT_HIT_OK_BTN;

    return ABOUT_HIT_CARD;
}

void AboutOverlayView::Render(
    ID2D1DeviceContext* ctx,
    const AboutOverlayRenderInfo& info,
    float dipWidth,
    float dipHeight,
    const AboutOverlayResources& res
) {
    if (!ctx) return;

    D2D1_RECT_F card = AboutOverlayLayout::GetCardRect(dipWidth, dipHeight);
    DrawModalCardChrome(ctx, dipWidth, dipHeight, card,
        res.brushBackdrop, res.brushShadow, res.brushCardBg, res.brushBorder);

    // 1. Header: App Name "LightPDF" (left-aligned at card.left + 24.0f)
    D2D1_RECT_F titleRect = D2D1::RectF(card.left + 24.0f, card.top + 16.0f, card.left + 120.0f, card.top + 42.0f);
    const wchar_t* titleStr = L"LightPDF";
    if (res.textFormatTitle && res.brushText) {
        ctx->DrawText(titleStr, (UINT32)wcslen(titleStr), res.textFormatTitle, titleRect, res.brushText);
    }

    // Version pill badge (e.g. "v2.9.1") - positioned right after title
    float pillLeft = card.left + 114.0f;
    float pillTop = card.top + 19.0f;
    float pillRight = pillLeft + 58.0f;
    float pillBottom = pillTop + 20.0f;
    D2D1_RECT_F pillRect = D2D1::RectF(pillLeft, pillTop, pillRight, pillBottom);
    if (res.brushSuccess) {
        ctx->FillRoundedRectangle(D2D1::RoundedRect(pillRect, 4.0f, 4.0f), res.brushSuccess);
    }
    if (res.textFormatBtn && res.brushText) {
        std::wstring verStr = info.version.empty() ? L"v2.9.1" : info.version;
        ctx->DrawText(verStr.c_str(), (UINT32)verStr.length(), res.textFormatBtn, pillRect, res.brushText);
    }

    // Close button [×] (top-right)
    D2D1_RECT_F closeRect = AboutOverlayLayout::GetCloseBtnRect(card);
    if (info.hoveredId == ABOUT_HIT_CLOSE_BTN && res.brushCloseHover) {
        ctx->FillRoundedRectangle(D2D1::RoundedRect(closeRect, 4.0f, 4.0f), res.brushCloseHover);
    }
    if (res.textFormatClose) {
        const wchar_t* closeSym = L"\x00D7";
        ctx->DrawText(closeSym, 1, res.textFormatClose, closeRect,
            (info.hoveredId == ABOUT_HIT_CLOSE_BTN) ? res.brushText : res.brushSubText);
    }

    // Subtitle tagline (left-aligned under title at card.left + 24.0f)
    D2D1_RECT_F subRect = D2D1::RectF(card.left + 24.0f, card.top + 44.0f, card.right - 24.0f, card.top + 64.0f);
    const wchar_t* subStr = L"Ultra-Fast, Minimalist, Hardware-Accelerated PDF Viewer for Windows";
    if (res.textFormatSubtitle && res.brushSubText) {
        ctx->DrawText(subStr, (UINT32)wcslen(subStr), res.textFormatSubtitle, subRect, res.brushSubText);
    }

    // Top Divider Line
    if (res.brushBorder) {
        ctx->DrawLine(
            D2D1::Point2F(card.left + 24.0f, card.top + 70.0f),
            D2D1::Point2F(card.right - 24.0f, card.top + 70.0f),
            res.brushBorder, 1.0f
        );
    }

    // 2. Specifications Section
    D2D1_RECT_F secSpecRect = D2D1::RectF(card.left + 24.0f, card.top + 78.0f, card.right - 24.0f, card.top + 98.0f);
    const wchar_t* secSpecStr = L"ARCHITECTURE & SPECIFICATIONS";
    if (res.textFormatSection && res.brushAccent) {
        ctx->DrawText(secSpecStr, (UINT32)wcslen(secSpecStr), res.textFormatSection, secSpecRect, res.brushAccent);
    }

    struct SpecRow {
        const wchar_t* label;
        const wchar_t* val;
    };
    static const SpecRow specs[] = {
        { L"Rendering Engine:",   L"Direct2D 1.1 / Direct3D 11 (Hardware Accelerated)" },
        { L"Runtime Model:",      L"Native Win32 x64 \x2022 C++20 \x2022 Zero Runtime DLLs" },
        { L"Security Hardening:", L"Control Flow Guard (CFG) \x2022 Shadow Stack (CET) \x2022 DEP \x2022 ASLR" },
        { L"Core Capabilities:",  L"Multilingual OCR \x2022 AES Decryptor \x2022 SAPI TTS \x2022 Tech Dictionary" }
    };

    float ySpec = card.top + 102.0f;
    float rowH = 21.0f;
    float labelWidth = 126.0f;
    for (const auto& sp : specs) {
        D2D1_RECT_F lblRect = D2D1::RectF(card.left + 24.0f, ySpec, card.left + 24.0f + labelWidth, ySpec + rowH);
        D2D1_RECT_F valRect = D2D1::RectF(card.left + 24.0f + labelWidth + 12.0f, ySpec, card.right - 24.0f, ySpec + rowH);

        if (res.textFormatLabel && res.brushSubText) {
            ctx->DrawText(sp.label, (UINT32)wcslen(sp.label), res.textFormatLabel, lblRect, res.brushSubText);
        }
        if (res.textFormatValue && res.brushText) {
            ctx->DrawText(sp.val, (UINT32)wcslen(sp.val), res.textFormatValue, valRect, res.brushText);
        }
        ySpec += rowH;
    }

    // 3. Hardware & System Diagnostics Box (Sleek dark container)
    float diagBoxTop = card.top + 196.0f;
    float diagBoxH = 72.0f;
    D2D1_RECT_F diagRect = D2D1::RectF(card.left + 24.0f, diagBoxTop, card.right - 24.0f, diagBoxTop + diagBoxH);
    if (res.brushContainerBg) {
        ctx->FillRoundedRectangle(D2D1::RoundedRect(diagRect, 6.0f, 6.0f), res.brushContainerBg);
    }
    if (res.brushBorder) {
        ctx->DrawRoundedRectangle(D2D1::RoundedRect(diagRect, 6.0f, 6.0f), res.brushBorder, 1.0f);
    }

    D2D1_RECT_F diagTitleRect = D2D1::RectF(diagRect.left + 14.0f, diagRect.top + 8.0f, diagRect.right - 14.0f, diagRect.top + 26.0f);
    const wchar_t* diagTitleStr = L"HARDWARE & DISPLAY";
    if (res.textFormatSection && res.brushAccent) {
        ctx->DrawText(diagTitleStr, (UINT32)wcslen(diagTitleStr), res.textFormatSection, diagTitleRect, res.brushAccent);
    }

    std::wstring gpuStr = L"GPU: " + (info.gpuAdapterName.empty() ? std::wstring(L"Direct3D 11 Compatible Adapter") : info.gpuAdapterName);
    D2D1_RECT_F gpuRect = D2D1::RectF(diagRect.left + 14.0f, diagRect.top + 27.0f, diagRect.right - 14.0f, diagRect.top + 46.0f);
    if (res.textFormatValue && res.brushText) {
        ctx->DrawText(gpuStr.c_str(), (UINT32)gpuStr.length(), res.textFormatValue, gpuRect, res.brushText);
    }

    wchar_t dpiBuf[128];
    swprintf_s(dpiBuf, L"Display Scaling: %d%% (%d DPI) \x2022 Footprint: < 1.2 MB Standalone",
        (int)std::round(info.dpiScale * 100.0f), (int)std::round(info.dpiScale * 96.0f));
    D2D1_RECT_F dpiRect = D2D1::RectF(diagRect.left + 14.0f, diagRect.top + 46.0f, diagRect.right - 14.0f, diagRect.top + 65.0f);
    if (res.textFormatValue && res.brushSubText) {
        ctx->DrawText(dpiBuf, (UINT32)wcslen(dpiBuf), res.textFormatValue, dpiRect, res.brushSubText);
    }

    // 4. Copyright & License (Centered footer text)
    D2D1_RECT_F copyRect = D2D1::RectF(card.left + 24.0f, card.top + 284.0f, card.right - 24.0f, card.top + 322.0f);
    const wchar_t* copyStr = L"Copyright \x00A9 2026 Ahmed Amer Shahin. All rights reserved.\nReleased under the MIT License (Open Source Software).";
    if (res.textFormatFooter && res.brushSubText) {
        ctx->DrawText(copyStr, (UINT32)wcslen(copyStr), res.textFormatFooter, copyRect, res.brushSubText);
    }

    // Bottom Divider Line
    if (res.brushBorder) {
        ctx->DrawLine(
            D2D1::Point2F(card.left + 24.0f, card.bottom - 58.0f),
            D2D1::Point2F(card.right - 24.0f, card.bottom - 58.0f),
            res.brushBorder, 1.0f
        );
    }

    // 5. Action Buttons (GitHub Repo, Copy Diagnostics, OK)
    // GitHub Repo button
    D2D1_RECT_F gitRect = AboutOverlayLayout::GetGithubBtnRect(card);
    bool gitHov = (info.hoveredId == ABOUT_HIT_GITHUB_BTN);
    ID2D1SolidColorBrush* gitBg = gitHov ? res.brushBtnHover : res.brushBtnBg;
    if (gitBg) ctx->FillRoundedRectangle(D2D1::RoundedRect(gitRect, 5.0f, 5.0f), gitBg);
    if (res.brushBorder) ctx->DrawRoundedRectangle(D2D1::RoundedRect(gitRect, 5.0f, 5.0f), res.brushBorder, 1.0f);
    const wchar_t* gitStr = L"GitHub Repo";
    if (res.textFormatBtn) {
        ctx->DrawText(gitStr, (UINT32)wcslen(gitStr), res.textFormatBtn, gitRect,
            gitHov ? res.brushText : res.brushAccent);
    }

    // Copy Diagnostics button
    D2D1_RECT_F copyBtnRect = AboutOverlayLayout::GetCopyInfoBtnRect(card);
    bool copyHov = (info.hoveredId == ABOUT_HIT_COPY_INFO_BTN);
    ID2D1SolidColorBrush* copyBg = copyHov ? res.brushBtnHover : res.brushBtnBg;
    if (copyBg) ctx->FillRoundedRectangle(D2D1::RoundedRect(copyBtnRect, 5.0f, 5.0f), copyBg);
    if (res.brushBorder) ctx->DrawRoundedRectangle(D2D1::RoundedRect(copyBtnRect, 5.0f, 5.0f), res.brushBorder, 1.0f);
    const wchar_t* copyBtnStr = L"Copy Diagnostics";
    if (res.textFormatBtn) {
        ctx->DrawText(copyBtnStr, (UINT32)wcslen(copyBtnStr), res.textFormatBtn, copyBtnRect,
            copyHov ? res.brushText : res.brushSubText);
    }

    // Primary OK button (Centered "OK" text)
    D2D1_RECT_F okRect = AboutOverlayLayout::GetOkBtnRect(card);
    bool okHov = (info.hoveredId == ABOUT_HIT_OK_BTN);
    ID2D1SolidColorBrush* okBg = okHov ? res.brushPrimaryBtnHover : res.brushPrimaryBtn;
    if (okBg) ctx->FillRoundedRectangle(D2D1::RoundedRect(okRect, 5.0f, 5.0f), okBg);
    const wchar_t* okStr = L"OK";
    if (res.textFormatBtn && res.brushText) {
        ctx->DrawText(okStr, (UINT32)wcslen(okStr), res.textFormatBtn, okRect, res.brushText);
    }
}

// =========================================================================
// 14. Print Preview Overlay View
// =========================================================================

PrintPreviewUiId PrintPreviewView::HitTest(
    POINT pt,
    float dpi,
    const std::vector<PrintPreviewHitBox>& hitBoxes,
    D2D1_RECT_F cardRect,
    int& outDropdownIdx
) {
    outDropdownIdx = -1;
    D2D1_POINT_2F ptDip = DpiUtils::ToDip(pt, dpi);

    // Reverse z-order so open dropdown popups always intercept clicks before controls underneath
    for (size_t i = hitBoxes.size(); i > 0; --i) {
        const auto& box = hitBoxes[i - 1];
        if (DpiUtils::PointInRect(ptDip.x, ptDip.y, box.rect)) {
            if (box.id == PrintPreviewUiId::DropdownItem) {
                outDropdownIdx = box.itemIndex;
            }
            return box.id;
        }
    }

    if (DpiUtils::PointInRect(ptDip.x, ptDip.y, cardRect)) {
        return PrintPreviewUiId::CardBody;
    }
    return PrintPreviewUiId::Backdrop;
}

void PrintPreviewView::Render(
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
) {
    outHitBoxes.clear();
    outDropdownRect = D2D1::RectF(0.0f, 0.0f, 0.0f, 0.0f);
    outPreviewAreaRect = D2D1::RectF(0.0f, 0.0f, 0.0f, 0.0f);
    if (!ctx) return;

    float cardW = (std::min)(960.0f, (std::max)(420.0f, dipWidth - 24.0f));
    float cardH = (std::min)(636.0f, (std::max)(360.0f, dipHeight - 24.0f));
    float cardX = (dipWidth - cardW) * 0.5f;
    float cardY = (dipHeight - cardH) * 0.5f;
    D2D1_RECT_F card = D2D1::RectF(cardX, cardY, cardX + cardW, cardY + cardH);
    outCardRect = card;

    // 1. Modal Backdrop & Card Chrome
    DrawModalCardChrome(ctx, dipWidth, dipHeight, card, res.brushBackdrop, res.brushShadow, res.brushCardBg, res.brushBorder);

    // 2. Header Bar
    D2D1_RECT_F titleRect = D2D1::RectF(card.left + 22.0f, card.top + 10.0f, card.right - 60.0f, card.top + 34.0f);
    const wchar_t* titleStr = L"Print Preview";
    if (res.textFormatTitle && res.brushText) {
        ctx->DrawText(titleStr, (UINT32)wcslen(titleStr), res.textFormatTitle, titleRect, res.brushText);
    }

    std::wstring subStr = state.docName + L"  \x2022  " + std::to_wstring(state.totalPages) +
                          ((state.totalPages == 1) ? L" page" : L" pages");
    D2D1_RECT_F subRect = D2D1::RectF(card.left + 22.0f, card.top + 33.0f, card.right - 60.0f, card.top + 51.0f);
    if (res.textFormatSubtitle && res.brushSubText) {
        ctx->DrawText(subStr.c_str(), (UINT32)subStr.length(), res.textFormatSubtitle, subRect, res.brushSubText, D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }

    // Close Button [×]
    D2D1_RECT_F closeRect = D2D1::RectF(card.right - 40.0f, card.top + 13.0f, card.right - 14.0f, card.top + 39.0f);
    outHitBoxes.push_back({ PrintPreviewUiId::CloseModal, -1, closeRect });
    bool closeHov = (state.hoveredId == PrintPreviewUiId::CloseModal);
    if (closeHov && res.brushDanger) {
        ctx->FillRoundedRectangle(D2D1::RoundedRect(closeRect, 4.0f, 4.0f), res.brushDanger);
    }
    if (res.textFormatClose) {
        const wchar_t* closeSym = L"\x00D7";
        ctx->DrawText(closeSym, 1, res.textFormatClose, closeRect, closeHov ? res.brushText : res.brushSubText);
    }

    float divY = card.top + 54.0f;
    if (res.brushBorder) {
        ctx->DrawLine(D2D1::Point2F(card.left + 16.0f, divY), D2D1::Point2F(card.right - 16.0f, divY), res.brushBorder, 1.0f);
    }

    // 3. Split-Pane Geometry
    float sidebarW = 316.0f;
    float vDivX = card.right - sidebarW - 14.0f;
    float leftX = card.left + 18.0f;
    float leftY = divY + 12.0f;
    float leftW = (std::max)(120.0f, vDivX - leftX - 14.0f);
    float leftH = (std::max)(120.0f, card.bottom - leftY - 12.0f);
    outPreviewAreaRect = D2D1::RectF(leftX, leftY, leftX + leftW, leftY + leftH);

    if (res.brushBorder) {
        ctx->DrawLine(D2D1::Point2F(vDivX, divY + 10.0f), D2D1::Point2F(vDivX, card.bottom - 14.0f), res.brushBorder, 1.0f);
    }

    // 4. Left Pane: Live Virtual Paper Sheet
    uint8_t normTurns = RotationUtils::NormalizeQuarterTurns(previewRotationTurns);
    D2D1_SIZE_F effSize = RotationUtils::GetRotatedSize(previewIntrinsicSize, normTurns);
    if (effSize.width <= 0.0f || effSize.height <= 0.0f) {
        effSize = D2D1::SizeF(595.0f, 842.0f);
    }

    const auto& presets = PrintUtils::GetPaperPresets();
    int pIdx = std::clamp(state.paperPresetIdx, 0, static_cast<int>(presets.size()) - 1);
    const auto& preset = presets[pIdx];

    short effOrient = DMORIENT_PORTRAIT;
    if (state.orientation == PrintUtils::PrintOrientationMode::Landscape) {
        effOrient = DMORIENT_LANDSCAPE;
    } else if (state.orientation == PrintUtils::PrintOrientationMode::Auto) {
        effOrient = PrintUtils::DetectOrientation(effSize);
    }
    bool isLandscape = (effOrient == DMORIENT_LANDSCAPE);
    float pwMm = isLandscape ? preset.heightMm : preset.widthMm;
    float phMm = isLandscape ? preset.widthMm : preset.heightMm;
    float paperAspect = pwMm / phMm;

    float pagerReserveH = 62.0f;
    float availW = (std::max)(40.0f, leftW - 24.0f);
    float availH = (std::max)(40.0f, leftH - pagerReserveH);
    float paperW = availW;
    float paperH = availH;
    if (availW / availH > paperAspect) {
        paperH = availH;
        paperW = paperH * paperAspect;
    } else {
        paperW = availW;
        paperH = paperW / paperAspect;
    }

    float paperX = leftX + (leftW - paperW) * 0.5f;
    float paperY = leftY + (availH - paperH) * 0.5f;
    D2D1_RECT_F paperRect = D2D1::RectF(paperX, paperY, paperX + paperW, paperY + paperH);

    // Shadow & White Paper Sheet
    if (res.brushShadow) {
        ctx->FillRectangle(D2D1::RectF(paperRect.left + 4.0f, paperRect.top + 4.0f, paperRect.right + 4.0f, paperRect.bottom + 4.0f), res.brushShadow);
    }
    if (res.brushPaper) {
        ctx->FillRectangle(paperRect, res.brushPaper);
    }
    if (res.brushBorder) {
        ctx->DrawRectangle(paperRect, res.brushBorder, 1.0f);
    }

    // Printable Margin Box
    float marginMm = 0.0f;
    if (state.marginMode == PrintUtils::PrintMarginMode::Narrow) marginMm = 6.35f;
    else if (state.marginMode == PrintUtils::PrintMarginMode::Normal) marginMm = 12.7f;

    float mmToDip = paperW / pwMm;
    float marginDip = marginMm * mmToDip;
    D2D1_RECT_F marginRect = D2D1::RectF(
        paperRect.left + marginDip,
        paperRect.top + marginDip,
        paperRect.right - marginDip,
        paperRect.bottom - marginDip
    );
    if (marginRect.right <= marginRect.left || marginRect.bottom <= marginRect.top) {
        marginRect = paperRect;
    }

    if (marginMm > 0.0f && res.brushBorder) {
        ctx->DrawRectangle(marginRect, res.brushBorder, 0.75f);
    }

    // Render Live Preview Bitmap or Inline Validation Banner
    if (!state.rangeError.empty()) {
        D2D1_RECT_F errRect = D2D1::RectF(paperRect.left + 16.0f, paperRect.top + 16.0f, paperRect.right - 16.0f, paperRect.bottom - 16.0f);
        if (res.textFormatFooter && res.brushDanger) {
            std::wstring errMsg = L"Invalid page range\n\n" + state.rangeError;
            ctx->DrawText(errMsg.c_str(), (UINT32)errMsg.length(), res.textFormatFooter, errRect, res.brushDanger);
        }
    } else if (previewBitmap && previewIntrinsicSize.width > 0.0f && previewIntrinsicSize.height > 0.0f) {
        float mw = marginRect.right - marginRect.left;
        float mh = marginRect.bottom - marginRect.top;
        float effAspect = effSize.width / effSize.height;
        float marginAspect = mw / mh;

        float destW = mw;
        float destH = mh;
        if (state.scaleMode == PrintUtils::PrintScaleMode::FitToPage) {
            if (marginAspect > effAspect) {
                destH = mh;
                destW = destH * effAspect;
            } else {
                destW = mw;
                destH = destW / effAspect;
            }
        } else {
            // Actual Size (100%): 72 PDF points = 25.4 mm
            float physW_mm = (effSize.width / 72.0f) * 25.4f;
            float physH_mm = (effSize.height / 72.0f) * 25.4f;
            destW = physW_mm * mmToDip;
            destH = physH_mm * mmToDip;
        }

        float destX = marginRect.left + (mw - destW) * 0.5f;
        float destY = marginRect.top + (mh - destH) * 0.5f;
        float intrinsicDrawW = (normTurns == 1 || normTurns == 3) ? destH : destW;
        float intrinsicDrawH = (normTurns == 1 || normTurns == 3) ? destW : destH;

        ctx->PushAxisAlignedClip(marginRect, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

        D2D1::Matrix3x2F prevTransform;
        ctx->GetTransform(&prevTransform);
        D2D1::Matrix3x2F pageMat = RotationUtils::BuildPageDisplayMatrix(normTurns, intrinsicDrawW, intrinsicDrawH, destX, destY);
        ctx->SetTransform(pageMat * prevTransform);

        D2D1_RECT_F localRect = D2D1::RectF(0.0f, 0.0f, intrinsicDrawW, intrinsicDrawH);
        if (state.colorMode == PrintUtils::PrintColorMode::Grayscale && res.colorMatrixEffect) {
            D2D1_MATRIX_5X4_F grayMat = D2D1::Matrix5x4F(
                0.2126f, 0.2126f, 0.2126f, 0.0f,
                0.7152f, 0.7152f, 0.7152f, 0.0f,
                0.0722f, 0.0722f, 0.0722f, 0.0f,
                0.0f,    0.0f,    0.0f,    1.0f,
                0.0f,    0.0f,    0.0f,    0.0f
            );
            res.colorMatrixEffect->SetInput(0, previewBitmap);
            res.colorMatrixEffect->SetValue(D2D1_COLORMATRIX_PROP_COLOR_MATRIX, grayMat);
            D2D1_SIZE_F bmpSz = previewBitmap->GetSize();
            if (bmpSz.width > 0.0f && bmpSz.height > 0.0f) {
                D2D1::Matrix3x2F scaleMat = D2D1::Matrix3x2F::Scale(intrinsicDrawW / bmpSz.width, intrinsicDrawH / bmpSz.height);
                ctx->SetTransform(scaleMat * pageMat * prevTransform);
                ctx->DrawImage(res.colorMatrixEffect, D2D1::Point2F(0.0f, 0.0f));
            }
            res.colorMatrixEffect->SetInput(0, nullptr);
        } else {
            ctx->DrawBitmap(previewBitmap, localRect, 1.0f, D2D1_INTERPOLATION_MODE_LINEAR);
        }

        ctx->SetTransform(prevTransform);
        ctx->PopAxisAlignedClip();
    } else if (res.textFormatFooter && res.brushSubText) {
        const wchar_t* loadStr = L"Rendering preview...";
        ctx->DrawText(loadStr, (UINT32)wcslen(loadStr), res.textFormatFooter, paperRect, res.brushSubText);
    }

    // Inline Preview Pager Bar
    float pagerY = card.bottom - 58.0f;
    float pagerCenterX = leftX + leftW * 0.5f;
    D2D1_RECT_F prevBtn = D2D1::RectF(pagerCenterX - 118.0f, pagerY, pagerCenterX - 88.0f, pagerY + 26.0f);
    D2D1_RECT_F nextBtn = D2D1::RectF(pagerCenterX + 88.0f, pagerY, pagerCenterX + 118.0f, pagerY + 26.0f);
    D2D1_RECT_F pageLbl = D2D1::RectF(pagerCenterX - 84.0f, pagerY, pagerCenterX + 84.0f, pagerY + 26.0f);

    bool canPrev = (!state.resolvedPages.empty() && state.previewPos > 0);
    bool canNext = (!state.resolvedPages.empty() && state.previewPos + 1 < state.resolvedPages.size());

    outHitBoxes.push_back({ PrintPreviewUiId::PreviewPrev, -1, prevBtn });
    outHitBoxes.push_back({ PrintPreviewUiId::PreviewNext, -1, nextBtn });

    auto drawPagerBtn = [&](const D2D1_RECT_F& r, const wchar_t* sym, bool enabled, bool hov) {
        ID2D1SolidColorBrush* bg = (enabled && hov) ? res.brushBtnHover : res.brushBtnBg;
        if (bg) ctx->FillRoundedRectangle(D2D1::RoundedRect(r, 4.0f, 4.0f), bg);
        if (res.brushBorder) ctx->DrawRoundedRectangle(D2D1::RoundedRect(r, 4.0f, 4.0f), res.brushBorder, 1.0f);
        if (res.textFormatBtn) {
            ctx->DrawText(sym, 1, res.textFormatBtn, r, enabled ? res.brushText : res.brushSubText);
        }
    };
    drawPagerBtn(prevBtn, L"\x25C0", canPrev, state.hoveredId == PrintPreviewUiId::PreviewPrev);
    drawPagerBtn(nextBtn, L"\x25B6", canNext, state.hoveredId == PrintPreviewUiId::PreviewNext);

    wchar_t pagerBuf[96];
    if (state.resolvedPages.empty()) {
        swprintf_s(pagerBuf, L"0 / 0 pages");
    } else {
        uint32_t docP1 = state.resolvedPages[(std::min)(state.previewPos, state.resolvedPages.size() - 1)] + 1;
        swprintf_s(pagerBuf, L"%zu of %zu  (p. %u)", state.previewPos + 1, state.resolvedPages.size(), docP1);
    }
    if (res.textFormatBtn && res.brushText) {
        ctx->DrawText(pagerBuf, (UINT32)wcslen(pagerBuf), res.textFormatBtn, pageLbl, res.brushText);
    }

    // Preview Summary Footer
    const wchar_t* shortPaper = (pIdx == 0) ? L"A4" : (pIdx == 1) ? L"Letter" : (pIdx == 2) ? L"Legal" : (pIdx == 3) ? L"A3" : L"A5";
    std::wstring orientLabel = (state.orientation == PrintUtils::PrintOrientationMode::Auto)
        ? (isLandscape ? L"Auto (Landscape)" : L"Auto (Portrait)")
        : (isLandscape ? L"Landscape" : L"Portrait");
    const wchar_t* scaleLabel = (state.scaleMode == PrintUtils::PrintScaleMode::FitToPage) ? L"Fit" : L"100%";
    size_t sheetCount = state.resolvedPages.size() * static_cast<size_t>(state.copies);

    wchar_t footerBuf[192];
    if (!state.rangeError.empty()) {
        swprintf_s(footerBuf, L"%s \x2022 %s \x2022 Fix page range to print", shortPaper, orientLabel.c_str());
    } else {
        swprintf_s(footerBuf, L"%s \x2022 %s \x2022 %s \x2022 %zu \x00D7 %lu = %zu %s%s",
            shortPaper,
            orientLabel.c_str(),
            scaleLabel,
            state.resolvedPages.size(),
            static_cast<unsigned long>(state.copies),
            sheetCount,
            (sheetCount == 1) ? L"sheet" : L"sheets",
            (state.copies > 1) ? (state.collate ? L" (Collated)" : L" (Uncollated)") : L""
        );
    }
    D2D1_RECT_F footerRect = D2D1::RectF(leftX, card.bottom - 29.0f, leftX + leftW, card.bottom - 10.0f);
    if (res.textFormatFooter && res.brushSubText) {
        ctx->DrawText(footerBuf, (UINT32)wcslen(footerBuf), res.textFormatFooter, footerRect, res.brushSubText);
    }

    // 5. Right Sidebar Controls
    float sideX = vDivX + 14.0f;
    float sideW = card.right - 18.0f - sideX;
    float curY = divY + 12.0f;

    auto drawLabel = [&](const wchar_t* txt) {
        D2D1_RECT_F r = D2D1::RectF(sideX, curY, sideX + sideW, curY + 14.0f);
        if (res.textFormatSection && res.brushSubText) {
            ctx->DrawText(txt, (UINT32)wcslen(txt), res.textFormatSection, r, res.brushSubText);
        }
        curY += 16.0f;
    };

    auto drawPillRow = [&](const std::vector<std::tuple<const wchar_t*, PrintPreviewUiId, bool>>& items, float gap = 5.0f) {
        float h = 26.0f;
        float n = static_cast<float>(items.size());
        float w = (sideW - gap * (n - 1.0f)) / n;
        for (size_t i = 0; i < items.size(); ++i) {
            const auto& [lbl, id, active] = items[i];
            D2D1_RECT_F r = D2D1::RectF(sideX + i * (w + gap), curY, sideX + i * (w + gap) + w, curY + h);
            outHitBoxes.push_back({ id, -1, r });
            bool hov = (state.hoveredId == id);
            ID2D1SolidColorBrush* bg = active ? res.brushActivePill : (hov ? res.brushBtnHover : res.brushBtnBg);
            ID2D1SolidColorBrush* brd = active ? res.brushAccent : res.brushBorder;
            if (bg) ctx->FillRoundedRectangle(D2D1::RoundedRect(r, 4.0f, 4.0f), bg);
            if (brd) ctx->DrawRoundedRectangle(D2D1::RoundedRect(r, 4.0f, 4.0f), brd, active ? 1.5f : 1.0f);
            if (res.textFormatBtn) {
                ctx->DrawText(lbl, (UINT32)wcslen(lbl), res.textFormatBtn, r, active ? res.brushText : res.brushSubText);
            }
        }
        curY += h + 9.0f;
    };

    // Printer Selector + Preferences Button
    drawLabel(L"PRINTER");
    D2D1_RECT_F printerBtnRect = D2D1::RectF(sideX, curY, sideX + sideW - 72.0f, curY + 28.0f);
    D2D1_RECT_F prefsBtnRect = D2D1::RectF(sideX + sideW - 66.0f, curY, sideX + sideW, curY + 28.0f);
    outHitBoxes.push_back({ PrintPreviewUiId::PrinterDropdown, -1, printerBtnRect });
    outHitBoxes.push_back({ PrintPreviewUiId::PrinterPrefs, -1, prefsBtnRect });

    bool printerOpen = (state.openDropdown == PrintPreviewDropdown::Printer);
    bool printerHov = (state.hoveredId == PrintPreviewUiId::PrinterDropdown);
    if (res.brushInputBg) ctx->FillRoundedRectangle(D2D1::RoundedRect(printerBtnRect, 4.0f, 4.0f), res.brushInputBg);
    if (res.brushBorder || res.brushAccent) {
        ctx->DrawRoundedRectangle(D2D1::RoundedRect(printerBtnRect, 4.0f, 4.0f),
            (printerOpen || printerHov) ? res.brushAccent : res.brushBorder, printerOpen ? 1.5f : 1.0f);
    }
    std::wstring printerLbl = state.printers.empty()
        ? L"(No printers)"
        : state.printers[std::clamp(state.selectedPrinterIdx, 0, static_cast<int>(state.printers.size()) - 1)];
    if (res.textFormatInput && res.brushText) {
        D2D1_RECT_F txtR = D2D1::RectF(printerBtnRect.left + 8.0f, printerBtnRect.top, printerBtnRect.right - 20.0f, printerBtnRect.bottom);
        ctx->DrawText(printerLbl.c_str(), (UINT32)printerLbl.length(), res.textFormatInput, txtR, res.brushText, D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }
    if (res.textFormatBtn && res.brushSubText) {
        D2D1_RECT_F chevR = D2D1::RectF(printerBtnRect.right - 20.0f, printerBtnRect.top, printerBtnRect.right - 4.0f, printerBtnRect.bottom);
        ctx->DrawText(printerOpen ? L"\x25B4" : L"\x25BE", 1, res.textFormatBtn, chevR, res.brushSubText);
    }

    bool prefsHov = (state.hoveredId == PrintPreviewUiId::PrinterPrefs);
    ID2D1SolidColorBrush* prefsBg = prefsHov ? res.brushBtnHover : res.brushBtnBg;
    if (prefsBg) ctx->FillRoundedRectangle(D2D1::RoundedRect(prefsBtnRect, 4.0f, 4.0f), prefsBg);
    if (res.brushBorder) ctx->DrawRoundedRectangle(D2D1::RoundedRect(prefsBtnRect, 4.0f, 4.0f), res.brushBorder, 1.0f);
    if (res.textFormatBtn && res.brushText) {
        ctx->DrawText(L"Prefs...", 8, res.textFormatBtn, prefsBtnRect, res.brushText);
    }
    curY += 37.0f;

    // Paper Size Dropdown
    drawLabel(L"PAPER SIZE");
    D2D1_RECT_F paperBtnRect = D2D1::RectF(sideX, curY, sideX + sideW, curY + 28.0f);
    outHitBoxes.push_back({ PrintPreviewUiId::PaperDropdown, -1, paperBtnRect });
    bool paperOpen = (state.openDropdown == PrintPreviewDropdown::PaperSize);
    bool paperHov = (state.hoveredId == PrintPreviewUiId::PaperDropdown);
    if (res.brushInputBg) ctx->FillRoundedRectangle(D2D1::RoundedRect(paperBtnRect, 4.0f, 4.0f), res.brushInputBg);
    ctx->DrawRoundedRectangle(D2D1::RoundedRect(paperBtnRect, 4.0f, 4.0f),
        (paperOpen || paperHov) ? res.brushAccent : res.brushBorder, paperOpen ? 1.5f : 1.0f);
    if (res.textFormatInput && res.brushText) {
        D2D1_RECT_F txtR = D2D1::RectF(paperBtnRect.left + 8.0f, paperBtnRect.top, paperBtnRect.right - 20.0f, paperBtnRect.bottom);
        ctx->DrawText(preset.name, (UINT32)wcslen(preset.name), res.textFormatInput, txtR, res.brushText, D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }
    if (res.textFormatBtn && res.brushSubText) {
        D2D1_RECT_F chevR = D2D1::RectF(paperBtnRect.right - 20.0f, paperBtnRect.top, paperBtnRect.right - 4.0f, paperBtnRect.bottom);
        ctx->DrawText(paperOpen ? L"\x25B4" : L"\x25BE", 1, res.textFormatBtn, chevR, res.brushSubText);
    }
    curY += 37.0f;

    // Pages Range Mode + Custom Input
    drawLabel(L"PAGES");
    drawPillRow({
        { L"All",     PrintPreviewUiId::PagesAll,     state.rangeMode == PrintUtils::PrintPageRangeMode::All },
        { L"Current", PrintPreviewUiId::PagesCurrent, state.rangeMode == PrintUtils::PrintPageRangeMode::Current },
        { L"Custom",  PrintPreviewUiId::PagesCustom,  state.rangeMode == PrintUtils::PrintPageRangeMode::Custom }
    });

    D2D1_RECT_F rangeBoxRect = D2D1::RectF(sideX, curY - 3.0f, sideX + sideW, curY + 25.0f);
    outHitBoxes.push_back({ PrintPreviewUiId::PagesRangeInput, -1, rangeBoxRect });
    bool rangeFocused = (state.activeEditField == PrintPreviewEditField::PageRange);
    bool hasRangeErr = !state.rangeError.empty();
    if (res.brushInputBg) ctx->FillRoundedRectangle(D2D1::RoundedRect(rangeBoxRect, 4.0f, 4.0f), res.brushInputBg);
    ctx->DrawRoundedRectangle(D2D1::RoundedRect(rangeBoxRect, 4.0f, 4.0f),
        hasRangeErr ? res.brushDanger : (rangeFocused ? res.brushAccent : res.brushBorder),
        (rangeFocused || hasRangeErr) ? 1.5f : 1.0f);
    std::wstring rangeDisplay = rangeFocused ? (state.rangeInput + L"|")
        : (state.rangeMode == PrintUtils::PrintPageRangeMode::All
            ? (L"All (1-" + std::to_wstring(state.totalPages) + L")")
            : (state.rangeMode == PrintUtils::PrintPageRangeMode::Current
                ? (L"Page " + std::to_wstring(state.currentDocPage + 1))
                : state.rangeInput));
    if (res.textFormatInput) {
        D2D1_RECT_F txtR = D2D1::RectF(rangeBoxRect.left + 8.0f, rangeBoxRect.top, rangeBoxRect.right - 8.0f, rangeBoxRect.bottom);
        ID2D1SolidColorBrush* txtBrush = (state.rangeMode == PrintUtils::PrintPageRangeMode::Custom || rangeFocused)
            ? res.brushText : res.brushSubText;
        ctx->DrawText(rangeDisplay.c_str(), (UINT32)rangeDisplay.length(), res.textFormatInput, txtR, txtBrush, D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }
    curY += 34.0f;

    // Orientation
    drawLabel(L"ORIENTATION");
    drawPillRow({
        { L"Auto",      PrintPreviewUiId::OrientAuto,      state.orientation == PrintUtils::PrintOrientationMode::Auto },
        { L"Portrait",  PrintPreviewUiId::OrientPortrait,  state.orientation == PrintUtils::PrintOrientationMode::Portrait },
        { L"Landscape", PrintPreviewUiId::OrientLandscape, state.orientation == PrintUtils::PrintOrientationMode::Landscape }
    });

    // Scale
    drawLabel(L"SCALE");
    drawPillRow({
        { L"Fit to Page",  PrintPreviewUiId::ScaleFit,    state.scaleMode == PrintUtils::PrintScaleMode::FitToPage },
        { L"Actual (100%)", PrintPreviewUiId::ScaleActual, state.scaleMode == PrintUtils::PrintScaleMode::ActualSize }
    });

    // Margins
    drawLabel(L"MARGINS");
    drawPillRow({
        { L"None",   PrintPreviewUiId::MarginNone,   state.marginMode == PrintUtils::PrintMarginMode::None },
        { L"Narrow", PrintPreviewUiId::MarginNarrow, state.marginMode == PrintUtils::PrintMarginMode::Narrow },
        { L"Normal", PrintPreviewUiId::MarginNormal, state.marginMode == PrintUtils::PrintMarginMode::Normal }
    });

    // Color
    drawLabel(L"COLOR");
    drawPillRow({
        { L"Color",     PrintPreviewUiId::ColorOriginal,  state.colorMode == PrintUtils::PrintColorMode::Color },
        { L"Grayscale", PrintPreviewUiId::ColorGrayscale, state.colorMode == PrintUtils::PrintColorMode::Grayscale }
    });

    // Copies & Collate
    drawLabel(L"COPIES & COLLATE");
    D2D1_RECT_F minusRect = D2D1::RectF(sideX, curY, sideX + 28.0f, curY + 26.0f);
    D2D1_RECT_F copiesRect = D2D1::RectF(sideX + 32.0f, curY, sideX + 94.0f, curY + 26.0f);
    D2D1_RECT_F plusRect = D2D1::RectF(sideX + 98.0f, curY, sideX + 126.0f, curY + 26.0f);
    D2D1_RECT_F collateRect = D2D1::RectF(sideX + 138.0f, curY, sideX + sideW, curY + 26.0f);
    outHitBoxes.push_back({ PrintPreviewUiId::CopiesMinus, -1, minusRect });
    outHitBoxes.push_back({ PrintPreviewUiId::CopiesInput, -1, copiesRect });
    outHitBoxes.push_back({ PrintPreviewUiId::CopiesPlus, -1, plusRect });
    outHitBoxes.push_back({ PrintPreviewUiId::CollateToggle, -1, collateRect });

    auto drawStepBtn = [&](const D2D1_RECT_F& r, const wchar_t* sym, bool hov) {
        ID2D1SolidColorBrush* bg = hov ? res.brushBtnHover : res.brushBtnBg;
        if (bg) ctx->FillRoundedRectangle(D2D1::RoundedRect(r, 4.0f, 4.0f), bg);
        if (res.brushBorder) ctx->DrawRoundedRectangle(D2D1::RoundedRect(r, 4.0f, 4.0f), res.brushBorder, 1.0f);
        if (res.textFormatBtn && res.brushText) ctx->DrawText(sym, 1, res.textFormatBtn, r, res.brushText);
    };
    drawStepBtn(minusRect, L"\x2212", state.hoveredId == PrintPreviewUiId::CopiesMinus);
    drawStepBtn(plusRect, L"+", state.hoveredId == PrintPreviewUiId::CopiesPlus);

    bool copiesFocused = (state.activeEditField == PrintPreviewEditField::Copies);
    if (res.brushInputBg) ctx->FillRoundedRectangle(D2D1::RoundedRect(copiesRect, 4.0f, 4.0f), res.brushInputBg);
    ctx->DrawRoundedRectangle(D2D1::RoundedRect(copiesRect, 4.0f, 4.0f),
        copiesFocused ? res.brushAccent : res.brushBorder, copiesFocused ? 1.5f : 1.0f);
    std::wstring copiesStr = copiesFocused ? (state.copiesBuffer + L"|") : std::to_wstring(state.copies);
    if (res.textFormatBtn && res.brushText) {
        ctx->DrawText(copiesStr.c_str(), (UINT32)copiesStr.length(), res.textFormatBtn, copiesRect, res.brushText);
    }

    bool colHov = (state.hoveredId == PrintPreviewUiId::CollateToggle);
    ID2D1SolidColorBrush* colBg = state.collate ? res.brushActivePill : (colHov ? res.brushBtnHover : res.brushBtnBg);
    if (colBg) ctx->FillRoundedRectangle(D2D1::RoundedRect(collateRect, 4.0f, 4.0f), colBg);
    ctx->DrawRoundedRectangle(D2D1::RoundedRect(collateRect, 4.0f, 4.0f),
        state.collate ? res.brushAccent : res.brushBorder, state.collate ? 1.5f : 1.0f);
    const wchar_t* colStr = state.collate ? L"\x2713 Collated" : L"Uncollated";
    if (res.textFormatBtn) {
        ctx->DrawText(colStr, (UINT32)wcslen(colStr), res.textFormatBtn, collateRect, state.collate ? res.brushText : res.brushSubText);
    }

    // Bottom Divider & Action Buttons
    float actionDivY = card.bottom - 56.0f;
    if (res.brushBorder) {
        ctx->DrawLine(D2D1::Point2F(sideX, actionDivY), D2D1::Point2F(card.right - 18.0f, actionDivY), res.brushBorder, 1.0f);
    }
    D2D1_RECT_F sysDlgRect = D2D1::RectF(sideX, card.bottom - 44.0f, sideX + 148.0f, card.bottom - 14.0f);
    D2D1_RECT_F printRect = D2D1::RectF(sideX + 158.0f, card.bottom - 44.0f, sideX + sideW, card.bottom - 14.0f);
    outHitBoxes.push_back({ PrintPreviewUiId::SystemDialog, -1, sysDlgRect });
    outHitBoxes.push_back({ PrintPreviewUiId::ExecutePrint, -1, printRect });

    bool sysHov = (state.hoveredId == PrintPreviewUiId::SystemDialog);
    ID2D1SolidColorBrush* sysBg = sysHov ? res.brushBtnHover : res.brushBtnBg;
    if (sysBg) ctx->FillRoundedRectangle(D2D1::RoundedRect(sysDlgRect, 5.0f, 5.0f), sysBg);
    if (res.brushBorder) ctx->DrawRoundedRectangle(D2D1::RoundedRect(sysDlgRect, 5.0f, 5.0f), res.brushBorder, 1.0f);
    const wchar_t* sysStr = L"System Dialog...";
    if (res.textFormatBtn && res.brushSubText && res.brushText) {
        ctx->DrawText(sysStr, (UINT32)wcslen(sysStr), res.textFormatBtn, sysDlgRect, sysHov ? res.brushText : res.brushSubText);
    }

    bool canPrint = state.rangeError.empty() && !state.resolvedPages.empty() && state.copies >= 1 && state.copies <= 999;
    bool printHov = (state.hoveredId == PrintPreviewUiId::ExecutePrint);
    ID2D1SolidColorBrush* prBg = !canPrint ? res.brushBtnBg : (printHov ? res.brushPrimaryBtnHover : res.brushPrimaryBtn);
    if (prBg) ctx->FillRoundedRectangle(D2D1::RoundedRect(printRect, 5.0f, 5.0f), prBg);
    if (res.textFormatBtn) {
        ctx->DrawText(L"Print", 5, res.textFormatBtn, printRect, canPrint ? res.brushText : res.brushSubText);
    }

    // 6. Expanded Dropdown Popup (Drawn Last for Top Z-Order)
    if (state.openDropdown != PrintPreviewDropdown::None) {
        D2D1_RECT_F anchor = (state.openDropdown == PrintPreviewDropdown::Printer) ? printerBtnRect : paperBtnRect;
        int totalItems = (state.openDropdown == PrintPreviewDropdown::Printer)
            ? static_cast<int>(state.printers.size())
            : static_cast<int>(presets.size());
        constexpr int MAX_VISIBLE_ROWS = 7;
        int visibleRows = (std::min)(totalItems, MAX_VISIBLE_ROWS);
        int maxOffset = (std::max)(0, totalItems - MAX_VISIBLE_ROWS);
        int offset = std::clamp(state.dropdownScrollOffset, 0, maxOffset);

        float rowH = 26.0f;
        float popH = static_cast<float>(visibleRows) * rowH + 6.0f;
        float popTop = anchor.bottom + 2.0f;
        if (popTop + popH > card.bottom - 8.0f) {
            popTop = (std::max)(card.top + 8.0f, anchor.top - popH - 2.0f);
        }
        float popW = (state.openDropdown == PrintPreviewDropdown::Printer) ? sideW : (anchor.right - anchor.left);
        D2D1_RECT_F popRect = D2D1::RectF(anchor.left, popTop, anchor.left + popW, popTop + popH);
        outDropdownRect = popRect;

        if (res.brushShadow) {
            ctx->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(popRect.left + 3.0f, popRect.top + 3.0f, popRect.right + 3.0f, popRect.bottom + 3.0f), 5.0f, 5.0f), res.brushShadow);
        }
        if (res.brushCardBg) {
            ctx->FillRoundedRectangle(D2D1::RoundedRect(popRect, 5.0f, 5.0f), res.brushCardBg);
        }
        if (res.brushAccent) {
            ctx->DrawRoundedRectangle(D2D1::RoundedRect(popRect, 5.0f, 5.0f), res.brushAccent, 1.0f);
        }

        int selIdx = (state.openDropdown == PrintPreviewDropdown::Printer) ? state.selectedPrinterIdx : state.paperPresetIdx;
        for (int r = 0; r < visibleRows; ++r) {
            int idx = offset + r;
            D2D1_RECT_F itemRect = D2D1::RectF(popRect.left + 3.0f, popRect.top + 3.0f + r * rowH, popRect.right - 3.0f, popRect.top + 3.0f + (r + 1) * rowH);
            outHitBoxes.push_back({ PrintPreviewUiId::DropdownItem, idx, itemRect });

            bool isSel = (idx == selIdx);
            bool isHov = (state.hoveredId == PrintPreviewUiId::DropdownItem && state.hoveredDropdownIdx == idx);
            if (isHov && res.brushBtnHover) {
                ctx->FillRoundedRectangle(D2D1::RoundedRect(itemRect, 3.0f, 3.0f), res.brushBtnHover);
            } else if (isSel && res.brushActivePill) {
                ctx->FillRoundedRectangle(D2D1::RoundedRect(itemRect, 3.0f, 3.0f), res.brushActivePill);
            }

            const wchar_t* label = (state.openDropdown == PrintPreviewDropdown::Printer)
                ? state.printers[idx].c_str()
                : presets[idx].name;
            if (res.textFormatInput) {
                D2D1_RECT_F txtR = D2D1::RectF(itemRect.left + 8.0f, itemRect.top, itemRect.right - 8.0f, itemRect.bottom);
                ctx->DrawText(label, (UINT32)wcslen(label), res.textFormatInput, txtR, (isSel || isHov) ? res.brushText : res.brushSubText, D2D1_DRAW_TEXT_OPTIONS_CLIP);
            }
        }
    }
}

// =========================================================================
// 15. Unified Navigation Drawer View (Thumbnails | Bookmarks | Saved)
// =========================================================================

void BookmarkPaneView::Render(
    ID2D1DeviceContext* ctx,
    IDWriteFactory* dwriteFactory,
    const BookmarkPaneRenderInfo& info,
    float dipWidth,
    float dipHeight,
    const BookmarkPaneResources& res
) {
    if (!ctx || !info.visible) return;

    D2D1_RECT_F drawer = BookmarkPaneLayout::GetDrawerRect(dipWidth, dipHeight, info.topOffset);
    float drawerW = drawer.right - drawer.left;
    if (drawerW < 100.0f || drawer.bottom <= drawer.top) return;

    // 1. Subtle right-side drop shadow
    if (res.brushShadow) {
        ctx->FillRectangle(
            D2D1::RectF(drawer.right, drawer.top, drawer.right + 6.0f, drawer.bottom),
            res.brushShadow
        );
    }

    // 2. Drawer background & right border
    if (res.brushBg) {
        ctx->FillRectangle(drawer, res.brushBg);
    }
    if (res.brushBorder) {
        ctx->DrawLine(
            D2D1::Point2F(drawer.right - 0.5f, drawer.top),
            D2D1::Point2F(drawer.right - 0.5f, drawer.bottom),
            res.brushBorder,
            1.0f
        );
    }

    // 3. Header: dynamic title + count + close [×] button
    D2D1_RECT_F header = BookmarkPaneLayout::GetHeaderRect(drawer);
    D2D1_RECT_F closeRect = BookmarkPaneLayout::GetCloseBtnRect(drawer);

    std::wstring title;
    if (info.activeTab == BookmarkPaneTab::Thumbnails) {
        title = L"Thumbnails";
        if (info.totalPages > 0) title += L" (" + std::to_wstring(info.totalPages) + L")";
    } else if (info.activeTab == BookmarkPaneTab::Saved) {
        title = L"Saved";
        if (info.pItems && !info.pItems->empty()) title += L" (" + std::to_wstring(info.pItems->size()) + L")";
    } else {
        title = L"Bookmarks";
        if (info.pItems && !info.pItems->empty()) title += L" (" + std::to_wstring(info.pItems->size()) + L")";
    }

    if (res.textFormatTitle && res.brushText) {
        D2D1_RECT_F titleRect = D2D1::RectF(header.left + 14.0f, header.top, closeRect.left - 6.0f, header.bottom);
        ctx->DrawText(title.c_str(), (UINT32)title.length(), res.textFormatTitle, titleRect, res.brushText, D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }

    if (info.hoveredClose && res.brushCloseHover) {
        ctx->FillRoundedRectangle(D2D1::RoundedRect(closeRect, 4.0f, 4.0f), res.brushCloseHover);
    }
    if (res.textFormatClose) {
        const wchar_t* closeGlyph = L"\x00D7";
        ctx->DrawText(
            closeGlyph,
            1,
            res.textFormatClose,
            closeRect,
            info.hoveredClose ? res.brushText : res.brushTextDim
        );
    }

    // 4. Segmented 3-tab switcher (Thumbnails | Bookmarks | Saved)
    if (info.showTabSwitcher) {
        static const wchar_t* kTabLabels[3] = { L"Thumbnails", L"Bookmarks", L"Saved" };
        D2D1_RECT_F tabBar = BookmarkPaneLayout::GetTabBarRect(drawer);
        if (res.brushBorder) {
            ctx->DrawLine(
                D2D1::Point2F(tabBar.left, tabBar.top + 0.5f),
                D2D1::Point2F(tabBar.right, tabBar.top + 0.5f),
                res.brushBorder,
                1.0f
            );
        }

        int activeTabIdx = static_cast<int>(info.activeTab);
        for (int i = 0; i < 3; ++i) {
            D2D1_RECT_F tabR = BookmarkPaneLayout::GetTabRect(drawer, i);
            D2D1_ROUNDED_RECT rTab = D2D1::RoundedRect(tabR, 4.0f, 4.0f);
            bool isActiveTab = (i == activeTabIdx);
            bool isHoveredTab = (i == info.hoveredTab);

            if (isActiveTab && res.brushTabPillActive) {
                ctx->FillRoundedRectangle(rTab, res.brushTabPillActive);
                if (res.brushAccent) {
                    ctx->DrawRoundedRectangle(rTab, res.brushAccent, 1.0f);
                }
            } else if (isHoveredTab && res.brushHoverBg) {
                ctx->FillRoundedRectangle(rTab, res.brushHoverBg);
            }

            IDWriteTextFormat* tf = res.textFormatTabPill ? res.textFormatTabPill : res.textFormatPageNum;
            if (tf) {
                ctx->DrawText(
                    kTabLabels[i],
                    (UINT32)wcslen(kTabLabels[i]),
                    tf,
                    tabR,
                    (isActiveTab || isHoveredTab) ? res.brushText : res.brushTextDim
                );
            }
        }
    }

    bool hasSavedAction = (info.activeTab == BookmarkPaneTab::Saved);
    if (res.brushBorder) {
        float dividerY = drawer.top + BookmarkPaneLayout::HEADER_HEIGHT + (info.showTabSwitcher ? BookmarkPaneLayout::TAB_BAR_HEIGHT : 0.0f) + 0.5f;
        ctx->DrawLine(D2D1::Point2F(drawer.left, dividerY), D2D1::Point2F(drawer.right - 1.0f, dividerY), res.brushBorder, 1.0f);
    }

    // Optional Saved tab action bar: "+ Bookmark Page N"
    if (hasSavedAction) {
        D2D1_RECT_F btnR = BookmarkPaneLayout::GetAddSavedBtnRect(drawer);
        D2D1_ROUNDED_RECT rBtn = D2D1::RoundedRect(btnR, 5.0f, 5.0f);
        ID2D1SolidColorBrush* fill = info.hoveredAddSaved ? res.brushPrimaryBtnHover : res.brushPrimaryBtn;
        if (fill) {
            ctx->FillRoundedRectangle(rBtn, fill);
        }
        IDWriteTextFormat* tf = res.textFormatTabPill ? res.textFormatTabPill : res.textFormatItem;
        if (tf && res.brushText) {
            std::wstring btnLabel = L"+ Bookmark Page " + std::to_wstring(info.currentPage + 1);
            ctx->DrawText(btnLabel.c_str(), (UINT32)btnLabel.length(), tf, btnR, res.brushText);
        }
        if (res.brushBorder) {
            float actionBottom = drawer.top + BookmarkPaneLayout::HEADER_HEIGHT + (info.showTabSwitcher ? BookmarkPaneLayout::TAB_BAR_HEIGHT : 0.0f) + BookmarkPaneLayout::SAVED_ACTION_HEIGHT + 0.5f;
            ctx->DrawLine(D2D1::Point2F(drawer.left, actionBottom), D2D1::Point2F(drawer.right - 1.0f, actionBottom), res.brushBorder, 1.0f);
        }
    }

    D2D1_RECT_F listRect = BookmarkPaneLayout::GetListRect(drawer, info.showTabSwitcher, hasSavedAction);
    float listH = listRect.bottom - listRect.top;
    if (listH <= 10.0f) return;

    auto drawScrollbarThumb = [&](float contentH) {
        if (contentH <= listH || !res.brushScrollThumb) return;
        float ratio = (std::min)(1.0f, listH / contentH);
        float thumbH = (std::max)(24.0f, listH * ratio);
        float maxScroll = (std::max)(1.0f, contentH - listH);
        float thumbTop = listRect.top + (info.scrollY / maxScroll) * (listH - thumbH);
        float sbLeft = listRect.right - BookmarkPaneLayout::SCROLLBAR_WIDTH - 2.0f;
        D2D1_RECT_F thumbRect = D2D1::RectF(sbLeft, thumbTop + 2.0f, sbLeft + BookmarkPaneLayout::SCROLLBAR_WIDTH, thumbTop + thumbH - 2.0f);
        ctx->FillRoundedRectangle(D2D1::RoundedRect(thumbRect, 3.0f, 3.0f), res.brushScrollThumb);
    };

    Microsoft::WRL::ComPtr<IDWriteInlineObject> ellipsisSign;
    if (dwriteFactory && res.textFormatItem) {
        dwriteFactory->CreateEllipsisTrimmingSign(res.textFormatItem, &ellipsisSign);
    }
    auto drawTrimmedTitle = [&](const std::wstring& text, float left, float top, float right, float bottom, ID2D1SolidColorBrush* brush) {
        if (!res.textFormatItem || !brush || text.empty()) return;
        float maxTextW = right - left;
        if (dwriteFactory && ellipsisSign && maxTextW > 10.0f) {
            Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
            if (SUCCEEDED(dwriteFactory->CreateTextLayout(
                    text.c_str(),
                    (UINT32)text.length(),
                    res.textFormatItem,
                    maxTextW,
                    BookmarkPaneLayout::ROW_HEIGHT,
                    &layout)) && layout) {
                layout->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
                layout->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                layout->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
                DWRITE_TRIMMING trimming = { DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0 };
                layout->SetTrimming(&trimming, ellipsisSign.Get());
                ctx->DrawTextLayout(D2D1::Point2F(left, top), layout.Get(), brush, D2D1_DRAW_TEXT_OPTIONS_CLIP);
            }
        } else {
            D2D1_RECT_F txtR = D2D1::RectF(left, top, right, bottom);
            ctx->DrawText(text.c_str(), (UINT32)text.length(), res.textFormatItem, txtR, brush, D2D1_DRAW_TEXT_OPTIONS_CLIP);
        }
    };

    // 5A. Thumbnails Tab
    if (info.activeTab == BookmarkPaneTab::Thumbnails) {
        if (info.totalPages == 0) {
            if (res.textFormatEmpty && res.brushTextDim) {
                D2D1_RECT_F msgRect = D2D1::RectF(listRect.left + 18.0f, listRect.top + 24.0f, listRect.right - 18.0f, listRect.bottom - 24.0f);
                const wchar_t* msg = L"No pages available";
                ctx->DrawText(msg, (UINT32)wcslen(msg), res.textFormatEmpty, msgRect, res.brushTextDim);
            }
            return;
        }

        float contentH = static_cast<float>(info.totalPages) * BookmarkPaneLayout::THUMB_CELL_HEIGHT;
        ctx->PushAxisAlignedClip(listRect, D2D1_ANTIALIAS_MODE_ALIASED);

        for (const auto& slot : info.visibleThumbs) {
            D2D1_RECT_F cellRect = BookmarkPaneLayout::GetThumbCellRect(listRect, slot.pageIndex, info.scrollY);
            if (cellRect.bottom < listRect.top || cellRect.top > listRect.bottom) continue;

            D2D1_SIZE_F effSize = RotationUtils::GetRotatedSize(slot.intrinsicSize, slot.rotationTurns);
            D2D1_RECT_F paperRect = BookmarkPaneLayout::GetThumbPaperRect(cellRect, effSize);
            bool isCurrent = (slot.pageIndex == info.currentPage);
            bool isHovered = (static_cast<int>(slot.pageIndex) == info.hoveredVisibleRow);

            // Subtle hover backdrop inside cell
            if (isHovered && res.brushHoverBg) {
                D2D1_RECT_F hovR = D2D1::RectF(cellRect.left + 10.0f, cellRect.top + 2.0f, cellRect.right - 10.0f, cellRect.bottom - 2.0f);
                ctx->FillRoundedRectangle(D2D1::RoundedRect(hovR, 6.0f, 6.0f), res.brushHoverBg);
            }

            // Drop shadow behind paper preview
            if (res.brushShadow) {
                ctx->FillRectangle(
                    D2D1::RectF(paperRect.left + 3.0f, paperRect.top + 3.0f, paperRect.right + 3.0f, paperRect.bottom + 3.0f),
                    res.brushShadow
                );
            }

            // Paper fill (theme-matched placeholder)
            if (res.brushPaper) {
                ctx->FillRectangle(paperRect, res.brushPaper);
            }

            // Cached GPU thumbnail bitmap with live rotation + page theme filter
            if (slot.pBitmap && effSize.width > 1.0f && effSize.height > 1.0f) {
                float drawW = paperRect.right - paperRect.left;
                float scale = drawW / effSize.width;
                float intrW = slot.intrinsicSize.width * scale;
                float intrH = slot.intrinsicSize.height * scale;

                D2D1_MATRIX_3X2_F savedXf;
                ctx->GetTransform(&savedXf);
                D2D1_MATRIX_3X2_F rotXf = RotationUtils::BuildPageDisplayMatrix(slot.rotationTurns, intrW, intrH, paperRect.left, paperRect.top);
                ctx->SetTransform(rotXf * savedXf);

                D2D1_RECT_F intrRect = D2D1::RectF(0.0f, 0.0f, intrW, intrH);
                if (res.pageTheme != PageTheme::Original && res.colorMatrixEffect) {
                    D2D1_MATRIX_5X4_F matrix = (res.pageTheme == PageTheme::Night)
                        ? D2D1::Matrix5x4F(-0.82f, 0.0f, 0.0f, 0.0f, 0.0f, -0.81f, 0.0f, 0.0f, 0.0f, 0.0f, -0.81f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.93f, 0.93f, 0.95f, 0.0f)
                        : D2D1::Matrix5x4F(0.96f, 0.0f, 0.0f, 0.0f, 0.0f, 0.91f, 0.0f, 0.0f, 0.0f, 0.0f, 0.81f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f);
                    res.colorMatrixEffect->SetInput(0, slot.pBitmap);
                    res.colorMatrixEffect->SetValue(D2D1_COLORMATRIX_PROP_COLOR_MATRIX, matrix);
                    D2D1_SIZE_F bmpSz = slot.pBitmap->GetSize();
                    if (bmpSz.width > 0.0f && bmpSz.height > 0.0f) {
                        D2D1_MATRIX_3X2_F scaleXf = D2D1::Matrix3x2F::Scale(intrW / bmpSz.width, intrH / bmpSz.height);
                        ctx->SetTransform(scaleXf * rotXf * savedXf);
                        ctx->DrawImage(res.colorMatrixEffect, D2D1::Point2F(0.0f, 0.0f));
                    } else {
                        ctx->DrawBitmap(slot.pBitmap, intrRect);
                    }
                } else {
                    ctx->DrawBitmap(slot.pBitmap, intrRect);
                }

                ctx->SetTransform(savedXf);
            }

            // Crisp border (accent highlight on active page)
            ID2D1SolidColorBrush* borderBrush = isCurrent ? res.brushAccent : (isHovered ? res.brushTextDim : res.brushBorder);
            float borderW = isCurrent ? 2.0f : 1.0f;
            if (borderBrush) {
                ctx->DrawRectangle(paperRect, borderBrush, borderW);
            }

            // Centered 1-based page number caption
            if (res.textFormatPageNum) {
                std::wstring pageLabel = std::to_wstring(slot.pageIndex + 1);
                D2D1_RECT_F capRect = D2D1::RectF(cellRect.left, paperRect.bottom + 2.0f, cellRect.right, cellRect.bottom - 2.0f);
                ID2D1SolidColorBrush* capBrush = isCurrent ? res.brushAccent : (isHovered ? res.brushText : res.brushTextDim);
                if (capBrush) {
                    ctx->DrawText(pageLabel.c_str(), (UINT32)pageLabel.length(), res.textFormatPageNum, capRect, capBrush);
                }
            }
        }

        ctx->PopAxisAlignedClip();
        drawScrollbarThumb(contentH);
        return;
    }

    // 5B. Bookmarks (Contents) Empty / Encrypted States
    if (info.activeTab == BookmarkPaneTab::Contents && info.isEncryptedUnavailable) {
        if (res.textFormatEmpty && res.brushTextDim) {
            D2D1_RECT_F msgRect = D2D1::RectF(listRect.left + 18.0f, listRect.top + 24.0f, listRect.right - 18.0f, listRect.bottom - 24.0f);
            const wchar_t* msg = L"Bookmarks unavailable for encrypted PDFs.\n\nSave a decrypted copy (Ctrl+S) to view outlines.";
            ctx->DrawText(msg, (UINT32)wcslen(msg), res.textFormatEmpty, msgRect, res.brushTextDim);
        }
        return;
    }

    if (info.activeTab == BookmarkPaneTab::Saved) {
        if (!info.pItems || info.pItems->empty()) {
            if (res.textFormatEmpty && res.brushTextDim) {
                D2D1_RECT_F msgRect = D2D1::RectF(listRect.left + 18.0f, listRect.top + 24.0f, listRect.right - 18.0f, listRect.bottom - 24.0f);
                const wchar_t* msg = L"No saved bookmarks yet.\n\nClick \"+ Bookmark Page\" above to save your place.";
                ctx->DrawText(msg, (UINT32)wcslen(msg), res.textFormatEmpty, msgRect, res.brushTextDim);
            }
            return;
        }

        const auto& items = *info.pItems;
        float contentH = static_cast<float>(items.size()) * BookmarkPaneLayout::ROW_HEIGHT;
        bool hasScrollbar = (contentH > listH);
        float rightPad = hasScrollbar ? (BookmarkPaneLayout::SCROLLBAR_WIDTH + 6.0f) : 6.0f;

        ctx->PushAxisAlignedClip(listRect, D2D1_ANTIALIAS_MODE_ALIASED);

        size_t firstRow = static_cast<size_t>((std::max)(0.0f, info.scrollY) / BookmarkPaneLayout::ROW_HEIGHT);
        size_t lastRow = static_cast<size_t>(((std::max)(0.0f, info.scrollY) + listH) / BookmarkPaneLayout::ROW_HEIGHT) + 1;
        if (lastRow > items.size()) lastRow = items.size();

        for (size_t i = firstRow; i < lastRow; ++i) {
            const BookmarkEntry& item = items[i];
            D2D1_RECT_F rowRect = BookmarkPaneLayout::GetRowRect(listRect, i, info.scrollY);
            bool isActive = (item.targetPage == info.currentPage);
            bool isHovered = (static_cast<int>(i) == info.hoveredVisibleRow);

            if (isActive && res.brushActiveBg) {
                ctx->FillRectangle(rowRect, res.brushActiveBg);
            } else if (isHovered && res.brushHoverBg) {
                ctx->FillRectangle(rowRect, res.brushHoverBg);
            }
            if (isActive && res.brushAccent) {
                ctx->FillRectangle(
                    D2D1::RectF(rowRect.left, rowRect.top + 3.0f, rowRect.left + 3.0f, rowRect.bottom - 3.0f),
                    res.brushAccent
                );
            }

            D2D1_RECT_F delRect = BookmarkPaneLayout::GetDeleteBtnRect(rowRect, hasScrollbar);
            float pageRight = isHovered ? (delRect.left - 2.0f) : (rowRect.right - rightPad);
            float pageColW = 34.0f;
            float textLeft = rowRect.left + 12.0f;
            float textRight = (std::max)(textLeft + 16.0f, pageRight - pageColW);

            ID2D1SolidColorBrush* textBrush = (isActive || isHovered) ? res.brushText : res.brushTextDim;
            drawTrimmedTitle(item.title, textLeft, rowRect.top, textRight, rowRect.bottom, textBrush);

            if (res.textFormatPageNum && res.brushTextDim) {
                std::wstring pStr = std::to_wstring(item.targetPage + 1);
                D2D1_RECT_F pRect = D2D1::RectF(textRight + 2.0f, rowRect.top, pageRight, rowRect.bottom);
                ctx->DrawText(pStr.c_str(), (UINT32)pStr.length(), res.textFormatPageNum, pRect, isActive ? res.brushText : res.brushTextDim);
            }

            if (isHovered) {
                if (info.hoveredDeleteSaved && res.brushCloseHover) {
                    ctx->FillRoundedRectangle(D2D1::RoundedRect(delRect, 3.0f, 3.0f), res.brushCloseHover);
                }
                if (res.textFormatClose) {
                    const wchar_t* delGlyph = L"\x00D7";
                    ctx->DrawText(delGlyph, 1, res.textFormatClose, delRect, info.hoveredDeleteSaved ? res.brushText : res.brushTextDim);
                }
            }
        }

        ctx->PopAxisAlignedClip();
        drawScrollbarThumb(contentH);
        return;
    }

    // 5C. Bookmarks (PDF Outline Contents) Tab
    if (!info.pItems || info.pItems->empty() || !info.pVisibleIndices || info.pVisibleIndices->empty()) {
        if (res.textFormatEmpty && res.brushTextDim) {
            D2D1_RECT_F msgRect = D2D1::RectF(listRect.left + 18.0f, listRect.top + 24.0f, listRect.right - 18.0f, listRect.bottom - 24.0f);
            const wchar_t* msg = L"No bookmarks in this document";
            ctx->DrawText(msg, (UINT32)wcslen(msg), res.textFormatEmpty, msgRect, res.brushTextDim);
        }
        return;
    }

    const auto& items = *info.pItems;
    const auto& vis = *info.pVisibleIndices;
    float contentH = static_cast<float>(vis.size()) * BookmarkPaneLayout::ROW_HEIGHT;
    bool hasScrollbar = (contentH > listH);
    float rightPad = hasScrollbar ? (BookmarkPaneLayout::SCROLLBAR_WIDTH + 6.0f) : 8.0f;

    ctx->PushAxisAlignedClip(listRect, D2D1_ANTIALIAS_MODE_ALIASED);

    size_t firstRow = static_cast<size_t>((std::max)(0.0f, info.scrollY) / BookmarkPaneLayout::ROW_HEIGHT);
    size_t lastRow = static_cast<size_t>(((std::max)(0.0f, info.scrollY) + listH) / BookmarkPaneLayout::ROW_HEIGHT) + 1;
    if (lastRow > vis.size()) lastRow = vis.size();

    for (size_t v = firstRow; v < lastRow; ++v) {
        size_t itemIdx = vis[v];
        if (itemIdx >= items.size()) continue;
        const BookmarkEntry& item = items[itemIdx];

        D2D1_RECT_F rowRect = BookmarkPaneLayout::GetRowRect(listRect, v, info.scrollY);
        bool isActive = (static_cast<int>(itemIdx) == info.activeItemIndex);
        bool isHovered = (static_cast<int>(v) == info.hoveredVisibleRow);

        if (isActive && res.brushActiveBg) {
            ctx->FillRectangle(rowRect, res.brushActiveBg);
        } else if (isHovered && res.brushHoverBg) {
            ctx->FillRectangle(rowRect, res.brushHoverBg);
        }

        if (isActive && res.brushAccent) {
            ctx->FillRectangle(
                D2D1::RectF(rowRect.left, rowRect.top + 3.0f, rowRect.left + 3.0f, rowRect.bottom - 3.0f),
                res.brushAccent
            );
        }

        D2D1_RECT_F chevRect = BookmarkPaneLayout::GetChevronRect(rowRect, item.depth);
        if (item.hasChildren && res.textFormatPageNum) {
            const wchar_t* chevGlyph = item.expanded ? L"\x25BE" : L"\x25B8";
            ID2D1SolidColorBrush* chevBrush = (isHovered && info.hoveredChevron) ? res.brushText : res.brushTextDim;
            if (chevBrush) {
                ctx->DrawText(chevGlyph, 1, res.textFormatPageNum, chevRect, chevBrush);
            }
        }

        float pageColW = item.hasValidTarget ? 38.0f : 0.0f;
        float textLeft = chevRect.right + 2.0f;
        float textRight = (std::max)(textLeft + 16.0f, rowRect.right - rightPad - pageColW);

        ID2D1SolidColorBrush* textBrush = (isActive || isHovered || item.hasValidTarget) ? res.brushText : res.brushTextDim;
        drawTrimmedTitle(item.title, textLeft, rowRect.top, textRight, rowRect.bottom, textBrush);

        if (item.hasValidTarget && res.textFormatPageNum && res.brushTextDim) {
            std::wstring pStr = std::to_wstring(item.targetPage + 1);
            D2D1_RECT_F pRect = D2D1::RectF(textRight + 4.0f, rowRect.top, rowRect.right - rightPad, rowRect.bottom);
            ctx->DrawText(pStr.c_str(), (UINT32)pStr.length(), res.textFormatPageNum, pRect, isActive ? res.brushText : res.brushTextDim);
        }
    }

    ctx->PopAxisAlignedClip();
    drawScrollbarThumb(contentH);
}

} // namespace UIViews
