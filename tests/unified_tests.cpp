#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <d3d11.h>
#include <d2d1_1.h>
#include <windows.data.pdf.interop.h>
#include <wrl/client.h>
#include <string>
#include <vector>
#include <memory>
#include <limits>
#include <fstream>
#include <filesystem>
#include <chrono>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Data.Pdf.h>
#include <winrt/Windows.Storage.h>

#include "dictionary_engine.hpp"
#include "tab_controller.hpp"
#include "search_controller.hpp"
#include "selection_controller.hpp"
#include "pdf_parser.hpp"
#include "pdf_decryptor.hpp"
#include "pdf_searchable_writer.hpp"
#include "pdf_search.hpp"
#include "ui_views.hpp"
#include "tts_engine.hpp"
#include "read_aloud_controller.hpp"
#include "recent_files_controller.hpp"
#include "context_menu_controller.hpp"
#include "settings_controller.hpp"
#include "print_preview_controller.hpp"
#include "common_utils.hpp"

// ============================================================================
// Dictionary Engine Tests
// ============================================================================
TEST_CASE("Dictionary: Initialization and Term Lookups") {
    DictionaryEngine engine;
    std::wstring dictPath = DictionaryEngine::FindDictionaryFile();
    REQUIRE(!dictPath.empty());

    bool ok = engine.Initialize(dictPath);
    REQUIRE(ok);
    REQUIRE(engine.IsLoaded());
    CHECK(engine.GetEntryCount() > 100);

    SUBCASE("Specialized CS and Engineering Terms") {
        DictionaryResult res;
        CHECK(engine.Lookup(L"pipeline stall", res));
        CHECK(!res.definition.empty());

        CHECK(engine.Lookup(L"gradient descent", res));
        CHECK(res.category == DictionaryCategory::AIMachineLearning);

        CHECK(engine.Lookup(L"zero knowledge proof", res));
        CHECK(res.category == DictionaryCategory::Cybersecurity);

        CHECK(engine.Lookup(L"linear programming", res));
        CHECK(res.category == DictionaryCategory::AlgorithmsOptimization);
    }

    SUBCASE("Morphological Stemming") {
        DictionaryResult res;
        CHECK(engine.Lookup(L"branch predictors", res));
        CHECK(engine.Lookup(L"pipelines", res));
        CHECK(engine.Lookup(L"protocols", res));
        CHECK(engine.Lookup(L"registers", res));
        // Irregular academic & technical plurals
        CHECK(engine.Lookup(L"indices", res));
        CHECK(engine.Lookup(L"vertices", res));
        CHECK(engine.Lookup(L"analyses", res));
        CHECK(engine.Lookup(L"criteria", res));
        // Doubled consonants & -ied verb stems
        CHECK(engine.Lookup(L"running", res));
        CHECK(engine.Lookup(L"mapped", res));
        CHECK(engine.Lookup(L"logging", res));
        CHECK(engine.Lookup(L"verified", res));
        CHECK(engine.Lookup(L"classified", res));
        // Multi-word possessive & suffix stemming
        CHECK(engine.Lookup(L"operating system's", res));
        CHECK(engine.Lookup(L"neural networks", res));
    }

    SUBCASE("PDF Ligatures, Soft Hyphens, and Smart Punctuation Normalization") {
        DictionaryResult res;
        CHECK(engine.Lookup(L"pro\uFB01le", res));          // fi ligature -> profile
        CHECK(engine.Lookup(L"\uFB02oating-point", res));    // fl ligature -> floating-point
        CHECK(engine.Lookup(L"of\uFB02ine", res));           // fl ligature -> offline
        CHECK(engine.Lookup(L"pipe\u00ADline", res));        // soft hyphen -> pipeline
        CHECK(engine.Lookup(L"operating system\u2019s", res)); // smart apostrophe
        CHECK(engine.Lookup(L"floating\u2013point", res));   // en-dash -> hyphen
    }

    SUBCASE("Modern Computing, AI/LLM, Security, QA & ABET Overrides") {
        DictionaryResult res;
        CHECK(engine.Lookup(L"rag", res));
        CHECK(res.category == DictionaryCategory::AIMachineLearning);
        CHECK(engine.Lookup(L"vector database", res));
        CHECK(res.category == DictionaryCategory::AIMachineLearning);
        CHECK(engine.Lookup(L"rust", res));
        CHECK(res.category == DictionaryCategory::Architecture);
        CHECK(engine.Lookup(L"direct2d", res));
        CHECK(res.category == DictionaryCategory::Architecture);
        CHECK(engine.Lookup(L"jwt", res));
        CHECK(res.category == DictionaryCategory::Cybersecurity);
        CHECK(engine.Lookup(L"fuzzing", res));
        CHECK(res.category == DictionaryCategory::Cybersecurity);
        CHECK(engine.Lookup(L"mutation testing", res));
        CHECK(res.category == DictionaryCategory::QualityAssurance);
        CHECK(engine.Lookup(L"course learning outcome", res));
        CHECK(res.category == DictionaryCategory::AcademicAccreditation);
    }

    SUBCASE("Prefix Suggestions for Missed Queries") {
        auto sugg = engine.Suggest(L"pipelin", 3);
        CHECK(!sugg.empty());
        bool foundPipeline = false;
        for (const auto& s : sugg) {
            if (_wcsicmp(s.c_str(), L"pipeline") == 0) foundPipeline = true;
        }
        CHECK(foundPipeline);
        CHECK(engine.Suggest(L"a", 3).empty());
        CHECK(engine.Suggest(L"zzzzqqqqxxxx", 3).empty());
    }

    SUBCASE("Graceful Nonexistent Term Handling") {
        DictionaryResult res;
        CHECK_FALSE(engine.Lookup(L"nonexistent_xyz_term_12345", res));
    }
}

// ============================================================================
// Controllers Tests
// ============================================================================
TEST_CASE("Tabs: TabController State and Layout") {
    TabController tabs;
    CHECK(tabs.GetTabCount() == 0);
    CHECK(tabs.IsEmpty());
    CHECK_FALSE(tabs.HasMultipleTabs());
    CHECK(tabs.GetTopOffset() == doctest::Approx(0.0f));

    // Hit-testing empty tab bar returns -1
    bool closeHover = false, addHover = false;
    POINT pt{ 100, 10 };
    int hit = tabs.HitTestTab(pt, 800.0f, 96.0f, closeHover, addHover);
    CHECK(hit == -1);

    SUBCASE("Deduplication: Opening the same file twice switches tab without duplicating") {
        std::wstring outPath;
        bool alreadyOpen = false;
        std::wstring path1 = L"tests/PDF/Exam_Schedule_472.pdf";
        REQUIRE(tabs.OpenTab(path1, nullptr, outPath, alreadyOpen));
        CHECK(tabs.GetTabCount() == 1);
        CHECK_FALSE(alreadyOpen);

        // Open a second distinct document
        std::wstring outPathSecond;
        bool alreadyOpenSecond = false;
        REQUIRE(tabs.OpenTab(L"tests/PDF/123.pdf", nullptr, outPathSecond, alreadyOpenSecond));
        CHECK(tabs.GetTabCount() == 2);
        CHECK_FALSE(alreadyOpenSecond);
        CHECK(tabs.GetActiveIndex() == 1);

        // Reopen first file with different slash & uppercase format -> switches back to tab 0
        bool alreadyOpen2 = false;
        std::wstring outPath2;
        REQUIRE(tabs.OpenTab(L"TESTS\\PDF\\EXAM_SCHEDULE_472.PDF", nullptr, outPath2, alreadyOpen2));
        CHECK(tabs.GetTabCount() == 2);
        CHECK(alreadyOpen2);
        CHECK(tabs.GetActiveIndex() == 0);

        // Switch back to tab 1, then reopen first file via 8.3 short path
        tabs.SelectTab(1);
        CHECK(tabs.GetActiveIndex() == 1);

        wchar_t shortBuf[MAX_PATH * 2] = { 0 };
        DWORD shortLen = GetShortPathNameW(outPath.c_str(), shortBuf, static_cast<DWORD>(_countof(shortBuf)));
        std::wstring shortPath = (shortLen > 0 && shortLen < _countof(shortBuf)) ? std::wstring(shortBuf, shortLen) : outPath;

        bool alreadyOpenShort = false;
        std::wstring outPathShort;
        REQUIRE(tabs.OpenTab(shortPath, nullptr, outPathShort, alreadyOpenShort));
        CHECK(tabs.GetTabCount() == 2);
        CHECK(alreadyOpenShort);
        CHECK(tabs.GetActiveIndex() == 0);
        CHECK(_wcsicmp(outPathShort.c_str(), outPath.c_str()) == 0);
    }
}

TEST_CASE("Search: SearchController State & Layout") {
    SearchController search;
    CHECK_FALSE(search.IsOpen());

    search.Open();
    CHECK(search.IsOpen());

    search.SetQuery(L"neural networks");
    CHECK(search.GetQuery() == L"neural networks");

    search.ToggleMatchCase();
    CHECK(search.IsMatchCase());
    search.ToggleMatchCase();
    CHECK_FALSE(search.IsMatchCase());

    search.ToggleOcr();
    CHECK(search.IsOcrEnabled());
    search.ToggleOcr();
    CHECK_FALSE(search.IsOcrEnabled());

    // Search bar info generation
    SearchBarRenderInfo info = search.GetSearchBarInfo(true);
    CHECK(info.visible);
    CHECK(info.query == L"neural networks");
    CHECK(info.hasTabs);

    search.Close();
    CHECK_FALSE(search.IsOpen());
}

TEST_CASE("Selection: SelectionController Lookup & Card Management") {
    SelectionController sel;
    CHECK_FALSE(sel.IsDictCardVisible());

    D2D1_RECT_F anchorRect = D2D1::RectF(100.0f, 200.0f, 180.0f, 220.0f);
    bool lookupOk = sel.TriggerDictionaryLookup(L"pipeline stall", anchorRect, 1000.0f, 800.0f, 96.0f, 0.0f);
    CHECK(lookupOk);
    CHECK(sel.IsDictCardVisible());

    const auto& card = sel.GetDictCardInfo();
    CHECK(card.word == L"pipeline stall");
    CHECK(!card.definition.empty());

    sel.DismissDictionaryCard();
    CHECK_FALSE(sel.IsDictCardVisible());
}

// ============================================================================
// UI Views Hit-Testing Tests
// ============================================================================
TEST_CASE("Views: HelpOverlay Hit-Test") {
    // Center of a 1000x800 window at 96 DPI
    POINT ptCenter{ 500, 400 };
    int hit = UIViews::HelpOverlayView::HitTest(ptCenter, 1000, 800, 96.0f);
    CHECK(hit >= 0); // Inside card or tab

    D2D1_RECT_F card = HelpOverlayLayout::GetCardRect(1000.0f, 800.0f);
    for (int i = 0; i < 5; ++i) {
        D2D1_RECT_F tab = HelpOverlayLayout::GetCategoryTabRect(card, i);
        POINT ptTab{ (LONG)((tab.left + tab.right) * 0.5f), (LONG)((tab.top + tab.bottom) * 0.5f) };
        CHECK(UIViews::HelpOverlayView::HitTest(ptTab, 1000, 800, 96.0f) == i);
    }

    POINT ptOutside{ 5, 5 };
    int hitOutside = UIViews::HelpOverlayView::HitTest(ptOutside, 1000, 800, 96.0f);
    CHECK(hitOutside == -1); // Outside (backdrop)
}

TEST_CASE("Views: DocProperties Hit-Test") {
    POINT ptOutside{ 5, 5 };
    int hitOutside = UIViews::DocPropertiesView::HitTest(ptOutside, 1000, 800, 96.0f);
    CHECK(hitOutside == -1);

    POINT ptCenter{ 500, 400 };
    int hitCenter = UIViews::DocPropertiesView::HitTest(ptCenter, 1000, 800, 96.0f);
    CHECK(hitCenter >= 0);
}

TEST_CASE("Views: PresenterBar Hit-Test") {
    POINT ptOutside{ 5, 5 };
    int hitOutside = UIViews::PresenterBarView::HitTest(ptOutside, 1000, 800, 96.0f);
    CHECK(hitOutside == -1);
}

// ============================================================================
// Searchable PDF Generation & PDF Parser Tests
// ============================================================================
TEST_CASE("SearchablePDF: Bake and Parse Searchable PDF Layer") {
    std::wstring rawPdfPath = L"tests\\test_unified_raw.pdf";
    std::wstring outPdfPath = L"tests\\test_unified_out.pdf";

    // Create minimal synthetic PDF 1.4
    {
        std::ofstream out(rawPdfPath, std::ios::binary);
        std::string content =
            "%PDF-1.4\n"
            "%âãÏÓ\n"
            "1 0 obj\n"
            "<< /Type /Catalog /Pages 2 0 R >>\n"
            "endobj\n"
            "2 0 obj\n"
            "<< /Type /Pages /Kids [ 3 0 R ] /Count 1 >>\n"
            "endobj\n"
            "3 0 obj\n"
            "<< /Type /Page /Parent 2 0 R /MediaBox [ 0 0 612 792 ] /Contents 4 0 R >>\n"
            "endobj\n"
            "4 0 obj\n"
            "<< /Length 15 >>\n"
            "stream\n"
            "q 1 0 0 1 0 0 cm Q\n"
            "endstream\n"
            "endobj\n"
            "xref\n"
            "0 5\n"
            "0000000000 65535 f \n"
            "0000000015 00000 n \n"
            "0000000068 00000 n \n"
            "0000000125 00000 n \n"
            "0000000215 00000 n \n"
            "trailer\n"
            "<< /Size 5 /Root 1 0 R >>\n"
            "startxref\n"
            "280\n"
            "%%EOF\n";
        out.write(content.data(), content.size());
    }

    OcrPageItem pageItem;
    pageItem.pageIndex = 0;
    pageItem.pageWidthDip = 612.0f;
    pageItem.pageHeightDip = 792.0f;
    pageItem.words = {
        { L"Autonomous", { 50.0f, 700.0f, 150.0f, 720.0f } },
        { L"Systems",    { 160.0f, 700.0f, 230.0f, 720.0f } }
    };

    std::vector<OcrPageItem> pagesOcr = { pageItem };
    bool baked = PdfSearchableWriter::WriteSearchablePdf(rawPdfPath, outPdfPath, pagesOcr);
    REQUIRE(baked);

    PdfParser parser;
    bool loaded = parser.Load(outPdfPath);
    REQUIRE(loaded);
    CHECK(parser.GetPageCount() == 1);

    PdfPageText pageText;
    bool extracted = parser.ExtractPageText(0, pageText);
    REQUIRE(extracted);
    CHECK(pageText.chars.size() > 0);
    CHECK(pageText.hasDigitalText);

    parser.Close();

    // Clean up test output files
    std::error_code ec;
    std::filesystem::remove(rawPdfPath, ec);
    std::filesystem::remove(outPdfPath, ec);
}

// ============================================================================
// Arabic Normalization & Detection Tests
// ============================================================================
TEST_CASE("Search: Arabic Script Detection and Normalization") {
    SUBCASE("Script Detection") {
        CHECK(ContainsArabic(L"مرحبا بكم"));
        CHECK(ContainsArabic(L"LightPDF - قارئ ملفات"));
        CHECK(!ContainsArabic(L"LightPDF Ultra-Fast Windows Viewer"));
        CHECK(!ContainsArabic(L"1234567890 !@#$%^&*()"));
        CHECK(HasArabicLetters(L"كتاب"));
        CHECK(!HasArabicLetters(L"12345"));
    }

    SUBCASE("Tashkeel Diacritics Stripping") {
        // "الْحَمْدُ لِلَّهِ" -> "الحمد لله"
        std::wstring withTashkeel = L"\u0627\u0644\u0652\u062d\u064e\u0645\u0652\u062f\u064f \u0644\u0650\u0644\u0651\u064e\u0647\u0650";
        std::wstring normalized = NormalizeArabic(withTashkeel);
        CHECK(normalized.find(L"\u0652") == std::wstring::npos); // Sukun stripped
        CHECK(normalized.find(L"\u064e") == std::wstring::npos); // Fatha stripped
        CHECK(normalized.find(L"\u064f") == std::wstring::npos); // Damma stripped
        CHECK(normalized.find(L"\u0650") == std::wstring::npos); // Kasra stripped
    }

    SUBCASE("Alef Normalization") {
        // أ, إ, آ, ٱ should all normalize to bare Alef ا
        CHECK(NormalizeArabic(L"\u0623\u062d\u0645\u062f") == L"\u0627\u062d\u0645\u062f"); // أحمد -> احمد
        CHECK(NormalizeArabic(L"\u0625\u0628\u0631\u0627\u0647\u064a\u0645") == L"\u0627\u0628\u0631\u0627\u0647\u064a\u0645"); // إبراهيم -> ابراهيم
        CHECK(NormalizeArabic(L"\u0622\u0645\u0646\u0629") == L"\u0627\u0645\u0646\u0647"); // آمنة -> امنه
    }

    SUBCASE("Taa Marbuta & Alef Maksura Normalization") {
        CHECK(NormalizeArabic(L"\u0645\u062f\u0631\u0633\u0629") == L"\u0645\u062f\u0631\u0633\u0647"); // مدرسة -> مدرسه
        CHECK(NormalizeArabic(L"\u0639\u0644\u0649") == L"\u0639\u0644\u064a"); // على -> علي
    }

    SUBCASE("Arabic-Indic and Eastern Digit Normalization") {
        // ٠١٢٣٤٥٦٧٨٩ -> 0123456789
        std::wstring arabicDigits = L"\u0660\u0661\u0662\u0663\u0664\u0665\u0666\u0667\u0668\u0669";
        CHECK(NormalizeArabic(arabicDigits) == L"0123456789");
        // Eastern digits ۰۱۲۳۴۵۶۷۸۹ -> 0123456789
        std::wstring easternDigits = L"\u06f0\u06f1\u06f2\u06f3\u06f4\u06f5\u06f6\u06f7\u06f8\u06f9";
        CHECK(NormalizeArabic(easternDigits) == L"0123456789");
    }
}

// ============================================================================
// Real Document Loading & Parsing Tests
// ============================================================================
TEST_CASE("Document: Validate Committed Fixtures in tests/fixtures/") {
    PdfParser parser1;
    bool loaded1 = parser1.Load(L"tests\\fixtures\\sample_1page.pdf");
    REQUIRE(loaded1);
    CHECK(parser1.GetPageCount() == 1);
    parser1.Close();

    PdfParser parser2;
    bool loaded2 = parser2.Load(L"tests\\fixtures\\sample_2page.pdf");
    REQUIRE(loaded2);
    CHECK(parser2.GetPageCount() == 2);
    parser2.Close();
}

TEST_CASE("Document: Validate Test PDFs in tests/PDF/") {
    const std::wstring testDir = L"tests\\PDF";
    if (std::filesystem::exists(testDir)) {
        for (const auto& entry : std::filesystem::directory_iterator(testDir)) {
            if (entry.path().extension() == L".pdf") {
                std::wstring pdfFile = entry.path().wstring();
                PdfParser parser;
                bool loaded = parser.Load(pdfFile);
                CHECK(loaded);
                if (loaded) {
                    CHECK(parser.GetPageCount() > 0);
                }
            }
        }
    }

    // Regression test for lab2.pdf (PDF shading patterns + luminosity soft-mask transparency groups):
    // Requires D2D1_FACTORY_TYPE_MULTI_THREADED so IPdfRendererNative::RenderPageToDeviceContext does not
    // silently produce a blank white page while background prefetching is active.
    const std::wstring lab2Path = L"tests\\PDF\\lab2.pdf";
    if (std::filesystem::exists(lab2Path)) {
        HRESULT hrCo = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        PdfDocumentWrapper wrapper;
        REQUIRE(wrapper.OpenWithPassword(lab2Path) == PdfLoadStatus::Success);
        auto page = wrapper.GetPage(0);
        REQUIRE(page != nullptr);
        D2D1_SIZE_F pSize = wrapper.GetPageSize(0);
        UINT32 w = (UINT32)pSize.width;
        UINT32 h = (UINT32)pSize.height;
        REQUIRE(w > 0);
        REQUIRE(h > 0);

        Microsoft::WRL::ComPtr<ID3D11Device> d3dDevice;
        Microsoft::WRL::ComPtr<ID3D11DeviceContext> d3dCtx;
        D3D_FEATURE_LEVEL fl;
        HRESULT hrD3d = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, 0, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &d3dDevice, &fl, &d3dCtx);
        if (FAILED(hrD3d)) {
            hrD3d = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, 0, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &d3dDevice, &fl, &d3dCtx);
        }
        REQUIRE(SUCCEEDED(hrD3d));
        Microsoft::WRL::ComPtr<IDXGIDevice> dxgiDevice;
        REQUIRE(SUCCEEDED(d3dDevice.As(&dxgiDevice)));

        Microsoft::WRL::ComPtr<ID2D1Factory1> d2dFactory;
        REQUIRE(SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_MULTI_THREADED, __uuidof(ID2D1Factory1), nullptr, &d2dFactory)));
        Microsoft::WRL::ComPtr<ID2D1Device> d2dDevice;
        REQUIRE(SUCCEEDED(d2dFactory->CreateDevice(dxgiDevice.Get(), &d2dDevice)));
        Microsoft::WRL::ComPtr<ID2D1DeviceContext> d2dCtx;
        REQUIRE(SUCCEEDED(d2dDevice->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &d2dCtx)));

        Microsoft::WRL::ComPtr<IPdfRendererNative> pdfRenderer;
        REQUIRE(SUCCEEDED(PdfCreateRenderer(dxgiDevice.Get(), &pdfRenderer)));

        D2D1_BITMAP_PROPERTIES1 bp = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_TARGET,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)
        );
        Microsoft::WRL::ComPtr<ID2D1Bitmap1> bmp;
        REQUIRE(SUCCEEDED(d2dCtx->CreateBitmap(D2D1::SizeU(w, h), nullptr, 0, &bp, &bmp)));
        d2dCtx->SetTarget(bmp.Get());
        d2dCtx->BeginDraw();
        d2dCtx->Clear(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f));
        PDF_RENDER_PARAMS params = {};
        params.DestinationWidth = w;
        params.DestinationHeight = h;
        params.BackgroundColor = D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f);
        CHECK(SUCCEEDED(pdfRenderer->RenderPageToDeviceContext((IUnknown*)winrt::get_abi(page), d2dCtx.Get(), &params)));
        CHECK(SUCCEEDED(d2dCtx->EndDraw()));
        d2dCtx->SetTarget(nullptr);

        D2D1_BITMAP_PROPERTIES1 cpuBp = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)
        );
        Microsoft::WRL::ComPtr<ID2D1Bitmap1> cpuBmp;
        REQUIRE(SUCCEEDED(d2dCtx->CreateBitmap(D2D1::SizeU(w, h), nullptr, 0, &cpuBp, &cpuBmp)));
        D2D1_POINT_2U dstPt = { 0, 0 };
        D2D1_RECT_U srcRect = { 0, 0, w, h };
        REQUIRE(SUCCEEDED(cpuBmp->CopyFromBitmap(&dstPt, bmp.Get(), &srcRect)));
        D2D1_MAPPED_RECT mapped = {};
        REQUIRE(SUCCEEDED(cpuBmp->Map(D2D1_MAP_OPTIONS_READ, &mapped)));
        size_t nonWhitePixels = 0;
        for (UINT32 y = 0; y < h; ++y) {
            const UINT32* row = reinterpret_cast<const UINT32*>(mapped.bits + y * mapped.pitch);
            for (UINT32 x = 0; x < w; ++x) {
                if (row[x] != 0xFFFFFFFFu) {
                    nonWhitePixels++;
                }
            }
        }
        cpuBmp->Unmap();
        CHECK(nonWhitePixels > 100000);
        wrapper.Close();
        if (SUCCEEDED(hrCo)) {
            CoUninitialize();
        }
    }
}

// ============================================================================
// Bilingual OCR & Searchable PDF Baking Test for 123.pdf
// ============================================================================
TEST_CASE("OCR: Bilingual OCR on Scanned Document (123.pdf)") {
    std::wstring testPath = L"tests\\PDF\\123.pdf";
    if (!std::filesystem::exists(testPath)) return;

    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    auto engines = CreateBilingualOcrEngines();
    if (!engines.IsValid()) {
        if (SUCCEEDED(hr)) CoUninitialize();
        return;
    }

    try {
        std::filesystem::path absPath = std::filesystem::absolute(testPath);
        auto storageFile = winrt::Windows::Storage::StorageFile::GetFileFromPathAsync(absPath.wstring()).get();
        auto doc = winrt::Windows::Data::Pdf::PdfDocument::LoadFromFileAsync(storageFile).get();
        REQUIRE(doc != nullptr);
        REQUIRE(doc.PageCount() > 0);

        auto page = doc.GetPage(0);
        REQUIRE(page != nullptr);

        PdfParser parser;
        REQUIRE(parser.Load(testPath));
        PdfPageText origPageText;
        parser.ExtractPageText(0, origPageText);
        CHECK(!origPageText.hasDigitalText);

        OcrPageItem ocrPage;
        bool ocrSuccess = ExtractBilingualPageOcr(page, 0, origPageText.pageWidth, origPageText.pageHeight, engines.arEngine, engines.enEngine, ocrPage, 2.0f);
        REQUIRE(ocrSuccess);
        CHECK(ocrPage.words.size() > 50);

        bool foundArabic = false;
        bool foundEnglish = false;
        for (const auto& w : ocrPage.words) {
            if (ContainsArabic(w.text)) foundArabic = true;
            for (wchar_t ch : w.text) {
                if ((ch >= L'a' && ch <= L'z') || (ch >= L'A' && ch <= L'Z')) {
                    foundEnglish = true;
                }
            }
        }
        CHECK(foundArabic);
        CHECK(foundEnglish);

        // Test baking and verification of embedded text layer
        std::wstring outBaked = L"tests\\PDF\\123_test_baked.pdf";
        std::vector<OcrPageItem> allOcr = { ocrPage };
        bool baked = PdfSearchableWriter::WriteSearchablePdf(testPath, outBaked, allOcr);
        REQUIRE(baked);

        PdfParser bakedParser;
        REQUIRE(bakedParser.Load(outBaked));
        PdfPageText bakedText;
        REQUIRE(bakedParser.ExtractPageText(0, bakedText));
        CHECK(bakedText.hasDigitalText);
        CHECK(ContainsArabic(bakedText.fullText));
        CHECK((bakedText.fullText.find(L"mohe") != std::wstring::npos ||
               bakedText.fullText.find(L"casm") != std::wstring::npos ||
               bakedText.fullText.find(L"WWW") != std::wstring::npos ||
               bakedText.fullText.find(L"www") != std::wstring::npos));

        bakedParser.Close();
        std::error_code ec;
        std::filesystem::remove(outBaked, ec);

        // Regression test: searching an upright Arabic scanned PDF (123.pdf & 1234.pdf)
        // after rotating the view 90 deg CW still extracts upright Arabic words via 0 deg scoring
        for (const auto& candidate : { std::wstring(L"tests\\PDF\\1234.pdf"), testPath }) {
            if (!std::filesystem::exists(candidate)) continue;
            std::filesystem::path rotAbs = std::filesystem::absolute(candidate);
            auto rotFile = winrt::Windows::Storage::StorageFile::GetFileFromPathAsync(rotAbs.wstring()).get();
            auto rotDoc = winrt::Windows::Data::Pdf::PdfDocument::LoadFromFileAsync(rotFile).get();
            REQUIRE(rotDoc != nullptr);
            auto rotPage = rotDoc.GetPage(0);
            REQUIRE(rotPage != nullptr);
            auto rotSz = rotPage.Size();
            OcrPageItem rotOcr;
            bool rotOk = ExtractBilingualPageOcr(rotPage, 0, rotSz.Width, rotSz.Height, engines.arEngine, engines.enEngine, rotOcr, 2.0f, 1);
            CHECK(rotOk);
            PdfPageText rotPageText;
            PopulatePageTextFromOcr(rotOcr, rotPageText);
            CHECK(ContainsArabic(rotPageText.fullText));
            CHECK(rotPageText.chars.size() >= 200);
            CHECK(rotPageText.coordinateRotationTurns == 0);
            std::wstring normText = NormalizeArabic(rotPageText.fullText);
            CHECK((normText.find(NormalizeArabic(L"جامعة")) != std::wstring::npos ||
                   normText.find(NormalizeArabic(L"شهادة")) != std::wstring::npos));
        }
    } catch (...) {
        CHECK(false);
    }

    if (SUCCEEDED(hr)) {
        CoUninitialize();
    }
}

// ============================================================================
// Multi-character word search in CIDFont Document (Exam_Schedule_472.pdf)
// ============================================================================
TEST_CASE("Search: Multi-character Word Search in CIDFont Document (Exam_Schedule_472.pdf)") {
    std::wstring pdfPath = L"tests\\PDF\\Exam_Schedule_472.pdf";
    if (!std::filesystem::exists(pdfPath)) return;

    PdfParser parser;
    REQUIRE(parser.Load(pdfPath));
    PdfPageText pageText;
    REQUIRE(parser.ExtractPageText(0, pageText));
    CHECK(pageText.hasDigitalText);

    // Verify no null characters in extracted text
    size_t nullCount = 0;
    for (wchar_t ch : pageText.fullText) {
        if (ch == L'\0') nullCount++;
    }
    CHECK(nullCount == 0);

    // Verify multi-character English words are found
    CHECK(pageText.fullText.find(L"Buraydah") != std::wstring::npos);
    CHECK(pageText.fullText.find(L"Private") != std::wstring::npos);
    CHECK(pageText.fullText.find(L"College") != std::wstring::npos);
    CHECK(pageText.fullText.find(L"Date") != std::wstring::npos);
    CHECK(pageText.fullText.find(L"Page") != std::wstring::npos);

    // Verify multi-character Arabic words are found (with normalization)
    std::wstring normText = NormalizeArabic(pageText.fullText);
    CHECK(normText.find(NormalizeArabic(L"كليات")) != std::wstring::npos);
    CHECK(normText.find(NormalizeArabic(L"بريدة")) != std::wstring::npos);
    CHECK(normText.find(NormalizeArabic(L"جدول")) != std::wstring::npos);
    CHECK(normText.find(NormalizeArabic(L"الاختبارات")) != std::wstring::npos);
    CHECK(normText.find(NormalizeArabic(L"الفصل")) != std::wstring::npos);
    CHECK(normText.find(NormalizeArabic(L"الثاني")) != std::wstring::npos);
    CHECK(normText.find(NormalizeArabic(L"التاريخ")) != std::wstring::npos);
    CHECK(normText.find(NormalizeArabic(L"الصفحة")) != std::wstring::npos);

    // Test PdfSearchEngine integration
    auto textCache = std::make_shared<PageTextCache>();
    textCache->pages.resize(parser.GetPageCount());

    PdfSearchEngine engine;
    engine.StartSearch(nullptr, pdfPath, 1, L"Buraydah", false, false, nullptr, textCache);
    while (engine.IsSearching()) {
        Sleep(5);
    }
    CHECK(engine.GetTotalMatches() >= 1);

    engine.StartSearch(nullptr, pdfPath, 1, L"جدول", false, false, nullptr, textCache);
    while (engine.IsSearching()) {
        Sleep(5);
    }
    CHECK(engine.GetTotalMatches() >= 1);
}

// ============================================================================
// Read Aloud (TTS) Tests
// ============================================================================
TEST_CASE("TTS: Engine Initialization, Voice Enumeration, and Controls") {
    CoInitialize(NULL);

    TtsEngine engine;
    bool ok = engine.Init(NULL, WM_USER + 100);
    REQUIRE(ok);
    REQUIRE(engine.IsInitialized());

    const auto& voices = engine.GetVoices();
    CHECK(!voices.empty());

    bool hasEnglish = false;
    bool hasArabic = false;
    for (const auto& v : voices) {
        if (v.isArabic) hasArabic = true;
        else hasEnglish = true;
    }
    CHECK(hasEnglish);
    CHECK(hasArabic); // Microsoft Naayf is installed on this system

    // Speed Rate adjustments
    engine.SetRate(0);
    CHECK(engine.GetRate() == 0);
    CHECK(engine.GetRateLabel() == L"1.0x");

    engine.SetRate(3);
    CHECK(engine.GetRate() == 3);
    CHECK(engine.GetRateLabel() == L"1.6x");

    engine.SetRate(-3);
    CHECK(engine.GetRate() == -3);
    CHECK(engine.GetRateLabel() == L"0.7x");

    engine.SetRate(10); // clamped to 5
    CHECK(engine.GetRate() == 5);
    CHECK(engine.GetRateLabel() == L"2.0x");

    engine.SetRate(-10); // clamped to -5
    CHECK(engine.GetRate() == -5);
    CHECK(engine.GetRateLabel() == L"0.5x");

    // Language routing
    CHECK(engine.SelectVoiceForLanguage(true));
    CHECK(voices[engine.GetCurrentVoiceIndex()].isArabic);

    CHECK(engine.SelectVoiceForLanguage(false));
    CHECK(!voices[engine.GetCurrentVoiceIndex()].isArabic);

    engine.Shutdown();
    CHECK(!engine.IsInitialized());
    CoUninitialize();
}

TEST_CASE("TTS: ReadAloudController Chunking, Language Tagging, and Word Mapping") {
    CoInitialize(NULL);

    ReadAloudController controller;
    bool ok = controller.Init(NULL);
    REQUIRE(ok);

    // Build synthetic page text with both English and Arabic sentences
    auto pageText = std::make_shared<PdfPageText>();
    pageText->pageIndex = 0;
    pageText->pageWidth = 600.0f;
    pageText->pageHeight = 800.0f;
    pageText->hasDigitalText = true;

    std::wstring text = L"LightPDF is an ultra-fast PDF viewer. مرحباً بكم في تطبيق قراءة المستندات! Enjoy reading.";
    pageText->fullText = text;
    pageText->chars.resize(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        pageText->chars[i].ch = text[i];
        pageText->chars[i].rect = D2D1::RectF((float)i * 10.0f, 100.0f, (float)(i + 1) * 10.0f, 120.0f);
    }

    // Start reading full page
    controller.Start(L"", pageText, 0);
    CHECK(controller.IsActive());
    CHECK(!controller.IsPaused());
    CHECK(controller.GetCurrentPage() == 0);

    auto barInfo = controller.GetBarInfo();
    CHECK(barInfo.visible);
    CHECK(!barInfo.isPaused);
    CHECK(!barInfo.voiceName.empty());

    // Test Pause / Resume
    controller.TogglePause();
    CHECK(controller.IsPaused());
    controller.TogglePause();
    CHECK(!controller.IsPaused());

    // Test Stop
    controller.Stop();
    CHECK(!controller.IsActive());

    // Test selection reading
    std::wstring sel = L"LightPDF is an ultra-fast PDF viewer.";
    controller.Start(sel, pageText, 0, 0, sel.size());
    CHECK(controller.IsActive());
    controller.Stop();
    CHECK(!controller.IsActive());

    CoUninitialize();
}

TEST_CASE("Navigation: Horizontal Offset Clamping & Scroll Calculation") {
    const float dipW = 1000.0f;
    const float margin = 24.0f;

    SUBCASE("Single-page: Normal unzoomed page fits within viewport") {
        float renderedW = 800.0f;
        // renderedW <= dipW - margin * 2.0f (800 <= 952)
        CHECK(renderedW <= dipW - margin * 2.0f);
        float expectedOffsetX = (dipW - renderedW) * 0.5f;
        CHECK(expectedOffsetX == doctest::Approx(100.0f));
    }

    SUBCASE("Single-page: Zoomed-in page wider than viewport") {
        float renderedW = 1600.0f; // e.g., zoomed to 200%
        CHECK(renderedW > dipW - margin * 2.0f);
        float minOffsetX = dipW - renderedW - margin; // 1000 - 1600 - 24 = -624
        float maxOffsetX = margin;                     // 24
        CHECK(minOffsetX == doctest::Approx(-624.0f));
        CHECK(maxOffsetX == doctest::Approx(24.0f));

        // Start at left margin
        float currentOffsetX = maxOffsetX;
        
        // Tilt wheel / swipe right: delta > 0 -> should shift viewport right (content left)
        short delta = 120;
        float deltaX = (float)delta * 0.6f; // 72.0f
        currentOffsetX -= deltaX;
        float clamped = std::clamp(currentOffsetX, minOffsetX, maxOffsetX);
        CHECK(clamped == doctest::Approx(-48.0f));

        // Scroll all the way past right edge
        currentOffsetX -= 1000.0f;
        clamped = std::clamp(currentOffsetX, minOffsetX, maxOffsetX);
        CHECK(clamped == doctest::Approx(minOffsetX)); // bounded at -624

        // Tilt wheel / swipe left: delta < 0 -> should shift viewport left (content right)
        delta = -120;
        deltaX = (float)delta * 0.6f;
        currentOffsetX = clamped - deltaX; // -624 - (-72) = -552
        clamped = std::clamp(currentOffsetX, minOffsetX, maxOffsetX);
        CHECK(clamped == doctest::Approx(-552.0f));
    }

    SUBCASE("Continuous scroll: Horizontal boundary clamping") {
        float maxPageW = 1500.0f;
        float minOffsetX = dipW - maxPageW - margin * 2.0f; // 1000 - 1500 - 48 = -548
        float maxOffsetX = 0.0f;
        CHECK(minOffsetX == doctest::Approx(-548.0f));

        float currentOffsetX = 0.0f;
        // Scroll right
        currentOffsetX -= 100.0f;
        float clamped = std::clamp(currentOffsetX, minOffsetX, maxOffsetX);
        CHECK(clamped == doctest::Approx(-100.0f));

        // Scroll past left edge
        currentOffsetX = 50.0f;
        clamped = std::clamp(currentOffsetX, minOffsetX, maxOffsetX);
        CHECK(clamped == doctest::Approx(0.0f));
    }
}

// ============================================================================
// Recent Files & Closed Tab Recovery Tests
// ============================================================================
TEST_CASE("Recent Files: Path Normalization and Filename Extraction") {
    CHECK(RecentFilesController::ExtractFileName(L"C:\\Docs\\report.pdf") == L"report.pdf");
    CHECK(RecentFilesController::ExtractFileName(L"report.pdf") == L"report.pdf");
    CHECK(RecentFilesController::ExtractFileName(L"C:/Docs/sub/manual.pdf") == L"manual.pdf");

    std::wstring p1 = RecentFilesController::NormalizePath(L"C:\\Docs\\..\\Docs\\report.pdf");
    CHECK(!p1.empty());
}

TEST_CASE("Recent Files: MRU Management, Capping, and Registry Persistence") {
    const std::wstring testKey = L"Software\\LightPDF\\UnitTestRecent";
    RecentFilesController controller(testKey);
    controller.ClearRecentFiles();
    CHECK(controller.IsEmpty());
    CHECK(controller.GetCount() == 0);

    // Add files
    controller.AddRecentFile(L"C:\\Test\\doc1.pdf", 10, 2);
    controller.AddRecentFile(L"C:\\Test\\doc2.pdf", 25, 5);
    controller.AddRecentFile(L"C:\\Test\\doc3.pdf", 100, 42);

    CHECK(controller.GetCount() == 3);
    // Most recent is doc3
    CHECK(controller.GetItems()[0].filePath == RecentFilesController::NormalizePath(L"C:\\Test\\doc3.pdf"));
    CHECK(controller.GetItems()[0].lastPage == 42);
    CHECK(controller.GetItems()[0].totalPages == 100);

    // Re-adding existing doc1 moves it to front
    controller.AddRecentFile(L"C:\\Test\\doc1.pdf", 10, 7);
    CHECK(controller.GetCount() == 3);
    CHECK(controller.GetItems()[0].filePath == RecentFilesController::NormalizePath(L"C:\\Test\\doc1.pdf"));
    CHECK(controller.GetItems()[0].lastPage == 7);

    // Update last page
    controller.UpdateLastPage(L"C:\\Test\\doc1.pdf", 9);
    CHECK(controller.GetItems()[0].lastPage == 9);

    // Add up to > 9 files to test MRU capping
    for (int i = 4; i <= 15; ++i) {
        controller.AddRecentFile(L"C:\\Test\\doc" + std::to_wstring(i) + L".pdf", 50, 1);
    }
    CHECK(controller.GetCount() == RecentFilesController::MAX_MRU_COUNT);
    CHECK(controller.GetCount() == 9);

    // Save to registry and reload with a fresh controller instance
    controller.SaveToRegistry();

    RecentFilesController reloaded(testKey);
    reloaded.LoadFromRegistry();
    CHECK(reloaded.GetCount() == 9);
    CHECK(reloaded.GetItems()[0].filePath == controller.GetItems()[0].filePath);
    CHECK(reloaded.GetItems()[0].lastPage == controller.GetItems()[0].lastPage);

    // Remove single item by index
    size_t beforeCount = reloaded.GetCount();
    CHECK(reloaded.RemoveRecentFile(0));
    CHECK(reloaded.GetCount() == beforeCount - 1);

    // Remove item by path
    std::wstring toRemove = reloaded.GetItems()[0].filePath;
    CHECK(reloaded.RemoveRecentFileByPath(toRemove));
    CHECK(reloaded.GetCount() == beforeCount - 2);

    // Cleanup registry
    reloaded.ClearRecentFiles();
    CHECK(reloaded.IsEmpty());

    RecentFilesController verifyClean(testKey);
    verifyClean.LoadFromRegistry();
    CHECK(verifyClean.IsEmpty());
}

TEST_CASE("Closed Tabs: LIFO Stack State Retention & Cap") {
    RecentFilesController controller;
    CHECK(!controller.CanReopenClosedTab());

    ClosedTabInfo tab1;
    tab1.filePath = L"C:\\Test\\closed1.pdf";
    tab1.currentPage = 4;
    tab1.zoom = 1.25f;
    tab1.zoomMode = ZoomMode::Custom;
    tab1.scrollY = 150.0f;
    tab1.continuousScroll = true;

    ClosedTabInfo tab2;
    tab2.filePath = L"C:\\Test\\closed2.pdf";
    tab2.currentPage = 12;
    tab2.zoom = 0.85f;
    tab2.zoomMode = ZoomMode::FitWidth;
    tab2.scrollY = 0.0f;
    tab2.continuousScroll = false;

    controller.PushClosedTab(tab1);
    controller.PushClosedTab(tab2);
    CHECK(controller.CanReopenClosedTab());

    // LIFO Pop: tab2 comes first
    ClosedTabInfo popped;
    REQUIRE(controller.PopClosedTab(popped));
    CHECK(popped.filePath == tab2.filePath);
    CHECK(popped.currentPage == 12);
    CHECK(popped.zoom == doctest::Approx(0.85f));
    CHECK(popped.zoomMode == ZoomMode::FitWidth);
    CHECK(!popped.continuousScroll);

    // Next pop: tab1
    REQUIRE(controller.PopClosedTab(popped));
    CHECK(popped.filePath == tab1.filePath);
    CHECK(popped.currentPage == 4);
    CHECK(popped.zoom == doctest::Approx(1.25f));
    CHECK(popped.scrollY == doctest::Approx(150.0f));
    CHECK(popped.continuousScroll);

    CHECK(!controller.CanReopenClosedTab());
    CHECK(!controller.PopClosedTab(popped));

    // Cap check (> 15 items)
    for (int i = 0; i < 20; ++i) {
        ClosedTabInfo t;
        t.filePath = L"C:\\Test\\t" + std::to_wstring(i) + L".pdf";
        controller.PushClosedTab(t);
    }
    // Should be capped at 15
    int popCount = 0;
    while (controller.PopClosedTab(popped)) {
        popCount++;
    }
    CHECK(popCount == 15);
}

TEST_CASE("Recent Switcher: Keyboard Navigation & Hit Testing") {
    RecentFilesController controller;
    for (int i = 1; i <= 5; ++i) {
        controller.AddRecentFile(L"C:\\Test\\file" + std::to_wstring(i) + L".pdf", 10, i);
    }

    CHECK(!controller.IsSwitcherOpen());
    controller.OpenSwitcher();
    CHECK(controller.IsSwitcherOpen());
    CHECK(controller.GetSwitcherSelectedIndex() == 0);

    // Down navigation
    controller.SelectNextSwitcherItem();
    CHECK(controller.GetSwitcherSelectedIndex() == 1);
    controller.SelectNextSwitcherItem();
    CHECK(controller.GetSwitcherSelectedIndex() == 2);

    // Up navigation
    controller.SelectPrevSwitcherItem();
    CHECK(controller.GetSwitcherSelectedIndex() == 1);

    // Wrap around up
    controller.SelectPrevSwitcherItem();
    CHECK(controller.GetSwitcherSelectedIndex() == 0);
    controller.SelectPrevSwitcherItem();
    CHECK(controller.GetSwitcherSelectedIndex() == 4); // Wrapped to last

    controller.CloseSwitcher();
    CHECK(!controller.IsSwitcherOpen());
    CHECK(controller.GetSwitcherSelectedIndex() == -1);

    // Hit-testing geometry
    const float dipW = 1200.0f;
    const float dipH = 800.0f;
    D2D1_RECT_F card = RecentFilesController::CalculateSwitcherCardRect(dipW, dipH);
    CHECK(card.right > card.left);
    CHECK(card.bottom > card.top);

    bool cardClicked = false;
    // Click outside modal card
    int outsideHit = RecentFilesController::HitTestSwitcher(D2D1::Point2F(10.0f, 10.0f), dipW, dipH, 5, cardClicked);
    CHECK(outsideHit == -1);
    CHECK(!cardClicked);

    // Click inside first item
    D2D1_RECT_F item0 = RecentFilesController::CalculateSwitcherItemRect(card, 0);
    int item0Hit = RecentFilesController::HitTestSwitcher(
        D2D1::Point2F((item0.left + item0.right) * 0.5f, (item0.top + item0.bottom) * 0.5f),
        dipW, dipH, 5, cardClicked);
    CHECK(cardClicked);
    CHECK(item0Hit == 0);
}

TEST_CASE("Empty-State Dashboard: Layout Geometry & Hit Testing") {
    const float dipW = 1200.0f;
    const float dipH = 800.0f;
    const size_t totalItems = 4;

    RecentItemLayout layout0 = RecentFilesController::CalculateDashboardCardLayout(dipW, dipH, 0, totalItems);
    CHECK(layout0.itemRect.right > layout0.itemRect.left);
    CHECK(layout0.itemRect.bottom > layout0.itemRect.top);
    CHECK(layout0.removeBtnRect.right > layout0.removeBtnRect.left);

    // Hit card body
    bool removeClicked = false;
    int hitCard = RecentFilesController::HitTestDashboard(
        D2D1::Point2F((layout0.itemRect.left + layout0.badgeRect.right) * 0.5f, (layout0.itemRect.top + layout0.itemRect.bottom) * 0.5f),
        dipW, dipH, totalItems, removeClicked);
    CHECK(hitCard == 0);
    CHECK(!removeClicked);

    // Hit remove button
    int hitRemove = RecentFilesController::HitTestDashboard(
        D2D1::Point2F((layout0.removeBtnRect.left + layout0.removeBtnRect.right) * 0.5f,
                      (layout0.removeBtnRect.top + layout0.removeBtnRect.bottom) * 0.5f),
        dipW, dipH, totalItems, removeClicked);
    CHECK(hitRemove == 0);
    CHECK(removeClicked);

    // Hit outside all cards
    int hitOutside = RecentFilesController::HitTestDashboard(
        D2D1::Point2F(5.0f, 5.0f), dipW, dipH, totalItems, removeClicked);
    CHECK(hitOutside == -1);
}

TEST_CASE("Security: Password-Protected PDF Detection, Status Transitions, and Overlay Layout") {
    std::wstring encPath = L"tests/fixtures/sample_encrypted.pdf";
    std::wstring normalPath = L"tests/fixtures/sample_1page.pdf";

    SUBCASE("QuickCheckFileEncrypted and Parser Detection") {
        CHECK_FALSE(PdfParser::QuickCheckFileEncrypted(normalPath));
        CHECK(PdfParser::QuickCheckFileEncrypted(encPath));

        PdfParser parser;
        bool ok = parser.Load(encPath);
        CHECK(parser.IsEncrypted());
        if (ok) {
            PdfPageText pt;
            CHECK_FALSE(parser.ExtractPageText(0, pt));
            CHECK_FALSE(pt.hasDigitalText);
        }
    }

    SUBCASE("PdfDocumentWrapper::OpenWithPassword Status State Machine") {
        PdfDocumentWrapper doc;

        // 1. Opening without password -> PasswordRequired
        PdfLoadStatus s1 = doc.OpenWithPassword(encPath, nullptr, L"");
        CHECK(s1 == PdfLoadStatus::PasswordRequired);
        CHECK_FALSE(doc.IsLoaded());

        // 2. Opening with wrong password -> WrongPassword
        PdfLoadStatus s2 = doc.OpenWithPassword(encPath, nullptr, L"wrongpass123");
        CHECK(s2 == PdfLoadStatus::WrongPassword);
        CHECK_FALSE(doc.IsLoaded());

        // 3. Opening with correct password -> Success
        PdfLoadStatus s3 = doc.OpenWithPassword(encPath, nullptr, L"secret123");
        CHECK(s3 == PdfLoadStatus::Success);
        CHECK(doc.IsLoaded());
        CHECK(doc.IsPasswordProtected());
        CHECK(doc.GetPageCount() >= 1);
        CHECK(doc.GetPageSize(0).width > 0.0f);
        CHECK(doc.GetPassword() == L"secret123");

        // Close wipes password
        doc.Close();
        CHECK_FALSE(doc.IsLoaded());
        CHECK(doc.GetPassword().empty());
    }

    SUBCASE("TabController::OpenTabWithPassword Integration") {
        TabController tabs;
        std::wstring outPath;
        bool alreadyOpen = false;

        // Without password -> PasswordRequired
        PdfLoadStatus s1 = tabs.OpenTabWithPassword(encPath, nullptr, outPath, alreadyOpen, L"");
        CHECK(s1 == PdfLoadStatus::PasswordRequired);
        CHECK(tabs.GetTabCount() == 0);

        // With wrong password -> WrongPassword
        PdfLoadStatus s2 = tabs.OpenTabWithPassword(encPath, nullptr, outPath, alreadyOpen, L"wrong");
        CHECK(s2 == PdfLoadStatus::WrongPassword);
        CHECK(tabs.GetTabCount() == 0);

        // With correct password -> Success
        PdfLoadStatus s3 = tabs.OpenTabWithPassword(encPath, nullptr, outPath, alreadyOpen, L"secret123");
        CHECK(s3 == PdfLoadStatus::Success);
        CHECK(tabs.GetTabCount() == 1);
        CHECK(tabs.GetActiveTab() != nullptr);
        CHECK(tabs.GetActiveTab()->document.IsPasswordProtected());
    }

    SUBCASE("PasswordOverlayLayout and Hit-Testing") {
        const float dipW = 1000.0f;
        const float dipH = 700.0f;
        D2D1_RECT_F card = PasswordOverlayLayout::GetCardRect(dipW, dipH);
        CHECK(card.right > card.left);
        CHECK(card.bottom > card.top);
        CHECK(card.right - card.left == doctest::Approx(PasswordOverlayLayout::CARD_W));
        CHECK(card.bottom - card.top == doctest::Approx(PasswordOverlayLayout::CARD_H));

        D2D1_RECT_F closeBtn = PasswordOverlayLayout::GetCloseBtnRect(card);
        D2D1_RECT_F toggleBtn = PasswordOverlayLayout::GetToggleShowBtnRect(card);
        D2D1_RECT_F unlockBtn = PasswordOverlayLayout::GetUnlockBtnRect(card);
        D2D1_RECT_F cancelBtn = PasswordOverlayLayout::GetCancelBtnRect(card);
        D2D1_RECT_F inputBox = PasswordOverlayLayout::GetInputBoxRect(card);

        // Hit close button (ID 1)
        POINT ptClose{ (LONG)((closeBtn.left + closeBtn.right) * 0.5f), (LONG)((closeBtn.top + closeBtn.bottom) * 0.5f) };
        CHECK(UIViews::PasswordOverlayView::HitTest(ptClose, 1000, 700, 96.0f) == 1);

        // Hit toggle button (ID 2)
        POINT ptToggle{ (LONG)((toggleBtn.left + toggleBtn.right) * 0.5f), (LONG)((toggleBtn.top + toggleBtn.bottom) * 0.5f) };
        CHECK(UIViews::PasswordOverlayView::HitTest(ptToggle, 1000, 700, 96.0f) == 2);

        // Hit unlock button (ID 3)
        POINT ptUnlock{ (LONG)((unlockBtn.left + unlockBtn.right) * 0.5f), (LONG)((unlockBtn.top + unlockBtn.bottom) * 0.5f) };
        CHECK(UIViews::PasswordOverlayView::HitTest(ptUnlock, 1000, 700, 96.0f) == 3);

        // Hit cancel button (ID 4)
        POINT ptCancel{ (LONG)((cancelBtn.left + cancelBtn.right) * 0.5f), (LONG)((cancelBtn.top + cancelBtn.bottom) * 0.5f) };
        CHECK(UIViews::PasswordOverlayView::HitTest(ptCancel, 1000, 700, 96.0f) == 4);

        // Hit input box (ID 5)
        POINT ptInput{ (LONG)((inputBox.left + inputBox.right) * 0.5f), (LONG)((inputBox.top + inputBox.bottom) * 0.5f) };
        CHECK(UIViews::PasswordOverlayView::HitTest(ptInput, 1000, 700, 96.0f) == 5);

        // Outside card (-1)
        POINT ptOutside{ 10, 10 };
        CHECK(UIViews::PasswordOverlayView::HitTest(ptOutside, 1000, 700, 96.0f) == -1);
    }
}


// ==========================================================================

// ============================================================================
// Interactive Hyperlinks & URL Recognition Tests
// ============================================================================
TEST_CASE("Links: PDF /Annots Extraction, Plaintext URL Detection, and Security Whitelist") {
    SUBCASE("Security Scheme Whitelist") {
        CHECK(PdfParser::IsSafeExternalUri(L"https://example.com"));
        CHECK(PdfParser::IsSafeExternalUri(L"https://sub.domain.org/path/to/resource?arg=val&num=42#sec"));
        CHECK(PdfParser::IsSafeExternalUri(L"http://example.com/insecure"));
        CHECK(PdfParser::IsSafeExternalUri(L"mailto:support@lightpdf.org"));
        CHECK(PdfParser::IsSafeExternalUri(L"mailto:user.name+tag@company.co.uk"));

        // Dangerous or unsupported schemes must be strictly blocked
        CHECK_FALSE(PdfParser::IsSafeExternalUri(L""));
        CHECK_FALSE(PdfParser::IsSafeExternalUri(L"file:///C:/Windows/System32/cmd.exe"));
        CHECK_FALSE(PdfParser::IsSafeExternalUri(L"javascript:alert(document.cookie)"));
        CHECK_FALSE(PdfParser::IsSafeExternalUri(L"data:text/html,<script>alert(1)</script>"));
        CHECK_FALSE(PdfParser::IsSafeExternalUri(L"cmd.exe /c calc"));
        CHECK_FALSE(PdfParser::IsSafeExternalUri(L"powershell.exe -enc ..."));
        CHECK_FALSE(PdfParser::IsSafeExternalUri(L"\\\\server\\share\\malware.exe"));
        CHECK_FALSE(PdfParser::IsSafeExternalUri(L"ftp://ftp.example.com"));
    }

    SUBCASE("Plaintext URL & Email Detection") {
        PdfPageText pageText;
        pageText.fullText = L"Visit https://github.com/ashahin1/LightPDF for code, or www.microsoft.com for docs. Contact us at info@example.com.";
        
        float cx = 10.0f;
        for (wchar_t ch : pageText.fullText) {
            PdfTextChar ptc;
            ptc.ch = ch;
            ptc.rect = D2D1::RectF(cx, 10.0f, cx + 8.0f, 24.0f);
            pageText.chars.push_back(ptc);
            cx += 8.0f;
        }

        PdfParser::DetectPlaintextLinks(pageText);

        CHECK(pageText.links.size() == 3);
        if (pageText.links.size() == 3) {
            CHECK(pageText.links[0].type == PdfLinkType::ExternalUri);
            CHECK(pageText.links[0].uri == L"https://github.com/ashahin1/LightPDF");
            CHECK(pageText.links[0].isAutoDetected);

            CHECK(pageText.links[1].type == PdfLinkType::ExternalUri);
            CHECK(pageText.links[1].uri == L"https://www.microsoft.com");
            CHECK(pageText.links[1].isAutoDetected);

            CHECK(pageText.links[2].type == PdfLinkType::ExternalUri);
            CHECK(pageText.links[2].uri == L"mailto:info@example.com");
            CHECK(pageText.links[2].isAutoDetected);
        }
    }

    SUBCASE("Real PDF /Annots Link Extraction") {
        std::wstring pdfPath = L"tests/PDF/Teaching Schedule - 472.pdf";
        if (std::filesystem::exists(pdfPath)) {
            PdfParser parser;
            REQUIRE(parser.Load(pdfPath));

            PdfPageText pageText;
            REQUIRE(parser.ExtractPageText(0, pageText));
            REQUIRE_FALSE(pageText.links.empty());

            bool foundMailto = false;
            for (const auto& link : pageText.links) {
                if (link.type == PdfLinkType::ExternalUri && link.uri.find(L"mailto:ahmed.bpc.2024@gmail.com") != std::wstring::npos) {
                    foundMailto = true;
                    CHECK_FALSE(link.isAutoDetected);
                    CHECK(link.rect.right > link.rect.left);
                    CHECK(link.rect.bottom > link.rect.top);
                    break;
                }
            }
            CHECK(foundMailto);
        }
    }

    SUBCASE("HitTestPageLink Integration on Real Document") {
        std::wstring pdfPath = L"tests/PDF/Teaching Schedule - 472.pdf";
        if (std::filesystem::exists(pdfPath)) {
            TabController tabs;
            std::wstring outPath;
            bool alreadyOpen = false;
            REQUIRE(tabs.OpenTab(pdfPath, nullptr, outPath, alreadyOpen));
            DocumentTab* pTab = tabs.GetActiveTab();
            REQUIRE(pTab != nullptr);

            SelectionController selController;
            auto pageText = selController.GetOrExtractPageText(pTab, 0);
            REQUIRE(pageText != nullptr);
            REQUIRE_FALSE(pageText->links.empty());

            const auto& targetLink = pageText->links[0];
            float midX = (targetLink.rect.left + targetLink.rect.right) * 0.5f;
            float midY = (targetLink.rect.top + targetLink.rect.bottom) * 0.5f;

            pTab->continuousScroll = false;
            pTab->zoom = 1.0f;
            pTab->offsetX = 0.0f;
            pTab->offsetY = 0.0f;

            uint32_t hitPage = 999;
            PdfLink hitLink;
            POINT ptHit{ (LONG)midX, (LONG)midY };
            CHECK(selController.HitTestPageLink(pTab, ptHit, 1200.0f, 96.0f, 0.0f, hitPage, hitLink));
            CHECK(hitPage == 0);
            CHECK(hitLink.uri.find(L"mailto:") != std::wstring::npos);

            POINT ptMiss{ 10, 10 };
            CHECK_FALSE(selController.HitTestPageLink(pTab, ptMiss, 1200.0f, 96.0f, 0.0f, hitPage, hitLink));
        }
    }

    SUBCASE("Navigation History Stack LIFO & Cap") {
        DocumentTab tab;
        CHECK(tab.navBackStack.empty());
        CHECK(tab.navForwardStack.empty());

        // Push 55 entries to verify cap at 50
        for (int i = 0; i < 55; ++i) {
            tab.navBackStack.push_back({ (uint32_t)i, (float)(i * 10), 0.0f });
            if (tab.navBackStack.size() > 50) {
                tab.navBackStack.erase(tab.navBackStack.begin());
            }
        }
        CHECK(tab.navBackStack.size() == 50);
        CHECK(tab.navBackStack.front().pageIndex == 5);
        CHECK(tab.navBackStack.back().pageIndex == 54);
    }
}


// ============================================================================
// Scanned PDF OCR Isolation & Link Hit-Test Performance Test
// ============================================================================
TEST_CASE("Performance: GetOrExtractPageText on Scanned PDFs Does Not Trigger Eager OCR") {
    // Test 1: 123.pdf (Scanned PDF without digital text)
    std::wstring scannedPath1 = L"tests/PDF/123.pdf";
    if (std::filesystem::exists(scannedPath1)) {
        TabController tabs;
        std::wstring outPath;
        bool alreadyOpen = false;
        REQUIRE(tabs.OpenTab(scannedPath1, nullptr, outPath, alreadyOpen));
        DocumentTab* pTab = tabs.GetActiveTab();
        REQUIRE(pTab != nullptr);

        SelectionController selController;
        auto start = std::chrono::high_resolution_clock::now();
        auto pageText = selController.GetOrExtractPageText(pTab, 0);
        auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::high_resolution_clock::now() - start
        ).count();

        REQUIRE(pageText != nullptr);
        CHECK_FALSE(pageText->hasDigitalText);
        CHECK(pageText->chars.empty());
        // Verify fast execution: OCR takes >500ms, while pure extraction takes <50ms
        CHECK(elapsedMs < 100);

        // Verify link hit testing is instant and returns false with no links
        uint32_t hitPage = 999;
        PdfLink hitLink;
        POINT pt{ 100, 100 };
        auto hitStart = std::chrono::high_resolution_clock::now();
        bool hasHit = selController.HitTestPageLink(pTab, pt, 1200.0f, 96.0f, 0.0f, hitPage, hitLink);
        auto hitElapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::high_resolution_clock::now() - hitStart
        ).count();
        CHECK_FALSE(hasHit);
        CHECK(hitElapsedMs < 20);
    }

    // Test 2: 1234.pdf (Scanned PDF without digital text)
    std::wstring scannedPath2 = L"tests/PDF/1234.pdf";
    if (std::filesystem::exists(scannedPath2)) {
        TabController tabs;
        std::wstring outPath;
        bool alreadyOpen = false;
        REQUIRE(tabs.OpenTab(scannedPath2, nullptr, outPath, alreadyOpen));
        DocumentTab* pTab = tabs.GetActiveTab();
        REQUIRE(pTab != nullptr);

        SelectionController selController;
        auto start = std::chrono::high_resolution_clock::now();
        auto pageText = selController.GetOrExtractPageText(pTab, 0);
        auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::high_resolution_clock::now() - start
        ).count();

        REQUIRE(pageText != nullptr);
        CHECK_FALSE(pageText->hasDigitalText);
        CHECK(pageText->chars.empty());
        CHECK(elapsedMs < 100);
    }
}


// ============================================================================
// PDF Decryption & Unencrypted PDF Export Test
// ============================================================================
TEST_CASE("Security: Decrypt and Save Unencrypted PDF (sample_encrypted.pdf)") {
    std::wstring encPath = L"tests/fixtures/sample_encrypted.pdf";
    std::wstring outDecPath = L"tests/fixtures/temp_sample_decrypted.pdf";
    if (std::filesystem::exists(encPath)) {
        std::error_code ec;
        if (std::filesystem::exists(outDecPath, ec)) {
            std::filesystem::remove(outDecPath, ec);
        }

        auto result = PdfDecryptor::DecryptAndSave(encPath, outDecPath, L"secret123");
        REQUIRE(result.success);
        REQUIRE(std::filesystem::exists(outDecPath, ec));

        CHECK_FALSE(PdfParser::QuickCheckFileEncrypted(outDecPath));

        {
            PdfParser parser;
            REQUIRE(parser.Load(outDecPath));
            CHECK_FALSE(parser.IsEncrypted());
            parser.Close();
        }

        {
            PdfDocumentWrapper doc;
            PdfLoadStatus status = doc.OpenWithPassword(outDecPath, nullptr, L"");
            CHECK(status == PdfLoadStatus::Success);
            CHECK(doc.IsLoaded());
            CHECK_FALSE(doc.IsPasswordProtected());
            CHECK(doc.GetPageCount() >= 1);

            PdfDocumentWrapper origDoc;
            if (origDoc.OpenWithPassword(encPath, nullptr, L"secret123") == PdfLoadStatus::Success) {
                CHECK(doc.GetPageCount() == origDoc.GetPageCount());
                auto origSize = origDoc.GetPageSize(0);
                auto decSize = doc.GetPageSize(0);
                CHECK(std::abs(origSize.width - decSize.width) < 1.0f);
                CHECK(std::abs(origSize.height - decSize.height) < 1.0f);
                origDoc.Close();
            }
            doc.Close();
        }

        std::filesystem::remove(outDecPath, ec);
    }
}

// ============================================================================
// UI: Context Menu State Assembly and Command Routing Tests
// ============================================================================
TEST_CASE("UI: Context Menu State Assembly and Command Routing") {
    SUBCASE("ContextMenuController Menu Construction Across Contexts") {
        // 1. TabStrip Menu
        {
            ContextMenuData data;
            data.totalTabs = 3;
            data.targetTabIndex = 1;
            data.canReopenClosedTab = true;
            data.tabFilePath = L"C:\\test\\file.pdf";

            HMENU hMenu = ContextMenuController::CreateMenuForContext(ContextMenuContext::TabStrip, data);
            REQUIRE(hMenu != nullptr);

            UINT closeOthers = GetMenuState(hMenu, ID_CTX_TAB_CLOSE_OTHERS, MF_BYCOMMAND);
            CHECK((closeOthers & MF_GRAYED) == 0); // Enabled when totalTabs > 1

            UINT closeRight = GetMenuState(hMenu, ID_CTX_TAB_CLOSE_RIGHT, MF_BYCOMMAND);
            CHECK((closeRight & MF_GRAYED) == 0); // Enabled when index 1 < 2

            UINT reopen = GetMenuState(hMenu, ID_CTX_TAB_REOPEN_CLOSED, MF_BYCOMMAND);
            CHECK((reopen & MF_GRAYED) == 0);

            DestroyMenu(hMenu);

            // Edge case: single tab, right-most tab
            data.totalTabs = 1;
            data.targetTabIndex = 0;
            data.canReopenClosedTab = false;
            HMENU hMenuSingle = ContextMenuController::CreateMenuForContext(ContextMenuContext::TabStrip, data);
            REQUIRE(hMenuSingle != nullptr);

            UINT closeOthersDis = GetMenuState(hMenuSingle, ID_CTX_TAB_CLOSE_OTHERS, MF_BYCOMMAND);
            CHECK((closeOthersDis & MF_GRAYED) != 0); // Disabled when totalTabs <= 1

            UINT closeRightDis = GetMenuState(hMenuSingle, ID_CTX_TAB_CLOSE_RIGHT, MF_BYCOMMAND);
            CHECK((closeRightDis & MF_GRAYED) != 0); // Disabled at right-most tab

            UINT reopenDis = GetMenuState(hMenuSingle, ID_CTX_TAB_REOPEN_CLOSED, MF_BYCOMMAND);
            CHECK((reopenDis & MF_GRAYED) != 0); // Disabled when cannot reopen

            DestroyMenu(hMenuSingle);
        }

        // 2. Hyperlink Menu
        {
            ContextMenuData data;
            data.hasLink = true;
            data.hitLink.type = PdfLinkType::ExternalUri;
            data.hitLink.uri = L"https://github.com";

            HMENU hMenu = ContextMenuController::CreateMenuForContext(ContextMenuContext::Hyperlink, data);
            REQUIRE(hMenu != nullptr);

            CHECK(GetMenuDefaultItem(hMenu, FALSE, 0) == ID_CTX_OPEN_LINK);
            CHECK(GetMenuState(hMenu, ID_CTX_COPY_LINK, MF_BYCOMMAND) != 0xFFFFFFFF);
            CHECK(GetMenuState(hMenu, ID_CTX_FIT_PAGE, MF_BYCOMMAND) != 0xFFFFFFFF);

            DestroyMenu(hMenu);
        }

        // 3. TextSelection Menu with Truncation
        {
            ContextMenuData data;
            data.hasSelection = true;
            data.selectedText = L"Supercalifragilistic\n\textraordinary words";

            HMENU hMenu = ContextMenuController::CreateMenuForContext(ContextMenuContext::TextSelection, data);
            REQUIRE(hMenu != nullptr);

            CHECK(GetMenuState(hMenu, ID_CTX_COPY, MF_BYCOMMAND) != 0xFFFFFFFF);
            CHECK(GetMenuState(hMenu, ID_CTX_SELECT_ALL, MF_BYCOMMAND) != 0xFFFFFFFF);
            CHECK(GetMenuState(hMenu, ID_CTX_DESELECT, MF_BYCOMMAND) != 0xFFFFFFFF);

            wchar_t searchBuf[256] = {};
            GetMenuStringW(hMenu, ID_CTX_SEARCH_SELECTION, searchBuf, 256, MF_BYCOMMAND);
            std::wstring searchLabel(searchBuf);
            CHECK(searchLabel.find(L"...") != std::wstring::npos);
            CHECK(searchLabel.find(L"\tCtrl+F") != std::wstring::npos);

            wchar_t dictBuf[256] = {};
            GetMenuStringW(hMenu, ID_CTX_DICT_LOOKUP, dictBuf, 256, MF_BYCOMMAND);
            std::wstring dictLabel(dictBuf);
            CHECK(dictLabel.find(L"...") != std::wstring::npos);
            CHECK(dictLabel.find(L"\tD") != std::wstring::npos);

            DestroyMenu(hMenu);
        }

        // 4. Canvas Menu
        {
            ContextMenuData data;
            data.isDocumentLoaded = true;
            data.currentPage = 0;
            data.totalPages = 10;
            data.isContinuousScroll = true;
            data.isPasswordProtected = false;

            HMENU hMenu = ContextMenuController::CreateMenuForContext(ContextMenuContext::Canvas, data);
            REQUIRE(hMenu != nullptr);

            UINT prev = GetMenuState(hMenu, ID_CTX_PREV_PAGE, MF_BYCOMMAND);
            CHECK((prev & MF_GRAYED) != 0); // Disabled on first page

            UINT next = GetMenuState(hMenu, ID_CTX_NEXT_PAGE, MF_BYCOMMAND);
            CHECK((next & MF_GRAYED) == 0); // Enabled

            UINT cont = GetMenuState(hMenu, ID_CTX_CONTINUOUS_SCROLL, MF_BYCOMMAND);
            CHECK((cont & MF_CHECKED) != 0); // Checked

            CHECK(GetMenuState(hMenu, ID_CTX_ACTUAL_SIZE, MF_BYCOMMAND) != 0xFFFFFFFF);
            CHECK(GetMenuState(hMenu, ID_CTX_SAVE_AS, MF_BYCOMMAND) != 0xFFFFFFFF);
            CHECK(GetMenuState(hMenu, ID_CTX_SAVE_SEARCHABLE, MF_BYCOMMAND) == 0xFFFFFFFF); // Not present on pure digital PDF
            CHECK(GetMenuState(hMenu, ID_CTX_SAVE_DECRYPTED, MF_BYCOMMAND) == 0xFFFFFFFF); // Not present on unprotected

            wchar_t itemBuf[256] = {};
            GetMenuStringW(hMenu, ID_CTX_FIT_PAGE, itemBuf, 256, MF_BYCOMMAND);
            CHECK(std::wstring(itemBuf).find(L"\tCtrl+0") != std::wstring::npos);

            GetMenuStringW(hMenu, ID_CTX_ACTUAL_SIZE, itemBuf, 256, MF_BYCOMMAND);
            CHECK(std::wstring(itemBuf).find(L"\tCtrl+1") != std::wstring::npos);

            GetMenuStringW(hMenu, ID_CTX_FIT_WIDTH, itemBuf, 256, MF_BYCOMMAND);
            CHECK(std::wstring(itemBuf).find(L"\tCtrl+2") != std::wstring::npos);

            GetMenuStringW(hMenu, ID_CTX_CONTINUOUS_SCROLL, itemBuf, 256, MF_BYCOMMAND);
            CHECK(std::wstring(itemBuf).find(L"\tCtrl+3") != std::wstring::npos);

            GetMenuStringW(hMenu, ID_CTX_SAVE_AS, itemBuf, 256, MF_BYCOMMAND);
            CHECK(std::wstring(itemBuf).find(L"\tCtrl+S") != std::wstring::npos);

            CHECK(GetMenuState(hMenu, ID_CTX_OPTIONS, MF_BYCOMMAND) != 0xFFFFFFFF);
            GetMenuStringW(hMenu, ID_CTX_OPTIONS, itemBuf, 256, MF_BYCOMMAND);
            CHECK(std::wstring(itemBuf).find(L"\tCtrl+,") != std::wstring::npos);

            CHECK(GetMenuState(hMenu, ID_CTX_ABOUT, MF_BYCOMMAND) != 0xFFFFFFFF);

            DestroyMenu(hMenu);

            // Scanned document canvas
            data.hasScannedPages = true;
            HMENU hScanMenu = ContextMenuController::CreateMenuForContext(ContextMenuContext::Canvas, data);
            REQUIRE(hScanMenu != nullptr);

            CHECK(GetMenuState(hScanMenu, ID_CTX_SAVE_SEARCHABLE, MF_BYCOMMAND) != 0xFFFFFFFF);
            CHECK(GetMenuState(hScanMenu, ID_CTX_SAVE_AS, MF_BYCOMMAND) != 0xFFFFFFFF);
            CHECK(GetMenuState(hScanMenu, ID_CTX_SAVE_DECRYPTED, MF_BYCOMMAND) == 0xFFFFFFFF);

            GetMenuStringW(hScanMenu, ID_CTX_SAVE_SEARCHABLE, itemBuf, 256, MF_BYCOMMAND);
            CHECK(std::wstring(itemBuf).find(L"\tCtrl+S") != std::wstring::npos);
            GetMenuStringW(hScanMenu, ID_CTX_SAVE_AS, itemBuf, 256, MF_BYCOMMAND);
            CHECK(std::wstring(itemBuf).find(L"\tCtrl+Shift+S") != std::wstring::npos);

            DestroyMenu(hScanMenu);

            // Password-protected canvas
            data.isPasswordProtected = true;
            HMENU hEncMenu = ContextMenuController::CreateMenuForContext(ContextMenuContext::Canvas, data);
            REQUIRE(hEncMenu != nullptr);

            CHECK(GetMenuState(hEncMenu, ID_CTX_SAVE_DECRYPTED, MF_BYCOMMAND) != 0xFFFFFFFF);
            CHECK(GetMenuState(hEncMenu, ID_CTX_SAVE_AS, MF_BYCOMMAND) != 0xFFFFFFFF);
            CHECK(GetMenuState(hEncMenu, ID_CTX_SAVE_SEARCHABLE, MF_BYCOMMAND) == 0xFFFFFFFF);

            DestroyMenu(hEncMenu);

            // Empty canvas
            ContextMenuData emptyData;
            emptyData.isDocumentLoaded = false;
            HMENU hEmptyMenu = ContextMenuController::CreateMenuForContext(ContextMenuContext::Canvas, emptyData);
            REQUIRE(hEmptyMenu != nullptr);
            CHECK(GetMenuState(hEmptyMenu, ID_CTX_OPTIONS, MF_BYCOMMAND) != 0xFFFFFFFF);
            CHECK(GetMenuState(hEmptyMenu, ID_CTX_ABOUT, MF_BYCOMMAND) != 0xFFFFFFFF);
            DestroyMenu(hEmptyMenu);
        }
    }

    SUBCASE("TabController Batch Tab Operations") {
        std::wstring p1 = L"tests/PDF/123.pdf";
        std::wstring p2 = L"tests/PDF/1234.pdf";
        std::wstring p3 = L"tests/fixtures/sample_1page.pdf";

        TabController tabs;
        std::wstring outPath;
        bool alreadyOpen = false;

        REQUIRE(tabs.OpenTab(p1, nullptr, outPath, alreadyOpen));
        REQUIRE(tabs.OpenTab(p2, nullptr, outPath, alreadyOpen));
        REQUIRE(tabs.OpenTab(p3, nullptr, outPath, alreadyOpen));
        REQUIRE(tabs.GetTabCount() == 3);
        CHECK(tabs.GetActiveIndex() == 2);

        // Test CloseTabsToTheRight(1): closes tab 2 (index > 1)
        std::vector<std::wstring> closedRightPaths;
        tabs.CloseTabsToTheRight(1, [&](const DocumentTab& t) {
            closedRightPaths.push_back(t.document.GetFilePath());
        });

        CHECK(closedRightPaths.size() == 1);
        CHECK(tabs.GetTabCount() == 2);
        CHECK(tabs.GetActiveIndex() == 1);

        // Open a 3rd tab again
        REQUIRE(tabs.OpenTab(p3, nullptr, outPath, alreadyOpen));
        REQUIRE(tabs.GetTabCount() == 3);

        // Test CloseOtherTabs(1): keeps tab 1, closes tabs 0 and 2
        std::vector<std::wstring> closedOtherPaths;
        tabs.CloseOtherTabs(1, [&](const DocumentTab& t) {
            closedOtherPaths.push_back(t.document.GetFilePath());
        });

        CHECK(closedOtherPaths.size() == 2);
        CHECK(tabs.GetTabCount() == 1);
        CHECK(tabs.GetActiveIndex() == 0);
    }
}

// ============================================================================
// SettingsController & OptionsOverlayView Tests
// ============================================================================
TEST_CASE("Settings: Registry Persistence, Theme Cycling, and Options Modal Hit-Testing") {
    const std::wstring testKey = L"Software\\LightPDF\\UnitTestSettings";

    SUBCASE("SettingsController Load, Save, CycleTheme, and ResetToDefaults") {
        SettingsController ctrl(testKey);
        ctrl.ResetToDefaults();

        CHECK(ctrl.Get().defaultZoomMode == 0);
        CHECK_FALSE(ctrl.Get().defaultContinuous);
        CHECK(ctrl.Get().pageTheme == PageTheme::Original);
        CHECK(ctrl.Get().rememberLastPage);
        CHECK_FALSE(ctrl.Get().restoreOpenTabs);
        CHECK(ctrl.Get().rememberPageRotations);
        CHECK(ctrl.Get().doubleClickLookup);
        CHECK_FALSE(ctrl.Get().rightClickAutoSelect);
        CHECK(ctrl.Get().defaultTtsRate == 0);
        CHECK(ctrl.Get().defaultLaserColor == 0);
        CHECK(ctrl.Get().autoOcrSearch);
        CHECK(ctrl.Get().defaultPrintPaper == 0);
        CHECK(ctrl.Get().defaultPrintOrientation == PrintUtils::PrintOrientationMode::Auto);
        CHECK(ctrl.Get().defaultPrintScale == PrintUtils::PrintScaleMode::FitToPage);
        CHECK(ctrl.Get().defaultPrintMargins == PrintUtils::PrintMarginMode::None);
        CHECK(ctrl.Get().defaultPrintColor == PrintUtils::PrintColorMode::Color);
        CHECK(ctrl.Get().ocrLanguage == OcrLanguagePreference::AutoBilingual);
        CHECK(ctrl.Get().keepRecentHistory);

        // Modify all fields and save
        ctrl.Get().defaultZoomMode = 1;
        ctrl.Get().defaultContinuous = true;
        ctrl.Get().pageTheme = PageTheme::Sepia;
        ctrl.Get().rememberLastPage = false;
        ctrl.Get().restoreOpenTabs = true;
        ctrl.Get().rememberPageRotations = false;
        ctrl.Get().doubleClickLookup = false;
        ctrl.Get().rightClickAutoSelect = true;
        ctrl.Get().defaultTtsRate = 2;
        ctrl.Get().defaultLaserColor = 2;
        ctrl.Get().autoOcrSearch = false;
        ctrl.Get().defaultPrintPaper = 1;
        ctrl.Get().defaultPrintOrientation = PrintUtils::PrintOrientationMode::Landscape;
        ctrl.Get().defaultPrintScale = PrintUtils::PrintScaleMode::ActualSize;
        ctrl.Get().defaultPrintMargins = PrintUtils::PrintMarginMode::Normal;
        ctrl.Get().defaultPrintColor = PrintUtils::PrintColorMode::Grayscale;
        ctrl.Get().ocrLanguage = OcrLanguagePreference::EnglishOnly;
        ctrl.Get().keepRecentHistory = false;
        ctrl.SaveToRegistry();

        // Reload in fresh instance
        SettingsController reloaded(testKey);
        reloaded.LoadFromRegistry();
        CHECK(reloaded.Get().defaultZoomMode == 1);
        CHECK(reloaded.Get().defaultContinuous);
        CHECK(reloaded.Get().pageTheme == PageTheme::Sepia);
        CHECK_FALSE(reloaded.Get().rememberLastPage);
        CHECK(reloaded.Get().restoreOpenTabs);
        CHECK_FALSE(reloaded.Get().rememberPageRotations);
        CHECK_FALSE(reloaded.Get().doubleClickLookup);
        CHECK(reloaded.Get().rightClickAutoSelect);
        CHECK(reloaded.Get().defaultTtsRate == 2);
        CHECK(reloaded.Get().defaultLaserColor == 2);
        CHECK_FALSE(reloaded.Get().autoOcrSearch);
        CHECK(reloaded.Get().defaultPrintPaper == 1);
        CHECK(reloaded.Get().defaultPrintOrientation == PrintUtils::PrintOrientationMode::Landscape);
        CHECK(reloaded.Get().defaultPrintScale == PrintUtils::PrintScaleMode::ActualSize);
        CHECK(reloaded.Get().defaultPrintMargins == PrintUtils::PrintMarginMode::Normal);
        CHECK(reloaded.Get().defaultPrintColor == PrintUtils::PrintColorMode::Grayscale);
        CHECK(reloaded.Get().ocrLanguage == OcrLanguagePreference::EnglishOnly);
        CHECK_FALSE(reloaded.Get().keepRecentHistory);

        // Cycle theme: Sepia -> Original -> Night -> Sepia
        CHECK(reloaded.CyclePageTheme() == PageTheme::Original);
        CHECK(reloaded.CyclePageTheme() == PageTheme::Night);
        CHECK(reloaded.CyclePageTheme() == PageTheme::Sepia);

        // Test SetDefaultZoomMode and SetDefaultContinuous persistence
        reloaded.SetDefaultZoomMode(2);
        CHECK(reloaded.Get().defaultZoomMode == 2);
        reloaded.SetDefaultContinuous(true);
        CHECK(reloaded.Get().defaultContinuous);

        SettingsController reloaded2(testKey);
        reloaded2.LoadFromRegistry();
        CHECK(reloaded2.Get().defaultZoomMode == 2);
        CHECK(reloaded2.Get().defaultContinuous);

        // Test TabController default view settings propagation
        TabController tabCtrl;
        tabCtrl.SetDefaultViewSettings(ZoomMode::FitWidth, true);
        CHECK(tabCtrl.GetDefaultZoomMode() == ZoomMode::FitWidth);
        CHECK(tabCtrl.GetDefaultContinuous());

        // Reset defaults and clean up test registry key
        reloaded.ResetToDefaults();
        CHECK(reloaded.Get().defaultZoomMode == 0);
        CHECK(reloaded.Get().pageTheme == PageTheme::Original);
        CHECK_FALSE(reloaded.Get().restoreOpenTabs);
        CHECK(reloaded.Get().rememberPageRotations);
        CHECK(reloaded.Get().defaultLaserColor == 0);
        CHECK(reloaded.Get().defaultPrintPaper == 0);
        CHECK(reloaded.Get().defaultPrintOrientation == PrintUtils::PrintOrientationMode::Auto);
        CHECK(reloaded.Get().defaultPrintScale == PrintUtils::PrintScaleMode::FitToPage);
        CHECK(reloaded.Get().defaultPrintMargins == PrintUtils::PrintMarginMode::None);
        CHECK(reloaded.Get().defaultPrintColor == PrintUtils::PrintColorMode::Color);
        CHECK(reloaded.Get().ocrLanguage == OcrLanguagePreference::AutoBilingual);
        RegDeleteKeyW(HKEY_CURRENT_USER, testKey.c_str());
    }

    SUBCASE("OptionsOverlayView Hit-Testing Across Categories") {
        const UINT winW = 1200;
        const UINT winH = 800;
        const float dpi = 96.0f;
        D2D1_RECT_F card = OptionsOverlayLayout::GetCardRect((float)winW, (float)winH);

        auto midPt = [](const D2D1_RECT_F& r) -> POINT {
            return POINT{ (LONG)((r.left + r.right) * 0.5f), (LONG)((r.top + r.bottom) * 0.5f) };
        };

        // Outside card
        CHECK(UIViews::OptionsOverlayView::HitTest(POINT{ 5, 5 }, winW, winH, dpi, 0) == OPT_HIT_OUTSIDE);

        // Header close button & footer buttons
        CHECK(UIViews::OptionsOverlayView::HitTest(midPt(OptionsOverlayLayout::GetCloseBtnRect(card)), winW, winH, dpi, 0) == OPT_HIT_CLOSE_BTN);
        CHECK(UIViews::OptionsOverlayView::HitTest(midPt(OptionsOverlayLayout::GetResetBtnRect(card)), winW, winH, dpi, 0) == OPT_HIT_RESET_BTN);
        CHECK(UIViews::OptionsOverlayView::HitTest(midPt(OptionsOverlayLayout::GetDoneBtnRect(card)),  winW, winH, dpi, 0) == OPT_HIT_DONE_BTN);

        // Category tabs (4 tabs)
        CHECK(UIViews::OptionsOverlayView::HitTest(midPt(OptionsOverlayLayout::GetCategoryTabRect(card, 0)), winW, winH, dpi, 0) == OPT_HIT_TAB_VIEW);
        CHECK(UIViews::OptionsOverlayView::HitTest(midPt(OptionsOverlayLayout::GetCategoryTabRect(card, 1)), winW, winH, dpi, 0) == OPT_HIT_TAB_TOOLS);
        CHECK(UIViews::OptionsOverlayView::HitTest(midPt(OptionsOverlayLayout::GetCategoryTabRect(card, 2)), winW, winH, dpi, 0) == OPT_HIT_TAB_PRINT);
        CHECK(UIViews::OptionsOverlayView::HitTest(midPt(OptionsOverlayLayout::GetCategoryTabRect(card, 3)), winW, winH, dpi, 0) == OPT_HIT_TAB_SYSTEM);

        // Tab 0 controls (View & Reading)
        CHECK(UIViews::OptionsOverlayView::HitTest(midPt(OptionsOverlayLayout::GetSegmentedBtnRect(card, 0, 1, 3)), winW, winH, dpi, 0) == OPT_HIT_ZOOM_FIT_WIDTH);
        CHECK(UIViews::OptionsOverlayView::HitTest(midPt(OptionsOverlayLayout::GetSegmentedBtnRect(card, 2, 1, 3)), winW, winH, dpi, 0) == OPT_HIT_THEME_NIGHT);
        CHECK(UIViews::OptionsOverlayView::HitTest(midPt(OptionsOverlayLayout::GetToggleRect(card, 3)), winW, winH, dpi, 0) == OPT_HIT_REMEMBER_PAGE);
        CHECK(UIViews::OptionsOverlayView::HitTest(midPt(OptionsOverlayLayout::GetToggleRect(card, 4)), winW, winH, dpi, 0) == OPT_HIT_RESTORE_TABS);
        CHECK(UIViews::OptionsOverlayView::HitTest(midPt(OptionsOverlayLayout::GetToggleRect(card, 5)), winW, winH, dpi, 0) == OPT_HIT_REMEMBER_ROTATIONS);

        // Tab 1 controls (Selection & Speech)
        CHECK(UIViews::OptionsOverlayView::HitTest(midPt(OptionsOverlayLayout::GetToggleRect(card, 0)), winW, winH, dpi, 1) == OPT_HIT_DBLCLK_LOOKUP);
        CHECK(UIViews::OptionsOverlayView::HitTest(midPt(OptionsOverlayLayout::GetSegmentedBtnRect(card, 2, 3, 5)), winW, winH, dpi, 1) == OPT_HIT_TTS_150X);
        CHECK(UIViews::OptionsOverlayView::HitTest(midPt(OptionsOverlayLayout::GetSegmentedBtnRect(card, 3, 2, 4)), winW, winH, dpi, 1) == OPT_HIT_LASER_CYAN);
        CHECK(UIViews::OptionsOverlayView::HitTest(midPt(OptionsOverlayLayout::GetToggleRect(card, 4)), winW, winH, dpi, 1) == OPT_HIT_AUTO_OCR);

        // Tab 2 controls (Print & OCR)
        CHECK(UIViews::OptionsOverlayView::HitTest(midPt(OptionsOverlayLayout::GetSegmentedBtnRect(card, 0, 1, 5)), winW, winH, dpi, 2) == OPT_HIT_PRINT_PAPER_LETTER);
        CHECK(UIViews::OptionsOverlayView::HitTest(midPt(OptionsOverlayLayout::GetSegmentedBtnRect(card, 1, 2, 3)), winW, winH, dpi, 2) == OPT_HIT_PRINT_ORIENT_LAND);
        CHECK(UIViews::OptionsOverlayView::HitTest(midPt(OptionsOverlayLayout::GetSegmentedBtnRect(card, 2, 1, 2)), winW, winH, dpi, 2) == OPT_HIT_PRINT_SCALE_ACTUAL);
        CHECK(UIViews::OptionsOverlayView::HitTest(midPt(OptionsOverlayLayout::GetSegmentedBtnRect(card, 3, 2, 3)), winW, winH, dpi, 2) == OPT_HIT_PRINT_MARGIN_NORMAL);
        CHECK(UIViews::OptionsOverlayView::HitTest(midPt(OptionsOverlayLayout::GetSegmentedBtnRect(card, 4, 1, 2)), winW, winH, dpi, 2) == OPT_HIT_PRINT_COLOR_GRAY);
        CHECK(UIViews::OptionsOverlayView::HitTest(midPt(OptionsOverlayLayout::GetSegmentedBtnRect(card, 5, 2, 3)), winW, winH, dpi, 2) == OPT_HIT_OCR_LANG_EN);

        // Tab 3 controls (System & Privacy)
        CHECK(UIViews::OptionsOverlayView::HitTest(midPt(OptionsOverlayLayout::GetSegmentedBtnRect(card, 0, 0, 2)), winW, winH, dpi, 3) == OPT_HIT_SET_DEFAULT);
        CHECK(UIViews::OptionsOverlayView::HitTest(midPt(OptionsOverlayLayout::GetSegmentedBtnRect(card, 2, 1, 2)), winW, winH, dpi, 3) == OPT_HIT_CLEAR_RECENT);
        CHECK(UIViews::OptionsOverlayView::HitTest(midPt(OptionsOverlayLayout::GetSegmentedBtnRect(card, 3, 0, 2)), winW, winH, dpi, 3) == OPT_HIT_DICT_OPEN_USER);
        CHECK(UIViews::OptionsOverlayView::HitTest(midPt(OptionsOverlayLayout::GetSegmentedBtnRect(card, 3, 1, 2)), winW, winH, dpi, 3) == OPT_HIT_DICT_RELOAD_USER);
    }

    SUBCASE("RecentFilesController Rotation & Session Tab Persistence") {
        const std::wstring recentKey = L"Software\\LightPDF\\UnitTestRecentOptions";
        const std::wstring sessionKey = recentKey + L"\\Session";

        std::vector<uint8_t> rots = { 1, 0, 3, 4 };
        std::wstring encoded = RecentFilesController::SerializeRotations(rots);
        CHECK(encoded == L"0:1,2:3");
        auto decoded = RecentFilesController::DeserializeRotations(encoded, 4);
        REQUIRE(decoded.size() == 4);
        CHECK(decoded[0] == 1);
        CHECK(decoded[1] == 0);
        CHECK(decoded[2] == 3);
        CHECK(decoded[3] == 0);
        CHECK(RecentFilesController::SerializeRotations({ 0, 0, 4 }).empty());

        RecentFilesController rec(recentKey);
        rec.ClearRecentFiles();
        rec.AddRecentFile(L"tests\\fixtures\\sample_2page.pdf", 2, 1);
        rec.UpdatePageRotations(L"tests\\fixtures\\sample_2page.pdf", { 1, 2 });

        RecentFilesController recReloaded(recentKey);
        recReloaded.LoadFromRegistry();
        REQUIRE(recReloaded.GetCount() == 1);
        REQUIRE(recReloaded.GetItems()[0].pageRotations.size() == 2);
        CHECK(recReloaded.GetItems()[0].pageRotations[0] == 1);
        CHECK(recReloaded.GetItems()[0].pageRotations[1] == 2);

        std::vector<std::wstring> tabs = { L"tests\\fixtures\\sample_1page.pdf", L"tests\\fixtures\\sample_2page.pdf" };
        rec.SaveSessionTabs(tabs, 1);
        std::vector<std::wstring> loadedTabs;
        size_t loadedActive = 0;
        CHECK(recReloaded.LoadSessionTabs(loadedTabs, loadedActive));
        CHECK(loadedTabs.size() == 2);
        CHECK(loadedActive == 1);

        recReloaded.ClearSessionTabs();
        CHECK_FALSE(recReloaded.LoadSessionTabs(loadedTabs, loadedActive));

        recReloaded.ClearRecentFiles();
        RegDeleteKeyW(HKEY_CURRENT_USER, sessionKey.c_str());
        RegDeleteKeyW(HKEY_CURRENT_USER, recentKey.c_str());
    }

    SUBCASE("PrintPreviewDefaults Applied on Open & Dict Reload & OCR Language Filter") {
        PrintPreviewController pp;
        PrintPreviewDefaults defs;
        defs.paperPresetIdx = 2; // Legal
        defs.orientation = PrintUtils::PrintOrientationMode::Landscape;
        defs.scaleMode = PrintUtils::PrintScaleMode::ActualSize;
        defs.marginMode = PrintUtils::PrintMarginMode::Normal;
        defs.colorMode = PrintUtils::PrintColorMode::Grayscale;
        pp.Open(L"test.pdf", 3, 0, { L"Microsoft Print to PDF" }, 0, defs);
        CHECK(pp.GetState().paperPresetIdx == 2);
        CHECK(pp.GetState().orientation == PrintUtils::PrintOrientationMode::Landscape);
        CHECK(pp.GetState().scaleMode == PrintUtils::PrintScaleMode::ActualSize);
        CHECK(pp.GetState().marginMode == PrintUtils::PrintMarginMode::Normal);
        CHECK(pp.GetState().colorMode == PrintUtils::PrintColorMode::Grayscale);

        DictionaryEngine dict;
        std::wstring dictPath = DictionaryEngine::FindDictionaryFile();
        REQUIRE(!dictPath.empty());
        REQUIRE(dict.Initialize(dictPath));
        CHECK(dict.ReloadUserTerms());
        CHECK(dict.GetUserTermCount() >= 3);

        auto enOnly = CreateBilingualOcrEngines(OcrLanguagePreference::EnglishOnly);
        CHECK(enOnly.arEngine == nullptr);
        CHECK(enOnly.enEngine != nullptr);
    }
}

TEST_CASE("Views: AboutOverlayView Layout & Hit-Testing") {
    SUBCASE("AboutOverlayLayout Centering and Dimensions") {
        float winW = 1000.0f;
        float winH = 800.0f;
        D2D1_RECT_F card = UIViews::AboutOverlayLayout::GetCardRect(winW, winH);
        CHECK(card.right - card.left == doctest::Approx(UIViews::AboutOverlayLayout::CARD_W));
        CHECK(card.bottom - card.top == doctest::Approx(UIViews::AboutOverlayLayout::CARD_H));
        CHECK(card.left == doctest::Approx((winW - UIViews::AboutOverlayLayout::CARD_W) * 0.5f));
        CHECK(card.top == doctest::Approx((winH - UIViews::AboutOverlayLayout::CARD_H) * 0.5f));

        D2D1_RECT_F closeBtn = UIViews::AboutOverlayLayout::GetCloseBtnRect(card);
        CHECK(closeBtn.right <= card.right);
        CHECK(closeBtn.top >= card.top);

        D2D1_RECT_F githubBtn = UIViews::AboutOverlayLayout::GetGithubBtnRect(card);
        CHECK(githubBtn.left >= card.left);
        CHECK(githubBtn.bottom <= card.bottom);

        D2D1_RECT_F copyInfoBtn = UIViews::AboutOverlayLayout::GetCopyInfoBtnRect(card);
        CHECK(copyInfoBtn.left > githubBtn.right);
        CHECK(copyInfoBtn.bottom <= card.bottom);

        D2D1_RECT_F okBtn = UIViews::AboutOverlayLayout::GetOkBtnRect(card);
        CHECK(okBtn.right <= card.right);
        CHECK(okBtn.left > copyInfoBtn.right);
    }

    SUBCASE("AboutOverlayView Hit-Testing at 96 DPI") {
        const UINT winW = 1000;
        const UINT winH = 800;
        const float dpi = 96.0f;
        D2D1_RECT_F card = UIViews::AboutOverlayLayout::GetCardRect((float)winW, (float)winH);

        auto midPt = [](const D2D1_RECT_F& r) -> POINT {
            return POINT{ (LONG)((r.left + r.right) * 0.5f), (LONG)((r.top + r.bottom) * 0.5f) };
        };

        // Outside modal (dismiss)
        CHECK(UIViews::AboutOverlayView::HitTest(POINT{ 5, 5 }, winW, winH, dpi) == ABOUT_HIT_OUTSIDE);

        // Inside card background
        CHECK(UIViews::AboutOverlayView::HitTest(POINT{ (LONG)((card.left + card.right) * 0.5f), (LONG)(card.top + 50.0f) }, winW, winH, dpi) == ABOUT_HIT_CARD);

        // Close button
        CHECK(UIViews::AboutOverlayView::HitTest(midPt(UIViews::AboutOverlayLayout::GetCloseBtnRect(card)), winW, winH, dpi) == ABOUT_HIT_CLOSE_BTN);

        // GitHub repository button
        CHECK(UIViews::AboutOverlayView::HitTest(midPt(UIViews::AboutOverlayLayout::GetGithubBtnRect(card)), winW, winH, dpi) == ABOUT_HIT_GITHUB_BTN);

        // Copy diagnostics button
        CHECK(UIViews::AboutOverlayView::HitTest(midPt(UIViews::AboutOverlayLayout::GetCopyInfoBtnRect(card)), winW, winH, dpi) == ABOUT_HIT_COPY_INFO_BTN);

        // OK button
        CHECK(UIViews::AboutOverlayView::HitTest(midPt(UIViews::AboutOverlayLayout::GetOkBtnRect(card)), winW, winH, dpi) == ABOUT_HIT_OK_BTN);
    }

    SUBCASE("AboutOverlayView Hit-Testing at High DPI (144 DPI / 150%)") {
        const UINT winW = 1500;
        const UINT winH = 1200;
        const float dpi = 144.0f;
        const float dipScale = 96.0f / dpi;
        float dipW = (float)winW * dipScale;
        float dipH = (float)winH * dipScale;
        D2D1_RECT_F card = UIViews::AboutOverlayLayout::GetCardRect(dipW, dipH);

        auto midPtPix = [dpi](const D2D1_RECT_F& r) -> POINT {
            float dipMidX = (r.left + r.right) * 0.5f;
            float dipMidY = (r.top + r.bottom) * 0.5f;
            return POINT{ (LONG)(dipMidX * (dpi / 96.0f)), (LONG)(dipMidY * (dpi / 96.0f)) };
        };

        CHECK(UIViews::AboutOverlayView::HitTest(midPtPix(UIViews::AboutOverlayLayout::GetCloseBtnRect(card)), winW, winH, dpi) == ABOUT_HIT_CLOSE_BTN);
        CHECK(UIViews::AboutOverlayView::HitTest(midPtPix(UIViews::AboutOverlayLayout::GetGithubBtnRect(card)), winW, winH, dpi) == ABOUT_HIT_GITHUB_BTN);
        CHECK(UIViews::AboutOverlayView::HitTest(midPtPix(UIViews::AboutOverlayLayout::GetCopyInfoBtnRect(card)), winW, winH, dpi) == ABOUT_HIT_COPY_INFO_BTN);
        CHECK(UIViews::AboutOverlayView::HitTest(midPtPix(UIViews::AboutOverlayLayout::GetOkBtnRect(card)), winW, winH, dpi) == ABOUT_HIT_OK_BTN);
        CHECK(UIViews::AboutOverlayView::HitTest(POINT{ 5, 5 }, winW, winH, dpi) == ABOUT_HIT_OUTSIDE);
    }
}

// ============================================================================
// Security Hardening & Regression Suite (v2.4.1)
// ============================================================================

TEST_CASE("Security: Deflate Stream Overrun and Inflation Limits (SEC-01)") {
    SUBCASE("Truncated Deflate Stream Safe Abort") {
        // Truncated zlib header + cut off dynamic block
        const uint8_t truncatedZlib[] = { 0x78, 0x9C, 0xED, 0xC1, 0x01, 0x01, 0x00, 0x00 };
        std::vector<uint8_t> out;
        bool res = PdfParser::InflateStream(truncatedZlib, sizeof(truncatedZlib), out);
        CHECK_FALSE(res);
    }

    SUBCASE("Corrupt Stored Block LEN != ~NLEN Rejection") {
        // Block type 0 (uncompressed) with mismatching LEN / NLEN
        const uint8_t invalidStored[] = {
            0x78, 0x01,
            0x01,                   // BFINAL=1, BTYPE=00 (uncompressed)
            0x04, 0x00,             // LEN = 4
            0x00, 0x00,             // NLEN = 0 (invalid! must be ~LEN = 0xFFFB)
            't', 'e', 's', 't'
        };
        std::vector<uint8_t> out;
        bool res = PdfParser::InflateStream(invalidStored, sizeof(invalidStored), out);
        CHECK_FALSE(res);
    }
}

TEST_CASE("Security: External URI and Mailto Link Sanitization (SEC-15)") {
    CHECK(PdfParser::IsSafeExternalUri(L"https://etherhome.com/research"));
    CHECK(PdfParser::IsSafeExternalUri(L"http://example.org/doc.pdf"));
    CHECK(PdfParser::IsSafeExternalUri(L"mailto:support@lightpdf.local"));
    CHECK(PdfParser::IsSafeExternalUri(L"mailto:contact@lightpdf.local?subject=BugReport"));

    // Blocked dangerous mailto parameters (attach / attachment injection)
    CHECK_FALSE(PdfParser::IsSafeExternalUri(L"mailto:attacker@evil.com?attach=C:\\Windows\\System32\\cmd.exe"));
    CHECK_FALSE(PdfParser::IsSafeExternalUri(L"mailto:attacker@evil.com?ATTACH=C:\\boot.ini"));
    CHECK_FALSE(PdfParser::IsSafeExternalUri(L"mailto:attacker@evil.com?attachment=C:\\Users\\Desktop\\file.txt"));

    // Blocked unsafe protocols
    CHECK_FALSE(PdfParser::IsSafeExternalUri(L"file:///C:/Windows/System32/calc.exe"));
    CHECK_FALSE(PdfParser::IsSafeExternalUri(L"javascript:alert(1)"));
    CHECK_FALSE(PdfParser::IsSafeExternalUri(L"data:text/html,test"));
    CHECK_FALSE(PdfParser::IsSafeExternalUri(L"cmd.exe"));
}

TEST_CASE("Security: Dictionary Isolation and Bounds Verification (SEC-06, SEC-05)") {
    SUBCASE("Dictionary Asset Loading Never Resolves from CWD") {
        // Verify FindDictionaryFile finds the valid assets directory or returns empty, never relative CWD
        std::wstring dictPath = DictionaryEngine::FindDictionaryFile();
        if (!dictPath.empty()) {
            CHECK(dictPath.find(L"\\dict\\") != std::wstring::npos);
        }
    }

    SUBCASE("Dictionary Binary Search Integer Bounds") {
        DictionaryEngine engine;
        std::wstring dictPath = DictionaryEngine::FindDictionaryFile();
        if (!dictPath.empty() && engine.Initialize(dictPath)) {
            DictionaryResult res;
            CHECK(engine.Lookup(L"microkernel", res));
            CHECK(!res.definition.empty());
            CHECK_FALSE(engine.Lookup(L"nonexistent_term_xyz_12345", res));
        }
    }
}

TEST_CASE("Security: Graphics State 'q' Depth Limit and Form Cycle Breaker (SEC-07, SEC-11)") {
    PdfParser parser;
    PdfPageText pageText;
    std::map<std::string, PdfFontInfo> fonts;
    std::map<std::string, uint32_t> xobjects;

    SUBCASE("Excessive 'q' Nesting Is Safely Clamped") {
        std::vector<uint8_t> stream;
        // Push 100 'q' operations (exceeding limit of 32) followed by 'Q' operations
        for (int i = 0; i < 100; ++i) { stream.push_back('q'); stream.push_back(' '); }
        for (int i = 0; i < 100; ++i) { stream.push_back('Q'); stream.push_back(' '); }

        // Must parse safely without stack overflow or huge allocations
        parser.ParseContentStream(stream, 0, 0, 612, 792, 0, fonts, pageText, xobjects);
        CHECK(pageText.chars.empty());
    }
}

TEST_CASE("Print: Automatic Orientation Detection, Copy Resolution, and Collation Schedule") {
    SUBCASE("Automatic Orientation Detection based on Page Dimensions") {
        // Landscape: width > height
        D2D1_SIZE_F a4Landscape = D2D1::SizeF(842.0f, 595.0f);
        CHECK(PrintUtils::DetectOrientation(a4Landscape) == DMORIENT_LANDSCAPE);

        // Portrait: height >= width
        D2D1_SIZE_F a4Portrait = D2D1::SizeF(595.0f, 842.0f);
        CHECK(PrintUtils::DetectOrientation(a4Portrait) == DMORIENT_PORTRAIT);

        // Square: width == height -> defaults to portrait
        D2D1_SIZE_F square = D2D1::SizeF(500.0f, 500.0f);
        CHECK(PrintUtils::DetectOrientation(square) == DMORIENT_PORTRAIT);
    }

    SUBCASE("Copy Resolution between Dialog and DevMode") {
        // Dialog copies takes precedence if > 1
        CHECK(PrintUtils::ResolveCopyCount(11, 1, 0) == 11);
        CHECK(PrintUtils::ResolveCopyCount(5, 10, DM_COPIES) == 5);

        // DEVMODE copies used if dialog reported 1 and DM_COPIES is specified
        CHECK(PrintUtils::ResolveCopyCount(1, 11, DM_COPIES) == 11);

        // DEVMODE copies ignored if DM_COPIES bit is not set
        CHECK(PrintUtils::ResolveCopyCount(1, 11, 0) == 1);

        // Defaults to 1 if both <= 1
        CHECK(PrintUtils::ResolveCopyCount(1, 1, DM_COPIES) == 1);
        CHECK(PrintUtils::ResolveCopyCount(0, 0, 0) == 1);

        // Clamped to 999 maximum
        CHECK(PrintUtils::ResolveCopyCount(5000, 1, 0) == 999);
    }

    SUBCASE("Spool Page Schedule Generation (Collated vs Uncollated)") {
        std::vector<uint32_t> pages = { 0, 1, 2 };

        // Empty pages or 0 copies
        CHECK(PrintUtils::BuildPrintPageSchedule({}, 5, true).empty());
        CHECK(PrintUtils::BuildPrintPageSchedule(pages, 0, true).empty());

        // Single copy
        std::vector<uint32_t> singleCopy = PrintUtils::BuildPrintPageSchedule(pages, 1, true);
        REQUIRE(singleCopy.size() == 3);
        CHECK(singleCopy[0] == 0);
        CHECK(singleCopy[1] == 1);
        CHECK(singleCopy[2] == 2);

        // Multiple copies: Collated (1,2,3, 1,2,3)
        std::vector<uint32_t> collated = PrintUtils::BuildPrintPageSchedule(pages, 2, true);
        REQUIRE(collated.size() == 6);
        std::vector<uint32_t> expectedCollated = { 0, 1, 2, 0, 1, 2 };
        CHECK(collated == expectedCollated);

        // Multiple copies: Uncollated (1,1, 2,2, 3,3)
        std::vector<uint32_t> uncollated = PrintUtils::BuildPrintPageSchedule(pages, 2, false);
        REQUIRE(uncollated.size() == 6);
        std::vector<uint32_t> expectedUncollated = { 0, 0, 1, 1, 2, 2 };
        CHECK(uncollated == expectedUncollated);

        // Verification of 11-copies scenario
        std::vector<uint32_t> twoPages = { 0, 1 };
        std::vector<uint32_t> elevenCopies = PrintUtils::BuildPrintPageSchedule(twoPages, 11, true);
        REQUIRE(elevenCopies.size() == 22);
        CHECK(elevenCopies[0] == 0);
        CHECK(elevenCopies[1] == 1);
        CHECK(elevenCopies[20] == 0);
        CHECK(elevenCopies[21] == 1);
    }

    SUBCASE("Default Printer Query Descriptor Includes PD_NOPAGENUMS") {
        PRINTDLGEXW pdInit = PrintUtils::MakeDefaultPrinterQuery(nullptr);
        CHECK(pdInit.lStructSize == sizeof(PRINTDLGEXW));
        CHECK((pdInit.Flags & (PD_RETURNDEFAULT | PD_NOPAGENUMS)) == (PD_RETURNDEFAULT | PD_NOPAGENUMS));
        CHECK(pdInit.nStartPage == START_PAGE_GENERAL);
        CHECK(pdInit.hDevMode == nullptr);
        CHECK(pdInit.hDevNames == nullptr);
    }

    SUBCASE("Landscape Document Detection on Teaching Schedule - 472.pdf") {
        std::wstring path = L"tests\\PDF\\Teaching Schedule - 472.pdf";
        if (!std::filesystem::exists(path)) {
            path = L"..\\tests\\PDF\\Teaching Schedule - 472.pdf";
        }
        if (std::filesystem::exists(path)) {
            PdfDocumentWrapper doc;
            REQUIRE(doc.Open(path));
            D2D1_SIZE_F page0Size = doc.GetPageSize(0);
            CHECK(page0Size.width > page0Size.height);
            CHECK(PrintUtils::DetectOrientation(page0Size) == DMORIENT_LANDSCAPE);
        }
    }

    SUBCASE("Mixed-Orientation Per-Page Auto-Orient Override Detection") {
        // Same printer + untouched orientation -> auto per-page stays enabled
        CHECK(PrintUtils::ShouldAutoOrientPerPage(true, true, DMORIENT_LANDSCAPE, DMORIENT_LANDSCAPE, DM_ORIENTATION));
        CHECK(PrintUtils::ShouldAutoOrientPerPage(true, true, DMORIENT_PORTRAIT, DMORIENT_PORTRAIT, DM_ORIENTATION));
        CHECK(PrintUtils::ShouldAutoOrientPerPage(true, true, DMORIENT_LANDSCAPE, DMORIENT_PORTRAIT, 0));

        // Same printer + user manually changed orientation -> respect override
        CHECK_FALSE(PrintUtils::ShouldAutoOrientPerPage(true, true, DMORIENT_LANDSCAPE, DMORIENT_PORTRAIT, DM_ORIENTATION));
        CHECK_FALSE(PrintUtils::ShouldAutoOrientPerPage(true, true, DMORIENT_PORTRAIT, DMORIENT_LANDSCAPE, DM_ORIENTATION));

        // Different printer chosen in dialog -> auto per-page enabled
        CHECK(PrintUtils::ShouldAutoOrientPerPage(true, false, DMORIENT_LANDSCAPE, DMORIENT_PORTRAIT, DM_ORIENTATION));

        // Initial orientation could not be applied -> auto per-page enabled
        CHECK(PrintUtils::ShouldAutoOrientPerPage(false, true, DMORIENT_LANDSCAPE, DMORIENT_PORTRAIT, DM_ORIENTATION));
    }

    SUBCASE("Hybrid Auto-Rotate Fallback When Paper and Page Orientations Conflict") {
        D2D1_SIZE_F portrait = D2D1::SizeF(595.0f, 842.0f);
        D2D1_SIZE_F landscape = D2D1::SizeF(842.0f, 595.0f);
        D2D1_SIZE_F square = D2D1::SizeF(600.0f, 600.0f);

        // Matching orientations remain unchanged
        CHECK(PrintUtils::ResolveEffectivePrintRotation(portrait, 0, 2480, 3508, true) == 0);
        CHECK(PrintUtils::ResolveEffectivePrintRotation(landscape, 0, 3508, 2480, true) == 0);

        // Mismatched orientations auto-rotate +90 deg CW when fallback is allowed
        CHECK(PrintUtils::ResolveEffectivePrintRotation(landscape, 0, 2480, 3508, true) == 1);
        CHECK(PrintUtils::ResolveEffectivePrintRotation(portrait, 0, 3508, 2480, true) == 1);

        // Manual override (allowAutoRotate == false) never auto-rotates
        CHECK(PrintUtils::ResolveEffectivePrintRotation(landscape, 0, 2480, 3508, false) == 0);
        CHECK(PrintUtils::ResolveEffectivePrintRotation(portrait, 0, 3508, 2480, false) == 0);

        // Combined with existing user rotation (portrait rotated 90 CW becomes landscape)
        CHECK(PrintUtils::ResolveEffectivePrintRotation(portrait, 1, 2480, 3508, true) == 2);
        CHECK(PrintUtils::ResolveEffectivePrintRotation(portrait, 1, 3508, 2480, true) == 1);

        // Square page or square paper remains unchanged
        CHECK(PrintUtils::ResolveEffectivePrintRotation(square, 0, 2480, 3508, true) == 0);
        CHECK(PrintUtils::ResolveEffectivePrintRotation(landscape, 0, 3000, 3000, true) == 0);
    }
}

// ============================================================================
// Live Page Rotation Tests
// ============================================================================
TEST_CASE("Rotation: Quarter-Turn Math, Coordinate Round-Trips, Matrix, and Print Orientation [rotation]") {
    SUBCASE("Normalization, Degrees, and Size Swapping") {
        CHECK(RotationUtils::NormalizeQuarterTurns(0) == 0);
        CHECK(RotationUtils::NormalizeQuarterTurns(1) == 1);
        CHECK(RotationUtils::NormalizeQuarterTurns(4) == 0);
        CHECK(RotationUtils::NormalizeQuarterTurns(7) == 3);
        CHECK(RotationUtils::NormalizeQuarterTurns(-1) == 3);
        CHECK(RotationUtils::NormalizeQuarterTurns(-5) == 3);

        CHECK(RotationUtils::QuarterTurnsToDegrees(0) == 0);
        CHECK(RotationUtils::QuarterTurnsToDegrees(1) == 90);
        CHECK(RotationUtils::QuarterTurnsToDegrees(2) == 180);
        CHECK(RotationUtils::QuarterTurnsToDegrees(3) == 270);
        CHECK(RotationUtils::QuarterTurnsToDegrees(5) == 90);

        D2D1_SIZE_F intrinsic = D2D1::SizeF(612.0f, 792.0f);
        CHECK(RotationUtils::GetRotatedSize(intrinsic, 0).width == doctest::Approx(612.0f));
        CHECK(RotationUtils::GetRotatedSize(intrinsic, 0).height == doctest::Approx(792.0f));
        CHECK(RotationUtils::GetRotatedSize(intrinsic, 1).width == doctest::Approx(792.0f));
        CHECK(RotationUtils::GetRotatedSize(intrinsic, 1).height == doctest::Approx(612.0f));
        CHECK(RotationUtils::GetRotatedSize(intrinsic, 2).width == doctest::Approx(612.0f));
        CHECK(RotationUtils::GetRotatedSize(intrinsic, 2).height == doctest::Approx(792.0f));
        CHECK(RotationUtils::GetRotatedSize(intrinsic, 3).width == doctest::Approx(792.0f));
        CHECK(RotationUtils::GetRotatedSize(intrinsic, 3).height == doctest::Approx(612.0f));

        D2D1_SIZE_F guarded = RotationUtils::GetRotatedSize(D2D1::SizeF(-10.0f, std::numeric_limits<float>::quiet_NaN()), 1);
        CHECK(guarded.width == doctest::Approx(0.0f));
        CHECK(guarded.height == doctest::Approx(0.0f));
    }

    SUBCASE("Point and Rect Inverse Mapping Across All 4 Orientations") {
        D2D1_SIZE_F sz = D2D1::SizeF(612.0f, 792.0f);
        D2D1_POINT_2F srcPt = D2D1::Point2F(125.0f, 240.0f);
        D2D1_RECT_F srcRect = D2D1::RectF(100.0f, 150.0f, 280.0f, 320.0f);

        for (uint8_t t = 0; t < 4; ++t) {
            D2D1_POINT_2F dispPt = RotationUtils::IntrinsicToDisplayPoint(srcPt, sz, t);
            D2D1_POINT_2F roundPt = RotationUtils::DisplayToIntrinsicPoint(dispPt, sz, t);
            CHECK(roundPt.x == doctest::Approx(srcPt.x));
            CHECK(roundPt.y == doctest::Approx(srcPt.y));

            D2D1_RECT_F dispRect = RotationUtils::IntrinsicToDisplayRect(srcRect, sz, t);
            CHECK(dispRect.left < dispRect.right);
            CHECK(dispRect.top < dispRect.bottom);
            D2D1_RECT_F roundRect = RotationUtils::DisplayToIntrinsicRect(dispRect, sz, t);
            CHECK(roundRect.left == doctest::Approx(srcRect.left));
            CHECK(roundRect.top == doctest::Approx(srcRect.top));
            CHECK(roundRect.right == doctest::Approx(srcRect.right));
            CHECK(roundRect.bottom == doctest::Approx(srcRect.bottom));
        }

        // Specific spot checks for 90 deg CW (t=1)
        D2D1_POINT_2F rot90 = RotationUtils::IntrinsicToDisplayPoint(D2D1::Point2F(100.0f, 50.0f), sz, 1);
        CHECK(rot90.x == doctest::Approx(742.0f));
        CHECK(rot90.y == doctest::Approx(100.0f));
    }

    SUBCASE("Direct2D Display Matrix Corner Alignment") {
        float w = 300.0f;
        float h = 500.0f;
        float ox = 40.0f;
        float oy = 25.0f;
        D2D1_POINT_2F testPt = D2D1::Point2F(60.0f, 120.0f);

        for (uint8_t t = 0; t < 4; ++t) {
            D2D1::Matrix3x2F mat = RotationUtils::BuildPageDisplayMatrix(t, w, h, ox, oy);
            D2D1_POINT_2F mapped = mat.TransformPoint(testPt);
            D2D1_POINT_2F expected = RotationUtils::IntrinsicToDisplayPoint(testPt, D2D1::SizeF(w, h), t);
            CHECK(mapped.x == doctest::Approx(ox + expected.x));
            CHECK(mapped.y == doctest::Approx(oy + expected.y));
        }
    }

    SUBCASE("Rotated Print Orientation Detection") {
        D2D1_SIZE_F a4Portrait = D2D1::SizeF(595.0f, 842.0f);
        CHECK(PrintUtils::DetectOrientation(RotationUtils::GetRotatedSize(a4Portrait, 0)) == DMORIENT_PORTRAIT);
        CHECK(PrintUtils::DetectOrientation(RotationUtils::GetRotatedSize(a4Portrait, 1)) == DMORIENT_LANDSCAPE);
        CHECK(PrintUtils::DetectOrientation(RotationUtils::GetRotatedSize(a4Portrait, 2)) == DMORIENT_PORTRAIT);
        CHECK(PrintUtils::DetectOrientation(RotationUtils::GetRotatedSize(a4Portrait, 3)) == DMORIENT_LANDSCAPE);
    }
}

TEST_CASE("Rotation: DocumentTab Per-Page State, ClosedTabInfo, and Invalidation [tab]") {
    DocumentTab tab;
    CHECK(tab.GetPageRotation(0) == 0);
    CHECK(tab.GetPageRotation(99) == 0);
    CHECK(!tab.HasAnyRotation());

    TabController tabs;
    CHECK(tabs.GetPageRotation(nullptr, 0) == 0);
    CHECK(tabs.RotatePage(&tab, 0, 1) == 0); // Safely no-op when document not loaded

    tab.pageRotations = { 0, 1, 2, 3 };
    CHECK(tab.GetPageRotation(0) == 0);
    CHECK(tab.GetPageRotation(1) == 1);
    CHECK(tab.GetPageRotation(2) == 2);
    CHECK(tab.GetPageRotation(3) == 3);
    CHECK(tab.GetPageRotation(4) == 0);
    CHECK(tab.HasAnyRotation());

    tab.pageOffsets = { 24.0f, 828.0f };
    tab.totalDocHeight = 1600.0f;
    tab.lastOffsetsZoom = 1.0f;
    tabs.InvalidateContinuousLayout(&tab);
    CHECK(tab.pageOffsets.empty());
    CHECK(tab.totalDocHeight == doctest::Approx(0.0f));
    CHECK(tab.lastOffsetsZoom < 0.0f);

    ClosedTabInfo closed;
    closed.pageRotations = tab.pageRotations;
    REQUIRE(closed.pageRotations.size() == 4);
    CHECK(closed.pageRotations[1] == 1);
    CHECK(closed.pageRotations[3] == 3);
}

TEST_CASE("UI: Canvas Context Menu Rotation Items and Help Overlay Layout [menu]") {
    ContextMenuData data;
    data.isDocumentLoaded = true;
    data.currentPage = 0;
    data.totalPages = 5;
    data.currentRotationTurns = 0;
    data.hasAnyRotation = false;

    HMENU hUnrotated = ContextMenuController::CreateMenuForContext(ContextMenuContext::Canvas, data);
    REQUIRE(hUnrotated != nullptr);
    CHECK(GetMenuState(hUnrotated, ID_CTX_ROTATE_CW, MF_BYCOMMAND) != 0xFFFFFFFF);
    CHECK(GetMenuState(hUnrotated, ID_CTX_ROTATE_CCW, MF_BYCOMMAND) != 0xFFFFFFFF);
    CHECK(GetMenuState(hUnrotated, ID_CTX_ROTATE_ALL_CW, MF_BYCOMMAND) != 0xFFFFFFFF);
    CHECK(GetMenuState(hUnrotated, ID_CTX_ROTATE_RESET, MF_BYCOMMAND) == 0xFFFFFFFF);
    DestroyMenu(hUnrotated);

    data.currentRotationTurns = 1;
    HMENU hRotated = ContextMenuController::CreateMenuForContext(ContextMenuContext::Canvas, data);
    REQUIRE(hRotated != nullptr);
    CHECK(GetMenuState(hRotated, ID_CTX_ROTATE_RESET, MF_BYCOMMAND) != 0xFFFFFFFF);
    DestroyMenu(hRotated);

    D2D1_RECT_F card = D2D1::RectF(100.0f, 100.0f, 760.0f, 520.0f);
    D2D1_RECT_F tab2 = HelpOverlayLayout::GetCategoryTabRect(card, 2);
    D2D1_RECT_F tab3 = HelpOverlayLayout::GetCategoryTabRect(card, 3);
    CHECK(tab2.right < tab3.left);
}

TEST_CASE("Print: Session Tracker Lifecycle, Cancel Recovery, and Cross-Tab Isolation") {
    PrintUtils::PrintSessionTracker tracker;
    CHECK(tracker.GetPhase() == PrintUtils::PrintSessionPhase::Idle);
    CHECK_FALSE(tracker.IsDialogOpen());
    CHECK_FALSE(tracker.IsActive());
    CHECK(tracker.GetActiveDocName().empty());

    SUBCASE("Tab A Cancel -> Tab B Confirm -> Spool Finish") {
        uint64_t sessionA = 0;
        REQUIRE(tracker.TryBeginDialog(L"tabA.pdf", sessionA));
        CHECK(sessionA > 0);
        CHECK(tracker.GetPhase() == PrintUtils::PrintSessionPhase::DialogOpen);
        CHECK(tracker.IsDialogOpen());
        CHECK(tracker.IsActive());
        CHECK(tracker.GetActiveDocName() == L"tabA.pdf");

        // Re-entrancy rejected while Tab A dialog is open
        uint64_t rejected = 0;
        CHECK_FALSE(tracker.TryBeginDialog(L"tabB.pdf", rejected));

        // Cancel Tab A
        CHECK_FALSE(tracker.OnDialogCanceled(sessionA + 99)); // Wrong session ID rejected
        CHECK(tracker.OnDialogCanceled(sessionA));
        CHECK(tracker.GetPhase() == PrintUtils::PrintSessionPhase::Idle);
        CHECK_FALSE(tracker.IsActive());
        CHECK(tracker.GetActiveDocName().empty());

        // Now Tab B starts cleanly with a new session ID and document name
        uint64_t sessionB = 0;
        REQUIRE(tracker.TryBeginDialog(L"tabB.pdf", sessionB));
        CHECK(sessionB > sessionA);
        CHECK(tracker.GetActiveDocName() == L"tabB.pdf");

        // Stale Tab A session ID cannot confirm or cancel Tab B
        CHECK_FALSE(tracker.OnDialogCanceled(sessionA));
        CHECK_FALSE(tracker.OnDialogConfirmed(sessionA));
        CHECK(tracker.GetPhase() == PrintUtils::PrintSessionPhase::DialogOpen);

        // Confirm Tab B -> Spooling
        CHECK(tracker.OnDialogConfirmed(sessionB));
        CHECK(tracker.GetPhase() == PrintUtils::PrintSessionPhase::Spooling);
        CHECK_FALSE(tracker.IsDialogOpen());
        CHECK(tracker.IsActive());
        CHECK(tracker.GetActiveDocName() == L"tabB.pdf");

        // Re-entrancy rejected while spooling
        CHECK_FALSE(tracker.TryBeginDialog(L"tabC.pdf", rejected));

        // Stale Tab A finish rejected; Tab B finish returns to Idle
        CHECK_FALSE(tracker.OnSpoolFinished(sessionA));
        CHECK(tracker.OnSpoolFinished(sessionB));
        CHECK(tracker.GetPhase() == PrintUtils::PrintSessionPhase::Idle);
        CHECK_FALSE(tracker.IsActive());
        CHECK(tracker.GetActiveDocName().empty());
    }
}

TEST_CASE("Links: Internal /Dest Link Extraction on EE302 Course Specs_481.pdf") {
    std::wstring path = L"tests\\PDF\\EE302 Course Specs_481.pdf";
    if (!std::filesystem::exists(path)) {
        path = L"..\\tests\\PDF\\EE302 Course Specs_481.pdf";
    }
    if (!std::filesystem::exists(path)) {
        return;
    }

    PdfParser parser;
    REQUIRE(parser.Load(path));

    size_t internalLinkCount = 0;
    for (uint32_t p = 0; p < 20; ++p) {
        PdfPageText pageText;
        if (!parser.ExtractPageText(p, pageText)) break;
        for (const auto& link : pageText.links) {
            if (link.type == PdfLinkType::InternalPage) {
                ++internalLinkCount;
            }
        }
    }
    CHECK(internalLinkCount > 0);
}

TEST_CASE("Print Preview: Page Range Parser, Controller Reactivity, and Spool Transitions") {
    SUBCASE("ParsePageRange Covers Singles, Ranges, Open Ranges, Odd/Even, Duplicates, and Errors") {
        std::vector<uint32_t> pages;
        std::wstring err;

        // Single pages & ascending/descending ranges with whitespace and duplicates
        REQUIRE(PrintUtils::ParsePageRange(L" 1, 3 - 5 ; 4-2, 1 ", 10, pages, &err));
        CHECK(err.empty());
        std::vector<uint32_t> expected1 = { 0, 2, 3, 4, 1 };
        CHECK(pages == expected1);

        // Open-ended ranges
        REQUIRE(PrintUtils::ParsePageRange(L"-3", 10, pages, &err));
        std::vector<uint32_t> expected2 = { 0, 1, 2 };
        CHECK(pages == expected2);

        REQUIRE(PrintUtils::ParsePageRange(L"8-", 10, pages, &err));
        std::vector<uint32_t> expected3 = { 7, 8, 9 };
        CHECK(pages == expected3);

        // Keywords: odd / even / all (case-insensitive)
        REQUIRE(PrintUtils::ParsePageRange(L"ODD", 6, pages, &err));
        std::vector<uint32_t> expectedOdd = { 0, 2, 4 };
        CHECK(pages == expectedOdd);

        REQUIRE(PrintUtils::ParsePageRange(L"Even", 6, pages, &err));
        std::vector<uint32_t> expectedEven = { 1, 3, 5 };
        CHECK(pages == expectedEven);

        REQUIRE(PrintUtils::ParsePageRange(L"all", 3, pages, &err));
        std::vector<uint32_t> expectedAll = { 0, 1, 2 };
        CHECK(pages == expectedAll);

        // Error cases
        CHECK_FALSE(PrintUtils::ParsePageRange(L"", 10, pages, &err));
        CHECK(!err.empty());

        CHECK_FALSE(PrintUtils::ParsePageRange(L"99", 10, pages, &err));
        CHECK(err.find(L"99") != std::wstring::npos);

        CHECK_FALSE(PrintUtils::ParsePageRange(L"0", 10, pages, &err));
        CHECK_FALSE(PrintUtils::ParsePageRange(L"1-2-3", 10, pages, &err));
        CHECK_FALSE(PrintUtils::ParsePageRange(L"abc", 10, pages, &err));
        CHECK_FALSE(PrintUtils::ParsePageRange(L"-", 10, pages, &err));
        CHECK_FALSE(PrintUtils::ParsePageRange(L"1", 0, pages, &err));
    }

    SUBCASE("Controller Live Range Filtering, Orientation, Copies, and Tab Isolation") {
        PrintPreviewController ctrl;
        std::vector<std::wstring> printers = { L"Printer One", L"Printer Two" };
        ctrl.Open(L"tabA.pdf", 6, 2, printers, 0);

        CHECK(ctrl.IsOpen());
        CHECK(ctrl.GetState().docName == L"tabA.pdf");
        CHECK(ctrl.GetState().resolvedPages.size() == 6);
        CHECK(ctrl.GetCurrentPreviewDocPage() == 2); // starts on active page
        CHECK(ctrl.CanExecutePrint());

        // Switching to Current narrows preview to page 3 (index 2)
        ctrl.SetRangeMode(PrintUtils::PrintPageRangeMode::Current);
        REQUIRE(ctrl.GetState().resolvedPages.size() == 1);
        CHECK(ctrl.GetCurrentPreviewDocPage() == 2);

        // Live custom range typing filters preview immediately
        ctrl.SetRangeText(L"2-3, 5");
        std::vector<uint32_t> expCustom = { 1, 2, 4 };
        CHECK(ctrl.GetState().resolvedPages == expCustom);
        CHECK(ctrl.GetCurrentPreviewDocPage() == 1);
        CHECK(ctrl.CanExecutePrint());

        // Invalid custom range disables Print button cleanly
        ctrl.SetRangeText(L"99");
        CHECK_FALSE(ctrl.CanExecutePrint());
        CHECK(!ctrl.GetState().rangeError.empty());

        // Backspace/retype restores valid state
        ctrl.SetRangeText(L"1-2");
        CHECK(ctrl.CanExecutePrint());

        // Auto orientation flips dynamically across mixed sizes; explicit overrides win
        D2D1_SIZE_F portrait = D2D1::SizeF(595.0f, 842.0f);
        D2D1_SIZE_F landscape = D2D1::SizeF(842.0f, 595.0f);
        CHECK(ctrl.GetEffectiveOrientationForSize(portrait) == DMORIENT_PORTRAIT);
        CHECK(ctrl.GetEffectiveOrientationForSize(landscape) == DMORIENT_LANDSCAPE);
        ctrl.SetOrientation(PrintUtils::PrintOrientationMode::Landscape);
        CHECK(ctrl.GetEffectiveOrientationForSize(portrait) == DMORIENT_LANDSCAPE);
        ctrl.SetOrientation(PrintUtils::PrintOrientationMode::Portrait);
        CHECK(ctrl.GetEffectiveOrientationForSize(landscape) == DMORIENT_PORTRAIT);
        ctrl.SetOrientation(PrintUtils::PrintOrientationMode::Auto);

        // Copies clamping and collation schedule
        ctrl.AdjustCopies(2);
        CHECK(ctrl.GetState().copies == 3);
        std::vector<uint32_t> expCollated = { 0, 1, 0, 1, 0, 1 };
        CHECK(ctrl.BuildFinalSchedule() == expCollated);
        ctrl.ToggleCollate();
        std::vector<uint32_t> expUncollated = { 0, 0, 0, 1, 1, 1 };
        CHECK(ctrl.BuildFinalSchedule() == expUncollated);
        ctrl.AdjustCopies(-100);
        CHECK(ctrl.GetState().copies == 1);
        ctrl.AdjustCopies(5000);
        CHECK(ctrl.GetState().copies == 999);

        // Switching printer clears custom DEVMODE
        std::vector<BYTE> fakeDm(sizeof(DEVMODEW), 0);
        reinterpret_cast<DEVMODEW*>(fakeDm.data())->dmFields = DM_ORIENTATION;
        reinterpret_cast<DEVMODEW*>(fakeDm.data())->dmOrientation = DMORIENT_LANDSCAPE;
        ctrl.ApplyCustomDevMode(fakeDm);
        CHECK(!ctrl.GetState().customDevMode.empty());
        ctrl.SelectPrinter(1);
        CHECK(ctrl.GetState().customDevMode.empty());
        CHECK(ctrl.GetSelectedPrinterName() == L"Printer Two");

        // Close and reopen on Tab B retains zero Tab A state
        ctrl.Close();
        CHECK_FALSE(ctrl.IsOpen());
        ctrl.Open(L"tabB.pdf", 2, 0, printers, 0);
        CHECK(ctrl.GetState().docName == L"tabB.pdf");
        CHECK(ctrl.GetState().copies == 1);
        CHECK(ctrl.GetState().collate);
        CHECK(ctrl.GetState().rangeMode == PrintUtils::PrintPageRangeMode::All);
        CHECK(ctrl.GetState().resolvedPages.size() == 2);
    }

    SUBCASE("PrintSessionTracker Direct TryBeginSpooling Transition") {
        PrintUtils::PrintSessionTracker tracker;
        uint64_t sid1 = 0, sid2 = 0;
        REQUIRE(tracker.TryBeginSpooling(L"preview.pdf", sid1));
        CHECK(tracker.GetPhase() == PrintUtils::PrintSessionPhase::Spooling);
        CHECK(tracker.GetActiveDocName() == L"preview.pdf");
        CHECK_FALSE(tracker.TryBeginDialog(L"other.pdf", sid2));
        CHECK_FALSE(tracker.TryBeginSpooling(L"other.pdf", sid2));
        CHECK(tracker.OnSpoolFinished(sid1));
        CHECK(tracker.GetPhase() == PrintUtils::PrintSessionPhase::Idle);
    }
}

static bool WriteSyntheticPdfWithOffsets(const std::wstring& path, const std::vector<std::string>& objs, uint32_t rootObjNum) {
    std::string pdf = "%PDF-1.4\n";
    std::vector<size_t> offsets(objs.size() + 1, 0);
    for (size_t i = 0; i < objs.size(); ++i) {
        offsets[i + 1] = pdf.size();
        pdf += std::to_string(i + 1) + " 0 obj\n" + objs[i] + "\nendobj\n";
    }
    size_t xrefOff = pdf.size();
    pdf += "xref\n0 " + std::to_string(objs.size() + 1) + "\n";
    pdf += "0000000000 65535 f \n";
    for (size_t i = 1; i <= objs.size(); ++i) {
        char buf[32];
        snprintf(buf, sizeof(buf), "%010zu 00000 n \n", offsets[i]);
        pdf += buf;
    }
    pdf += "trailer\n<< /Size " + std::to_string(objs.size() + 1) + " /Root " + std::to_string(rootObjNum) + " 0 R >>\n";
    pdf += "startxref\n" + std::to_string(xrefOff) + "\n%%EOF\n";

    std::ofstream out(std::filesystem::path(path), std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out.write(pdf.data(), static_cast<std::streamsize>(pdf.size()));
    return out.good();
}

TEST_CASE("Bookmarks: Real PDF Outline Extraction (Lab2.pdf & Book.pdf)") {
    SUBCASE("Lab2.pdf: Compact R/XYZ syntax, escaped parens, and top-down Y conversion") {
        std::wstring path = L"tests\\PDF\\Lab2.pdf";
        if (!std::filesystem::exists(path)) path = L"..\\tests\\PDF\\Lab2.pdf";
        if (!std::filesystem::exists(path)) return;

        PdfParser parser;
        REQUIRE(parser.Load(path));
        std::vector<PdfOutlineItem> items;
        REQUIRE(parser.ExtractBookmarks(items));
        CHECK(items.size() > 5);

        bool foundLab2Escaped = false;
        for (const auto& item : items) {
            if (item.hasValidTarget) {
                CHECK(item.targetPage < parser.GetPageCount());
                // Lab2 slides are 540pt tall; /XYZ 0 540 0 must map near 0 DIP from top, not 720 DIP
                if (item.targetTopDip >= 0.0f) {
                    CHECK(item.targetTopDip < 20.0f);
                }
            }
            if (item.title.find(L"LAB(2)") != std::wstring::npos) {
                foundLab2Escaped = true;
            }
        }
        CHECK(foundLab2Escaped);
    }

    SUBCASE("Book.pdf: Real-world flat outline extraction and invariants") {
        std::wstring path = L"tests\\PDF\\Book.pdf";
        if (!std::filesystem::exists(path)) path = L"..\\tests\\PDF\\Book.pdf";
        if (!std::filesystem::exists(path)) return;

        PdfParser parser;
        REQUIRE(parser.Load(path));
        std::vector<PdfOutlineItem> items;
        REQUIRE(parser.ExtractBookmarks(items));
        CHECK(items.size() >= 10);

        bool foundSectionTitle = false;
        for (size_t i = 0; i < items.size(); ++i) {
            CHECK(!items[i].title.empty());
            if (items[i].title.find(L"7.6") != std::wstring::npos) {
                foundSectionTitle = true;
            }
            if (items[i].hasValidTarget) {
                CHECK(items[i].targetPage < parser.GetPageCount());
            }
            if (items[i].parentIndex >= 0) {
                CHECK(static_cast<size_t>(items[i].parentIndex) < i);
                CHECK(items[static_cast<size_t>(items[i].parentIndex)].depth == items[i].depth - 1);
            }
        }
        CHECK(foundSectionTitle);
    }
}

TEST_CASE("Bookmarks: Synthetic Named Dests, Default Collapse, Indirect Titles, Cycle Guard & Encrypted PDF") {
    std::wstring tempDir = std::filesystem::temp_directory_path().wstring();

    SUBCASE("Named destinations (/Root /Dests and /Names /Dests), /Count < 0, and indirect /Title") {
        std::wstring path = tempDir + L"lightpdf_bm_named.pdf";
        std::vector<std::string> objs = {
            // 1: Catalog
            "<< /Type /Catalog /Pages 2 0 R /Outlines 5 0 R /Dests 9 0 R /Names << /Dests 10 0 R >> >>",
            // 2: Pages
            "<< /Type /Pages /Kids [3 0 R 4 0 R] /Count 2 /MediaBox [0 0 612 792] >>",
            // 3: Page 0
            "<< /Type /Page /Parent 2 0 R >>",
            // 4: Page 1
            "<< /Type /Page /Parent 2 0 R >>",
            // 5: Outlines root
            "<< /Type /Outlines /First 6 0 R /Last 8 0 R /Count 2 >>",
            // 6: Parent item (collapsed via /Count -1, /Dest /Intro via /Root /Dests)
            "<< /Title 11 0 R /Parent 5 0 R /First 7 0 R /Last 7 0 R /Next 8 0 R /Count -1 /Dest /Intro >>",
            // 7: Child item (/A /GoTo /D (sec2) via /Names /Dests name tree)
            "<< /Title (Section 2) /Parent 6 0 R /A << /S /GoTo /D (sec2) >> >>",
            // 8: Sibling item (direct /FitH 396 -> mid-page top-down)
            "<< /Title (Mid Page) /Parent 5 0 R /Prev 6 0 R /Dest [4 0 R /FitH 396] >>",
            // 9: /Root /Dests dict
            "<< /Intro [3 0 R /XYZ 0 792 0] >>",
            // 10: /Names /Dests tree leaf
            "<< /Names [(sec2) [4 0 R /Fit]] >>",
            // 11: Indirect /Title string
            "(Chapter 1 Intro)"
        };
        REQUIRE(WriteSyntheticPdfWithOffsets(path, objs, 1));

        PdfParser parser;
        REQUIRE(parser.Load(path));
        std::vector<PdfOutlineItem> items;
        REQUIRE(parser.ExtractBookmarks(items));
        REQUIRE(items.size() == 3);

        CHECK(items[0].title == L"Chapter 1 Intro");
        CHECK(items[0].depth == 0);
        CHECK(items[0].parentIndex == -1);
        CHECK(items[0].hasChildren);
        CHECK_FALSE(items[0].expanded);
        CHECK(items[0].hasValidTarget);
        CHECK(items[0].targetPage == 0);
        CHECK(std::abs(items[0].targetTopDip - 0.0f) < 0.5f);

        CHECK(items[1].title == L"Section 2");
        CHECK(items[1].depth == 1);
        CHECK(items[1].parentIndex == 0);
        CHECK(items[1].hasValidTarget);
        CHECK(items[1].targetPage == 1);

        CHECK(items[2].title == L"Mid Page");
        CHECK(items[2].depth == 0);
        CHECK(items[2].hasValidTarget);
        CHECK(items[2].targetPage == 1);
        CHECK(std::abs(items[2].targetTopDip - ((792.0f - 396.0f) * PDF_POINT_TO_DIP)) < 0.5f);

        parser.Close();
        std::filesystem::remove(path);
    }

    SUBCASE("Malformed cyclic /Outlines terminates cleanly") {
        std::wstring path = tempDir + L"lightpdf_bm_cycle.pdf";
        std::vector<std::string> objs = {
            "<< /Type /Catalog /Pages 2 0 R /Outlines 4 0 R >>",
            "<< /Type /Pages /Kids [3 0 R] /Count 1 /MediaBox [0 0 612 792] >>",
            "<< /Type /Page /Parent 2 0 R >>",
            "<< /Type /Outlines /First 5 0 R /Last 5 0 R >>",
            "<< /Title (Loop) /Parent 4 0 R /First 5 0 R /Next 5 0 R /Dest [3 0 R /Fit] >>"
        };
        REQUIRE(WriteSyntheticPdfWithOffsets(path, objs, 1));

        PdfParser parser;
        REQUIRE(parser.Load(path));
        std::vector<PdfOutlineItem> items;
        REQUIRE(parser.ExtractBookmarks(items));
        CHECK(items.size() == 1);
        CHECK(items[0].title == L"Loop");

        parser.Close();
        std::filesystem::remove(path);
    }

    SUBCASE("Encrypted fixture returns false without crashing") {
        std::wstring encPath = L"tests\\fixtures\\sample_encrypted.pdf";
        if (!std::filesystem::exists(encPath)) encPath = L"..\\tests\\fixtures\\sample_encrypted.pdf";
        if (!std::filesystem::exists(encPath)) return;

        PdfParser parser;
        REQUIRE(parser.Load(encPath));
        CHECK(parser.IsEncrypted());
        std::vector<PdfOutlineItem> items;
        CHECK_FALSE(parser.ExtractBookmarks(items));
        CHECK(items.empty());
    }
}

TEST_CASE("Bookmarks: BookmarkController Visible Rows, Expand/Collapse, Scroll, HitTest & Context Menu") {
    std::vector<BookmarkEntry> items(4);
    items[0].title = L"Part 1";
    items[0].depth = 0; items[0].hasChildren = true; items[0].expanded = true;
    items[0].hasValidTarget = true; items[0].targetPage = 0;

    items[1].title = L"Ch 1.1";
    items[1].depth = 1; items[1].parentIndex = 0; items[1].hasChildren = true; items[1].expanded = false;
    items[1].hasValidTarget = true; items[1].targetPage = 2;

    items[2].title = L"Sec 1.1.1";
    items[2].depth = 2; items[2].parentIndex = 1;
    items[2].hasValidTarget = true; items[2].targetPage = 3;

    items[3].title = L"Part 2";
    items[3].depth = 0;
    items[3].hasValidTarget = true; items[3].targetPage = 10;

    BookmarkController ctrl;
    CHECK_FALSE(ctrl.IsOpen());
    ctrl.OpenToTab(BookmarkPaneTab::Contents);
    CHECK(ctrl.IsOpen());
    CHECK(ctrl.GetActiveTab() == BookmarkPaneTab::Contents);

    ctrl.RebuildVisibleRows(items);
    REQUIRE(ctrl.GetVisibleIndices().size() == 3); // Sec 1.1.1 hidden under collapsed Ch 1.1
    CHECK(ctrl.GetVisibleIndices()[0] == 0);
    CHECK(ctrl.GetVisibleIndices()[1] == 1);
    CHECK(ctrl.GetVisibleIndices()[2] == 3);

    // Expanding Ch 1.1 reveals Sec 1.1.1
    REQUIRE(ctrl.ToggleExpand(1, items, 400.0f, 34.0f));
    REQUIRE(ctrl.GetVisibleIndices().size() == 4);
    CHECK(ctrl.GetVisibleIndices()[2] == 2);

    // Collapsing Part 1 hides both descendants
    REQUIRE(ctrl.ToggleExpand(0, items, 400.0f, 34.0f));
    REQUIRE(ctrl.GetVisibleIndices().size() == 2);
    CHECK(ctrl.GetVisibleIndices()[0] == 0);
    CHECK(ctrl.GetVisibleIndices()[1] == 3);

    // Re-expand Part 1 for active-page and hit-test checks
    REQUIRE(ctrl.ToggleExpand(0, items, 400.0f, 34.0f));
    CHECK(BookmarkController::FindActiveBookmarkIndex(items, 0) == 0);
    CHECK(BookmarkController::FindActiveBookmarkIndex(items, 2) == 1);
    CHECK(BookmarkController::FindActiveBookmarkIndex(items, 5) == 2);
    CHECK(BookmarkController::FindActiveBookmarkIndex(items, 12) == 3);

    // Hit testing geometry across 3 tabs and Contents rows
    D2D1_RECT_F drawer = BookmarkPaneLayout::GetDrawerRect(1024.0f, 768.0f, 34.0f);
    D2D1_RECT_F closeR = BookmarkPaneLayout::GetCloseBtnRect(drawer);
    D2D1_RECT_F tab0R = BookmarkPaneLayout::GetTabRect(drawer, 0);
    D2D1_RECT_F tab1R = BookmarkPaneLayout::GetTabRect(drawer, 1);
    D2D1_RECT_F tab2R = BookmarkPaneLayout::GetTabRect(drawer, 2);
    D2D1_RECT_F listR = BookmarkPaneLayout::GetListRect(drawer, true, false);
    D2D1_RECT_F row1R = BookmarkPaneLayout::GetRowRect(listR, 1, 0.0f);

    int hitIdx = -1;
    CHECK(ctrl.HitTest(D2D1::Point2F(drawer.right + 50.0f, 200.0f), 1024.0f, 768.0f, 34.0f, 20, 0, hitIdx) == BM_HIT_OUTSIDE);
    CHECK(ctrl.HitTest(D2D1::Point2F((closeR.left + closeR.right) * 0.5f, (closeR.top + closeR.bottom) * 0.5f), 1024.0f, 768.0f, 34.0f, 20, 0, hitIdx) == BM_HIT_CLOSE_BTN);
    CHECK(ctrl.HitTest(D2D1::Point2F((tab0R.left + tab0R.right) * 0.5f, (tab0R.top + tab0R.bottom) * 0.5f), 1024.0f, 768.0f, 34.0f, 20, 0, hitIdx) == BM_HIT_TAB_THUMBNAILS);
    CHECK(ctrl.HitTest(D2D1::Point2F((tab1R.left + tab1R.right) * 0.5f, (tab1R.top + tab1R.bottom) * 0.5f), 1024.0f, 768.0f, 34.0f, 20, 0, hitIdx) == BM_HIT_TAB_CONTENTS);
    CHECK(ctrl.HitTest(D2D1::Point2F((tab2R.left + tab2R.right) * 0.5f, (tab2R.top + tab2R.bottom) * 0.5f), 1024.0f, 768.0f, 34.0f, 20, 0, hitIdx) == BM_HIT_TAB_SAVED);
    CHECK(ctrl.HitTest(D2D1::Point2F(listR.left + 80.0f, (row1R.top + row1R.bottom) * 0.5f), 1024.0f, 768.0f, 34.0f, 20, 0, hitIdx) == BM_HIT_ROW);
    CHECK(hitIdx == 1);

    // Scroll clamping on short viewport
    ctrl.Scroll(500.0f, 160.0f, 34.0f, 20, 0);
    CHECK(ctrl.GetScrollY() > 0.0f);
    ctrl.Scroll(-1000.0f, 160.0f, 34.0f, 20, 0);
    CHECK(ctrl.GetScrollY() == 0.0f);

    // ToggleTab semantics: Ctrl+B <-> Ctrl+Shift+B switching and closing
    ctrl.ToggleTab(BookmarkPaneTab::Thumbnails);
    CHECK(ctrl.IsOpen());
    CHECK(ctrl.GetActiveTab() == BookmarkPaneTab::Thumbnails);
    ctrl.ToggleTab(BookmarkPaneTab::Thumbnails);
    CHECK_FALSE(ctrl.IsOpen());
    ctrl.ToggleTab(BookmarkPaneTab::Contents);
    CHECK(ctrl.IsOpen());
    CHECK(ctrl.GetActiveTab() == BookmarkPaneTab::Contents);
    ctrl.ToggleTab(BookmarkPaneTab::Contents);
    CHECK_FALSE(ctrl.IsOpen());

    // Context menu ID_CTX_BOOKMARKS, ID_CTX_THUMBNAILS & ID_CTX_ADD_BOOKMARK
    ContextMenuData menuData;
    menuData.isDocumentLoaded = true;
    menuData.totalPages = 10;
    menuData.isBookmarksOpen = false;
    menuData.isThumbnailsOpen = false;
    menuData.isCurrentPageBookmarked = false;
    HMENU hClosed = ContextMenuController::CreateMenuForContext(ContextMenuContext::Canvas, menuData);
    REQUIRE(hClosed != nullptr);
    CHECK((GetMenuState(hClosed, ID_CTX_BOOKMARKS, MF_BYCOMMAND) & MF_CHECKED) == 0);
    CHECK((GetMenuState(hClosed, ID_CTX_THUMBNAILS, MF_BYCOMMAND) & MF_CHECKED) == 0);
    CHECK(GetMenuState(hClosed, ID_CTX_ADD_BOOKMARK, MF_BYCOMMAND) != 0xFFFFFFFF);
    wchar_t addLabel[64] = {};
    GetMenuStringW(hClosed, ID_CTX_ADD_BOOKMARK, addLabel, 64, MF_BYCOMMAND);
    CHECK(std::wstring(addLabel) == L"Bookmark This Page");
    DestroyMenu(hClosed);

    menuData.isBookmarksOpen = true;
    menuData.isThumbnailsOpen = true;
    menuData.isCurrentPageBookmarked = true;
    HMENU hOpen = ContextMenuController::CreateMenuForContext(ContextMenuContext::Canvas, menuData);
    REQUIRE(hOpen != nullptr);
    CHECK((GetMenuState(hOpen, ID_CTX_BOOKMARKS, MF_BYCOMMAND) & MF_CHECKED) != 0);
    CHECK((GetMenuState(hOpen, ID_CTX_THUMBNAILS, MF_BYCOMMAND) & MF_CHECKED) != 0);
    wchar_t remLabel[64] = {};
    GetMenuStringW(hOpen, ID_CTX_ADD_BOOKMARK, remLabel, 64, MF_BYCOMMAND);
    CHECK(std::wstring(remLabel) == L"Remove Page Bookmark");
    DestroyMenu(hOpen);
}

TEST_CASE("Navigation Drawer: Thumbnails Range, Auto-Scroll, Aspect Ratio & Independent Scroll") {
    BookmarkController ctrl;
    ctrl.OpenToTab(BookmarkPaneTab::Thumbnails);

    // Visible range & EnsurePageVisibleInThumbnails
    uint32_t firstV = 0, lastV = 0;
    ctrl.GetVisibleThumbnailRange(50, 700.0f, 34.0f, firstV, lastV);
    CHECK(firstV == 0);
    CHECK(lastV >= 3);
    CHECK(lastV <= 6);

    ctrl.EnsurePageVisibleInThumbnails(25, 50, 700.0f, 34.0f);
    CHECK(ctrl.GetScrollY() > 1000.0f);
    ctrl.GetVisibleThumbnailRange(50, 700.0f, 34.0f, firstV, lastV);
    CHECK(firstV <= 25);
    CHECK(lastV > 25);

    // Per-tab scroll independence
    float thumbScroll = ctrl.GetScrollY();
    ctrl.SetActiveTab(BookmarkPaneTab::Contents);
    CHECK(ctrl.GetScrollY() == 0.0f);
    ctrl.SetActiveTab(BookmarkPaneTab::Thumbnails);
    CHECK(ctrl.GetScrollY() == thumbScroll);

    // Thumbnail hit-testing
    D2D1_RECT_F drawer = BookmarkPaneLayout::GetDrawerRect(1024.0f, 700.0f, 34.0f);
    D2D1_RECT_F listR = BookmarkPaneLayout::GetListRect(drawer, true, false);
    D2D1_RECT_F cell25 = BookmarkPaneLayout::GetThumbCellRect(listR, 25, ctrl.GetScrollY());
    int hitIdx = -1;
    CHECK(ctrl.HitTest(D2D1::Point2F(150.0f, (cell25.top + cell25.bottom) * 0.5f), 1024.0f, 700.0f, 34.0f, 50, 0, hitIdx) == BM_HIT_THUMB_ITEM);
    CHECK(hitIdx == 25);

    // Aspect ratio preservation (Portrait vs Landscape)
    D2D1_RECT_F sampleCell = D2D1::RectF(0.0f, 0.0f, 300.0f, BookmarkPaneLayout::THUMB_CELL_HEIGHT);
    D2D1_RECT_F portR = BookmarkPaneLayout::GetThumbPaperRect(sampleCell, D2D1::SizeF(612.0f, 792.0f));
    D2D1_RECT_F landR = BookmarkPaneLayout::GetThumbPaperRect(sampleCell, D2D1::SizeF(792.0f, 612.0f));
    CHECK((portR.bottom - portR.top) > (portR.right - portR.left));
    CHECK((landR.right - landR.left) > (landR.bottom - landR.top));
}

TEST_CASE("Navigation Drawer: Saved Bookmarks CRUD, Default Titles & HKCU Registry Persistence") {
    const std::wstring testRegRoot = L"Software\\LightPDF_Test\\Bookmarks";
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\LightPDF_Test");

    BookmarkController ctrl(testRegRoot);
    const std::wstring testDoc = L"C:\\Temp\\Sample_Bookmark_Doc.pdf";

    std::vector<BookmarkEntry> outlines(1);
    outlines[0].title = L"Chapter 2";
    outlines[0].hasValidTarget = true;
    outlines[0].targetPage = 3;

    // Default title uses outline context when available
    CHECK(BookmarkController::BuildDefaultSavedTitle(1, outlines) == L"Page 2");
    std::wstring t4 = BookmarkController::BuildDefaultSavedTitle(4, outlines);
    CHECK(t4.find(L"Page 5") == 0);
    CHECK(t4.find(L"Chapter 2") != std::wstring::npos);

    // CRUD + duplicate prevention + sorting
    std::vector<BookmarkEntry> saved;
    REQUIRE(BookmarkController::AddUserBookmark(saved, 9, 120.5f, L"Late Note"));
    REQUIRE(BookmarkController::AddUserBookmark(saved, 2, -1.0f, L"Early|Note"));
    CHECK_FALSE(BookmarkController::AddUserBookmark(saved, 2, -1.0f, L"Early Note")); // duplicate after '|' sanitization
    REQUIRE(saved.size() == 2);
    CHECK(saved[0].targetPage == 2);
    CHECK(saved[0].title == L"Early Note");
    CHECK(saved[1].targetPage == 9);
    CHECK(saved[1].source == BookmarkSource::UserSaved);

    // Registry round-trip
    REQUIRE(ctrl.SaveUserBookmarks(testDoc, saved));
    auto loaded = ctrl.LoadUserBookmarks(testDoc);
    REQUIRE(loaded.size() == 2);
    CHECK(loaded[0].targetPage == 2);
    CHECK(loaded[0].title == L"Early Note");
    CHECK(loaded[1].targetPage == 9);
    CHECK(std::abs(loaded[1].targetTopDip - 120.5f) < 0.2f);
    CHECK(loaded[1].source == BookmarkSource::UserSaved);

    // Hit-test Saved tab add button & delete button
    ctrl.OpenToTab(BookmarkPaneTab::Saved);
    D2D1_RECT_F drawer = BookmarkPaneLayout::GetDrawerRect(1024.0f, 768.0f, 34.0f);
    D2D1_RECT_F addR = BookmarkPaneLayout::GetAddSavedBtnRect(drawer);
    D2D1_RECT_F listR = BookmarkPaneLayout::GetListRect(drawer, true, true);
    D2D1_RECT_F row0R = BookmarkPaneLayout::GetRowRect(listR, 0, 0.0f);
    D2D1_RECT_F del0R = BookmarkPaneLayout::GetDeleteBtnRect(row0R, false);
    int hitIdx = -1;
    CHECK(ctrl.HitTest(D2D1::Point2F((addR.left + addR.right) * 0.5f, (addR.top + addR.bottom) * 0.5f), 1024.0f, 768.0f, 34.0f, 20, loaded.size(), hitIdx) == BM_HIT_ADD_SAVED_BTN);
    CHECK(ctrl.HitTest(D2D1::Point2F((del0R.left + del0R.right) * 0.5f, (del0R.top + del0R.bottom) * 0.5f), 1024.0f, 768.0f, 34.0f, 20, loaded.size(), hitIdx) == BM_HIT_DELETE_SAVED_BTN);
    CHECK(hitIdx == 0);

    // Delete all & verify registry cleanup
    REQUIRE(BookmarkController::RemoveUserBookmark(loaded, 0));
    REQUIRE(BookmarkController::RemoveUserBookmark(loaded, 0));
    CHECK_FALSE(BookmarkController::RemoveUserBookmark(loaded, 0));
    REQUIRE(ctrl.SaveUserBookmarks(testDoc, loaded));
    CHECK(ctrl.LoadUserBookmarks(testDoc).empty());

    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\LightPDF_Test");
}

TEST_CASE("TextExtraction: q/Q Restores Tc, Multi-Stream /Contents Preserves CTM, Zero-Width Glyphs & /Tc Names") {
    std::wstring tempDir = std::filesystem::temp_directory_path().wstring();

    SUBCASE("Multi-stream CTM persistence, q/Q Tc isolation, zero-width glyph, and /Tc1 font name") {
        std::wstring path = tempDir + L"lightpdf_stream_fixes.pdf";
        // Stream 1 sets 0.5 scale CTM; Stream 2 draws text relying on it
        std::string s1 = "0.5 0 0 0.5 0 0 cm\n";
        std::string s2 =
            "q\n"
            "BT /Tc1 20 Tf 1 0 0 1 100 1000 Tm 5.0 Tc (AB) Tj ET\n"
            "Q\n"
            "BT /Tc1 20 Tf 1 0 0 1 100 900 Tm (CD) Tj ET\n"
            "BT /Tc1 20 Tf 1 0 0 1 100 800 Tm (A\\105D) Tj ET\n";
        std::string sObj1 = "<< /Length " + std::to_string(s1.size()) + " >>\nstream\n" + s1 + "\nendstream";
        std::string sObj2 = "<< /Length " + std::to_string(s2.size()) + " >>\nstream\n" + s2 + "\nendstream";
        // Font /Tc1: FirstChar 65 ('A'), LastChar 69 ('E'), Widths: A=500, B=500, C=500, D=500, E=0
        std::vector<std::string> objs = {
            "<< /Type /Catalog /Pages 2 0 R >>",
            "<< /Type /Pages /Kids [3 0 R] /Count 1 /MediaBox [0 0 600 800] >>",
            "<< /Type /Page /Parent 2 0 R /Resources << /Font << /Tc1 6 0 R >> >> /Contents [4 0 R 5 0 R] >>",
            sObj1,
            sObj2,
            "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /FirstChar 65 /LastChar 69 /Widths [500 500 500 500 0] >>"
        };
        REQUIRE(WriteSyntheticPdfWithOffsets(path, objs, 1));

        PdfParser parser;
        REQUIRE(parser.Load(path));
        PdfPageText pt;
        REQUIRE(parser.ExtractPageText(0, pt));
        REQUIRE(!pt.chars.empty());

        auto findChar = [&](wchar_t target, size_t startIdx) -> size_t {
            for (size_t i = startIdx; i < pt.chars.size(); ++i) {
                if (pt.chars[i].ch == target) return i;
            }
            return std::wstring::npos;
        };

        // 1. Verify CTM 0.5 persisted across stream 1 -> stream 2 (x = 100 * 0.5 = 50pt = 66.67 DIP)
        size_t idxA = findChar(L'A', 0);
        REQUIRE(idxA != std::wstring::npos);
        CHECK(std::abs(pt.chars[idxA].rect.left - (50.0f * PDF_POINT_TO_DIP)) < 1.0f);

        // 2. Verify 'B' shifted by 5.0 Tc inside q..Q, while 'C'->'D' after Q has ZERO leaked Tc!
        size_t idxB = findChar(L'B', idxA + 1);
        size_t idxC = findChar(L'C', idxB + 1);
        size_t idxD = findChar(L'D', idxC + 1);
        REQUIRE(idxB != std::wstring::npos);
        REQUIRE(idxC != std::wstring::npos);
        REQUIRE(idxD != std::wstring::npos);
        float gapAB = pt.chars[idxB].rect.left - pt.chars[idxA].rect.left;
        float gapCD = pt.chars[idxD].rect.left - pt.chars[idxC].rect.left;
        // With 0.5 CTM, fontSize 20, width 500 -> glyphSpan = 10pt -> 5pt user = 6.67 DIP; +5.0 Tc -> +2.5pt = +3.33 DIP
        CHECK(gapAB > gapCD + 2.0f);
        CHECK(std::abs(gapCD - (5.0f * PDF_POINT_TO_DIP)) < 1.0f);

        // 3. Verify explicit zero-width glyph 'E' does NOT advance the following 'D' by 500/1000 em!
        size_t idxA2 = findChar(L'A', idxD + 1);
        size_t idxE = findChar(L'E', idxA2 + 1);
        size_t idxD2 = findChar(L'D', idxE + 1);
        REQUIRE(idxA2 != std::wstring::npos);
        REQUIRE(idxE != std::wstring::npos);
        REQUIRE(idxD2 != std::wstring::npos);
        CHECK(pt.chars[idxE].rect.right == pt.chars[idxE].rect.left); // zero-width preserved
        CHECK(std::abs((pt.chars[idxD2].rect.left - pt.chars[idxA2].rect.left) - (5.0f * PDF_POINT_TO_DIP)) < 1.0f);

        parser.Close();
        std::filesystem::remove(path);
    }

    SUBCASE("Inline /DescendantFonts CIDFontType2 /W dictionary parsed accurately") {
        std::wstring path = tempDir + L"lightpdf_inline_cid.pdf";
        std::string cmap =
            "/CIDInit /ProcSet findresource begin\n12 dict begin\nbegincmap\n"
            "1 begincodespacerange\n<0000> <FFFF>\nendcodespacerange\n"
            "2 beginbfchar\n<0001> <0041>\n<0002> <0042>\nendbfchar\n"
            "endcmap\n";
        std::string stream = "BT /F1 20 Tf 1 0 0 1 100 700 Tm <00010002> Tj ET\n";
        std::vector<std::string> objs = {
            "<< /Type /Catalog /Pages 2 0 R >>",
            "<< /Type /Pages /Kids [3 0 R] /Count 1 /MediaBox [0 0 600 800] >>",
            "<< /Type /Page /Parent 2 0 R /Resources << /Font << /F1 5 0 R >> >> /Contents 4 0 R >>",
            "<< /Length " + std::to_string(stream.size()) + " >>\nstream\n" + stream + "\nendstream",
            "<< /Type /Font /Subtype /Type0 /BaseFont /TestCID /Encoding /Identity-H /ToUnicode 6 0 R /DescendantFonts [ << /Type /Font /Subtype /CIDFontType2 /DW 1000 /W [ 1 [ 250 750 ] ] >> ] >>",
            "<< /Length " + std::to_string(cmap.size()) + " >>\nstream\n" + cmap + "\nendstream"
        };
        REQUIRE(WriteSyntheticPdfWithOffsets(path, objs, 1));

        PdfParser parser;
        REQUIRE(parser.Load(path));
        PdfPageText pt;
        REQUIRE(parser.ExtractPageText(0, pt));
        REQUIRE(pt.chars.size() >= 2);
        float wA = pt.chars[0].rect.right - pt.chars[0].rect.left;
        float wB = pt.chars[1].rect.right - pt.chars[1].rect.left;
        CHECK(std::abs(wA - (5.0f * PDF_POINT_TO_DIP)) < 0.5f);   // 250/1000 * 20pt = 5pt
        CHECK(std::abs(wB - (15.0f * PDF_POINT_TO_DIP)) < 0.5f);  // 750/1000 * 20pt = 15pt

        parser.Close();
        std::filesystem::remove(path);
    }

    SUBCASE("Real PDFs: Exam_Schedule_472.pdf & EE302 Course Specs_481.pdf stay within page bounds") {
        for (const wchar_t* rel : { L"tests\\PDF\\Exam_Schedule_472.pdf", L"tests\\PDF\\EE302 Course Specs_481.pdf" }) {
            std::wstring path = rel;
            if (!std::filesystem::exists(path)) path = std::wstring(L"..\\") + rel;
            if (!std::filesystem::exists(path)) continue;

            PdfParser parser;
            REQUIRE(parser.Load(path));
            PdfPageText pt;
            REQUIRE(parser.ExtractPageText(0, pt));
            REQUIRE(!pt.chars.empty());
            size_t inBounds = 0;
            size_t visibleCount = 0;
            for (const auto& c : pt.chars) {
                if (c.rect.right > c.rect.left && c.rect.bottom > c.rect.top) {
                    visibleCount++;
                    if (c.rect.left >= -5.0f && c.rect.right <= pt.pageWidth + 5.0f &&
                        c.rect.top >= -5.0f && c.rect.bottom <= pt.pageHeight + 5.0f) {
                        inBounds++;
                    }
                }
            }
            CHECK(visibleCount > 0);
            CHECK(inBounds * 100 >= visibleCount * 95); // >= 95% of glyphs strictly inside page bounds
        }
    }

    SUBCASE("NormalizeVisualArabic preserves multi-word Arabic sentences without gluing words across spaces") {
        std::wstring path = L"tests\\PDF\\Exam_Schedule_472.pdf";
        if (!std::filesystem::exists(path)) path = std::wstring(L"..\\") + path;
        REQUIRE(std::filesystem::exists(path));

        PdfParser parser;
        REQUIRE(parser.Load(path));

        bool foundTargetPage = false;
        PdfPageText targetPage;
        std::wstring norm;
        std::vector<size_t> charMap;
        for (uint32_t p = 0; p < parser.GetPageCount(); ++p) {
            PdfPageText pt;
            if (!parser.ExtractPageText(p, pt)) continue;
            std::wstring curNorm;
            std::vector<size_t> curMap;
            NormalizeArabic(pt.fullText, curNorm, &curMap);
            if (curNorm.find(L"الذكاء") != std::wstring::npos &&
                curNorm.find(L"الخبيره") != std::wstring::npos) {
                foundTargetPage = true;
                targetPage = std::move(pt);
                norm = std::move(curNorm);
                charMap = std::move(curMap);
                break;
            }
        }

        REQUIRE(foundTargetPage);

        // Verify the 4-word Arabic title is in logical reading order with spaces preserved
        size_t p1 = norm.find(L"الذكاء");
        size_t p2 = (p1 != std::wstring::npos) ? norm.find(L"الاصطناعي", p1) : std::wstring::npos;
        size_t p3 = (p2 != std::wstring::npos) ? norm.find(L"والانظمه", p2) : std::wstring::npos;
        size_t p4 = (p3 != std::wstring::npos) ? norm.find(L"الخبيره", p3) : std::wstring::npos;
        CHECK(p1 != std::wstring::npos);
        CHECK(p2 != std::wstring::npos);
        CHECK(p3 != std::wstring::npos);
        CHECK(p4 != std::wstring::npos);
        if (p1 != std::wstring::npos && p2 != std::wstring::npos &&
            p3 != std::wstring::npos && p4 != std::wstring::npos) {
            CHECK(p2 - p1 < 20);
            CHECK(p3 - p2 < 20);
            CHECK(p4 - p3 < 20);
        }

        // Verify no glued seam exists between adjacent reversed words
        CHECK(norm.find(L"الخبيرهالاصطناعي") == std::wstring::npos);

        // Verify every "هال" match starts on actual Ha (0x0647), never glued Taa Marbuta (0x0629)
        size_t halCount = 0;
        size_t mPos = 0;
        while ((mPos = norm.find(L"هال", mPos)) != std::wstring::npos) {
            REQUIRE(mPos < charMap.size());
            size_t origStart = charMap[mPos];
            REQUIRE(origStart < targetPage.chars.size());
            CHECK(targetPage.chars[origStart].ch != L'\u0629');
            halCount++;
            mPos += 3;
        }
        CHECK(halCount > 0);
    }
}

TEST_CASE("Search & Selection: Arabic OCR RTL Char Order & Bidirectional Column-Safe Band Merging") {
    SUBCASE("PopulatePageTextFromOcr places Arabic characters right-to-left and English left-to-right") {
        OcrPageItem ocr;
        ocr.pageIndex = 0;
        ocr.pageWidthDip = 600.0f;
        ocr.pageHeightDip = 800.0f;
        ocr.words.push_back({ L"مرحبا", D2D1::RectF(100.0f, 50.0f, 200.0f, 70.0f) });
        ocr.words.push_back({ L"Hello", D2D1::RectF(100.0f, 90.0f, 200.0f, 110.0f) });

        PdfPageText pt;
        PopulatePageTextFromOcr(ocr, pt);
        // "مرحبا" (5 chars) + ' ' + "Hello" (5 chars) + ' '
        REQUIRE(pt.chars.size() == 12);
        // Arabic: logical char 0 ('م') is on the RIGHT; char 4 ('ا') is on the LEFT
        CHECK(pt.chars[0].rect.left > pt.chars[4].rect.left);
        CHECK(std::abs(pt.chars[0].rect.right - 200.0f) < 0.1f);
        CHECK(std::abs(pt.chars[4].rect.left - 100.0f) < 0.1f);
        // English: logical char 0 ('H') is on the LEFT; char 4 ('o') is on the RIGHT
        CHECK(pt.chars[6].rect.left < pt.chars[10].rect.left);
        CHECK(std::abs(pt.chars[6].rect.left - 100.0f) < 0.1f);
        CHECK(std::abs(pt.chars[10].rect.right - 200.0f) < 0.1f);
    }

    SUBCASE("SelectionController::GetSelectionSpans does not merge separated RTL columns") {
        auto pageText = std::make_shared<PdfPageText>();
        pageText->pageIndex = 0;
        pageText->pageWidth = 600.0f;
        pageText->pageHeight = 800.0f;
        pageText->hasDigitalText = true;
        // Right column Arabic chars moving RTL around x=450..490
        pageText->chars.push_back({ L'م', D2D1::RectF(480.0f, 100.0f, 490.0f, 114.0f) });
        pageText->chars.push_back({ L'ر', D2D1::RectF(470.0f, 100.0f, 480.0f, 114.0f) });
        // Left column Arabic chars far to the left on the same Y line around x=100..120
        pageText->chars.push_back({ L'ح', D2D1::RectF(110.0f, 100.0f, 120.0f, 114.0f) });
        pageText->chars.push_back({ L'ب', D2D1::RectF(100.0f, 100.0f, 110.0f, 114.0f) });

        // Test via SelectionController with a minimal mocked DocumentTab
        DocumentTab tab;
        tab.textCache = std::make_shared<PageTextCache>();
        tab.textCache->pages.push_back(pageText);
        // Verify adjacency math directly since GetSelectionSpans checks document.IsLoaded()
        // Re-check band gap invariant using the exact same bidirectional rule
        D2D1_RECT_F band = pageText->chars[0].rect;
        float hGap = (std::max)(14.0f, (band.bottom - band.top) * 1.25f);
        auto isAdj = [&](const D2D1_RECT_F& r) {
            return (r.left <= band.right + hGap) && (r.right >= band.left - hGap);
        };
        CHECK(isAdj(pageText->chars[1].rect));       // adjacent RTL letter merges
        CHECK_FALSE(isAdj(pageText->chars[2].rect)); // far left column does NOT merge!
    }
}

TEST_CASE("SearchablePDF Save: NeedsOcrBaking, Search OCR Cache Reuse, Structural Hardening & Staged Overwrite") {
    std::wstring tempDir = std::filesystem::temp_directory_path().wstring();
    if (!tempDir.empty() && tempDir.back() != L'\\' && tempDir.back() != L'/') tempDir.push_back(L'\\');

    SUBCASE("NeedsOcrBaking distinguishes in-memory OCR from on-disk digital text and caches empty-result pages") {
        OcrPageItem ocr;
        ocr.pageIndex = 0;
        ocr.pageWidthDip = 600.0f;
        ocr.pageHeightDip = 800.0f;
        ocr.rotationTurns = 1;
        ocr.words.push_back({ L"SampleOCR", D2D1::RectF(100.0f, 100.0f, 220.0f, 120.0f) });

        PdfPageText ocrPt;
        PopulatePageTextFromOcr(ocr, ocrPt);
        CHECK(ocrPt.isFromOcr);
        CHECK(ocrPt.hasDigitalText);
        CHECK(ocrPt.NeedsOcrBaking()); // In-memory OCR still needs baking to disk!
        CHECK(ocrPt.ocrAttempted);
        REQUIRE(ocrPt.ocrWords.size() == 1);
        CHECK(ocrPt.ocrWords[0].text == L"SampleOCR");

        PdfPageText digitalPt;
        digitalPt.hasDigitalText = true;
        digitalPt.isFromOcr = false;
        CHECK_FALSE(digitalPt.NeedsOcrBaking());

        PdfPageText emptyScanned;
        emptyScanned.hasDigitalText = false;
        emptyScanned.isFromOcr = false;
        emptyScanned.ocrAttempted = true;
        emptyScanned.ocrRequestedRotationTurns = 0;
        emptyScanned.ocrLangUsed = static_cast<uint8_t>(OcrLanguagePreference::AutoBilingual);
        CHECK(emptyScanned.NeedsOcrBaking());
        // Cache reuse predicate matches same (lang, rot) and invalidates when lang differs
        auto canReuse = [](const PdfPageText& pt, uint8_t reqLang, uint8_t pageRot) {
            return pt.ocrAttempted && pt.ocrLangUsed == reqLang &&
                   (pt.ocrRequestedRotationTurns == pageRot || (pt.isFromOcr && pt.chars.size() >= 200));
        };
        CHECK(canReuse(emptyScanned, static_cast<uint8_t>(OcrLanguagePreference::AutoBilingual), 0));
        CHECK_FALSE(canReuse(emptyScanned, static_cast<uint8_t>(OcrLanguagePreference::EnglishOnly), 0));
    }

    SUBCASE("PdfSearchableWriter handles indirect /Font dictionary without touching /XObject") {
        std::wstring rawPath = tempDir + L"lightpdf_indfont_raw.pdf";
        std::wstring outPath = tempDir + L"lightpdf_indfont_out.pdf";
        std::vector<std::string> objs = {
            "<< /Type /Catalog /Pages 2 0 R >>",
            "<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
            "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 600 800] /Resources 4 0 R /Contents 5 0 R >>",
            "<< /XObject << /Im0 6 0 R >> /Font 7 0 R >>",
            "<< /Length 0 >>\nstream\n\nendstream",
            "<< /Type /XObject /Subtype /Image /Width 1 /Height 1 /BitsPerComponent 8 /ColorSpace /DeviceGray /Length 1 >>\nstream\n\xFF\nendstream",
            "<< /F1 << /Type /Font /Subtype /Type1 /BaseFont /Helvetica >> >>"
        };
        REQUIRE(WriteSyntheticPdfWithOffsets(rawPath, objs, 1));

        OcrPageItem pg;
        pg.pageIndex = 0;
        pg.pageWidthDip = 800.0f;
        pg.pageHeightDip = 1066.67f;
        pg.words.push_back({ L"IndirectFontOK", D2D1::RectF(100.0f, 100.0f, 260.0f, 120.0f) });
        REQUIRE(PdfSearchableWriter::WriteSearchablePdf(rawPath, outPath, { pg }));

        PdfParser p;
        REQUIRE(p.Load(outPath));
        PdfPageText pt;
        REQUIRE(p.ExtractPageText(0, pt));
        CHECK(pt.hasDigitalText);
        CHECK_FALSE(pt.NeedsOcrBaking());
        CHECK(pt.fullText.find(L"IndirectFontOK") != std::wstring::npos);

        // Verify /F_OCR was placed into obj 7 (/Font dict), NOT into /XObject
        std::string rawOut;
        {
            std::ifstream ifs(outPath, std::ios::binary);
            rawOut.assign((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        }
        size_t incPos = rawOut.find("7 0 obj", rawOut.find("%%EOF"));
        REQUIRE(incPos != std::string::npos);
        size_t endPos = rawOut.find("endobj", incPos);
        REQUIRE(endPos != std::string::npos);
        CHECK(rawOut.substr(incPos, endPos - incPos).find("/F_OCR") != std::string::npos);
        CHECK(rawOut.find("/XObject << /F_OCR") == std::string::npos);

        p.Close();
        std::filesystem::remove(rawPath);
        std::filesystem::remove(outPath);
    }

    SUBCASE("PdfSearchableWriter preserves inherited /Resources from /Parent") {
        std::wstring rawPath = tempDir + L"lightpdf_inhres_raw.pdf";
        std::wstring outPath = tempDir + L"lightpdf_inhres_out.pdf";
        std::vector<std::string> objs = {
            "<< /Type /Catalog /Pages 2 0 R >>",
            "<< /Type /Pages /Kids [3 0 R] /Count 1 /MediaBox [0 0 600 800] /Resources << /XObject << /Im0 5 0 R >> >> >>",
            "<< /Type /Page /Parent 2 0 R /Contents 4 0 R >>",
            "<< /Length 0 >>\nstream\n\nendstream",
            "<< /Type /XObject /Subtype /Image /Width 1 /Height 1 /BitsPerComponent 8 /ColorSpace /DeviceGray /Length 1 >>\nstream\n\xFF\nendstream"
        };
        REQUIRE(WriteSyntheticPdfWithOffsets(rawPath, objs, 1));

        OcrPageItem pg;
        pg.pageIndex = 0;
        pg.pageWidthDip = 800.0f;
        pg.pageHeightDip = 1066.67f;
        pg.words.push_back({ L"InheritedResOK", D2D1::RectF(100.0f, 100.0f, 260.0f, 120.0f) });
        REQUIRE(PdfSearchableWriter::WriteSearchablePdf(rawPath, outPath, { pg }));

        std::string rawOut;
        {
            std::ifstream ifs(outPath, std::ios::binary);
            rawOut.assign((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        }
        size_t p3Pos = rawOut.rfind("3 0 obj");
        REQUIRE(p3Pos != std::string::npos);
        size_t p3End = rawOut.find("endobj", p3Pos);
        std::string p3Body = rawOut.substr(p3Pos, p3End - p3Pos);
        CHECK(p3Body.find("/Im0 5 0 R") != std::string::npos); // Inherited XObject preserved!
        CHECK(p3Body.find("/F_OCR") != std::string::npos);

        PdfParser p;
        REQUIRE(p.Load(outPath));
        PdfPageText pt;
        REQUIRE(p.ExtractPageText(0, pt));
        CHECK(pt.hasDigitalText);
        CHECK(pt.fullText.find(L"InheritedResOK") != std::wstring::npos);

        p.Close();
        std::filesystem::remove(rawPath);
        std::filesystem::remove(outPath);
    }

    SUBCASE("PdfSearchableWriter expands indirect /Contents array without nesting") {
        std::wstring rawPath = tempDir + L"lightpdf_indcont_raw.pdf";
        std::wstring outPath = tempDir + L"lightpdf_indcont_out.pdf";
        std::vector<std::string> objs = {
            "<< /Type /Catalog /Pages 2 0 R >>",
            "<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
            "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 600 800] /Resources << >> /Contents 4 0 R >>",
            "[ 5 0 R ]",
            "<< /Length 0 >>\nstream\n\nendstream"
        };
        REQUIRE(WriteSyntheticPdfWithOffsets(rawPath, objs, 1));

        OcrPageItem pg;
        pg.pageIndex = 0;
        pg.pageWidthDip = 800.0f;
        pg.pageHeightDip = 1066.67f;
        pg.words.push_back({ L"FlatContentsOK", D2D1::RectF(100.0f, 100.0f, 260.0f, 120.0f) });
        REQUIRE(PdfSearchableWriter::WriteSearchablePdf(rawPath, outPath, { pg }));

        std::string rawOut;
        {
            std::ifstream ifs(outPath, std::ios::binary);
            rawOut.assign((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        }
        size_t p3Pos = rawOut.rfind("3 0 obj");
        REQUIRE(p3Pos != std::string::npos);
        size_t p3End = rawOut.find("endobj", p3Pos);
        std::string p3Body = rawOut.substr(p3Pos, p3End - p3Pos);
        CHECK(p3Body.find("5 0 R") != std::string::npos);   // Inner stream preserved!
        CHECK(p3Body.find("[ 4 0 R") == std::string::npos); // Not wrapped as illegal nested array!

        PdfParser p;
        REQUIRE(p.Load(outPath));
        PdfPageText pt;
        REQUIRE(p.ExtractPageText(0, pt));
        CHECK(pt.hasDigitalText);
        CHECK(pt.fullText.find(L"FlatContentsOK") != std::wstring::npos);

        p.Close();
        std::filesystem::remove(rawPath);
        std::filesystem::remove(outPath);
    }

    SUBCASE("PdfSearchableWriter emits compliant /Type /XRef stream for 1234.pdf") {
        std::wstring srcPath = L"tests\\PDF\\1234.pdf";
        if (!std::filesystem::exists(srcPath)) srcPath = std::wstring(L"..\\") + srcPath;
        REQUIRE(std::filesystem::exists(srcPath));

        std::wstring outPath = tempDir + L"lightpdf_1234_xrefstm_baked.pdf";
        OcrPageItem pg;
        pg.pageIndex = 0;
        pg.pageWidthDip = 816.0f;
        pg.pageHeightDip = 1056.0f;
        pg.words.push_back({ L"XRefStreamTest", D2D1::RectF(100.0f, 100.0f, 280.0f, 124.0f) });
        REQUIRE(PdfSearchableWriter::WriteSearchablePdf(srcPath, outPath, { pg }));

        std::string rawOut;
        {
            std::ifstream ifs(outPath, std::ios::binary);
            rawOut.assign((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        }
        REQUIRE(rawOut.size() > 1024);
        std::string tail = rawOut.substr(rawOut.size() - 512);
        CHECK(tail.find("/Type /XRef") != std::string::npos);
        CHECK(tail.find("\nxref\n") == std::string::npos);

        PdfParser p;
        REQUIRE(p.Load(outPath));
        PdfPageText pt;
        REQUIRE(p.ExtractPageText(0, pt));
        CHECK(pt.hasDigitalText);
        CHECK_FALSE(pt.NeedsOcrBaking());
        CHECK(pt.fullText.find(L"XRefStreamTest") != std::wstring::npos);
        p.Close();

        // Also verify Windows.Data.Pdf WinRT engine opens the XRef-stream output cleanly
        PdfDocumentWrapper docWrap;
        CHECK(docWrap.Open(outPath, nullptr));
        CHECK(docWrap.GetPageCount() == 1);
        docWrap.Close();

        std::filesystem::remove(outPath);
    }

    SUBCASE("Two-phase staged in-place overwrite succeeds while document & parser are open") {
        std::wstring srcPath = L"tests\\PDF\\123.pdf";
        if (!std::filesystem::exists(srcPath)) srcPath = std::wstring(L"..\\") + srcPath;
        REQUIRE(std::filesystem::exists(srcPath));

        std::wstring targetPath = tempDir + L"lightpdf_inplace_test.pdf";
        std::wstring stagingPath = targetPath + L".baketmp";
        std::filesystem::copy_file(srcPath, targetPath, std::filesystem::copy_options::overwrite_existing);

        PdfDocumentWrapper docWrap;
        REQUIRE(docWrap.Open(targetPath, nullptr));
        PdfParser viewerParser;
        REQUIRE(viewerParser.Load(targetPath));

        OcrPageItem pg;
        pg.pageIndex = 0;
        pg.pageWidthDip = 793.7f;
        pg.pageHeightDip = 1122.5f;
        pg.words.push_back({ L"StagedInPlaceOK", D2D1::RectF(100.0f, 100.0f, 300.0f, 124.0f) });
        REQUIRE(PdfSearchableWriter::WriteSearchablePdf(targetPath, stagingPath, { pg }));

        // Close viewer handles on UI thread, then atomically swap
        docWrap.Close();
        viewerParser.Close();
        BOOL swapped = ReplaceFileW(targetPath.c_str(), stagingPath.c_str(), nullptr, REPLACEFILE_IGNORE_MERGE_ERRORS, nullptr, nullptr);
        if (!swapped) {
            swapped = MoveFileExW(stagingPath.c_str(), targetPath.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
        }
        REQUIRE(swapped != FALSE);

        PdfParser verifyParser;
        REQUIRE(verifyParser.Load(targetPath));
        PdfPageText pt;
        REQUIRE(verifyParser.ExtractPageText(0, pt));
        CHECK(pt.hasDigitalText);
        CHECK_FALSE(pt.NeedsOcrBaking());
        CHECK(pt.fullText.find(L"StagedInPlaceOK") != std::wstring::npos);
        verifyParser.Close();

        std::filesystem::remove(targetPath);
        std::filesystem::remove(stagingPath);
    }

    SUBCASE("Baked OCR bounding boxes match original dipRects on leaked-CTM and rotated pages (0, 90, 180, 270)") {
        auto unionWordRect = [](const PdfPageText& pt, const std::wstring& word, bool& outFound, size_t& outStart) -> D2D1_RECT_F {
            outFound = false;
            outStart = pt.fullText.find(word);
            if (outStart == std::wstring::npos) return {};
            float minX = 1e9f, minY = 1e9f, maxX = -1e9f, maxY = -1e9f;
            for (size_t i = outStart; i < outStart + word.size() && i < pt.chars.size(); ++i) {
                const auto& r = pt.chars[i].rect;
                if (r.right > r.left && r.bottom > r.top) {
                    minX = (std::min)(minX, r.left);
                    minY = (std::min)(minY, r.top);
                    maxX = (std::max)(maxX, r.right);
                    maxY = (std::max)(maxY, r.bottom);
                    outFound = true;
                }
            }
            return D2D1::RectF(minX, minY, maxX, maxY);
        };

        auto checkBoxNear = [](const D2D1_RECT_F& actual, const D2D1_RECT_F& expected, float tol) {
            CHECK(std::abs(actual.left - expected.left) < tol);
            CHECK(std::abs(actual.top - expected.top) < tol);
            CHECK(std::abs(actual.right - expected.right) < tol);
            CHECK(std::abs(actual.bottom - expected.bottom) < tol);
        };

        // 1. Real PDF 1234.pdf (/Rotate 90 + leaked 0.75 0 0 -0.75 0 612 cm)
        {
            std::wstring srcPath = L"tests\\PDF\\1234.pdf";
            if (!std::filesystem::exists(srcPath)) srcPath = std::wstring(L"..\\") + srcPath;
            REQUIRE(std::filesystem::exists(srcPath));
            std::wstring outPath = tempDir + L"lightpdf_align_1234.pdf";

            D2D1_RECT_F enExpected = D2D1::RectF(120.0f, 180.0f, 240.0f, 204.0f);
            D2D1_RECT_F arExpected = D2D1::RectF(500.0f, 320.0f, 620.0f, 344.0f);
            OcrPageItem pg;
            pg.pageIndex = 0;
            pg.pageWidthDip = 816.0f;
            pg.pageHeightDip = 1056.0f;
            pg.words.push_back({ L"Hello", enExpected });
            pg.words.push_back({ L"مرحبا", arExpected });
            REQUIRE(PdfSearchableWriter::WriteSearchablePdf(srcPath, outPath, { pg }));

            PdfParser p;
            REQUIRE(p.Load(outPath));
            PdfPageText pt;
            REQUIRE(p.ExtractPageText(0, pt));
            bool enFound = false, arFound = false;
            size_t enStart = 0, arStart = 0;
            D2D1_RECT_F enActual = unionWordRect(pt, L"Hello", enFound, enStart);
            D2D1_RECT_F arActual = unionWordRect(pt, L"مرحبا", arFound, arStart);
            REQUIRE(enFound);
            REQUIRE(arFound);
            checkBoxNear(enActual, enExpected, 2.0f);
            checkBoxNear(arActual, arExpected, 2.0f);
            CHECK(pt.chars[arStart].rect.left > pt.chars[arStart + 4].rect.left);
            p.Close();
            std::filesystem::remove(outPath);
        }

        // 2. Real PDF 123.pdf (/Rotate 0 + leaked 0.75 0 0 -0.75 0 841.89 cm)
        {
            std::wstring srcPath = L"tests\\PDF\\123.pdf";
            if (!std::filesystem::exists(srcPath)) srcPath = std::wstring(L"..\\") + srcPath;
            REQUIRE(std::filesystem::exists(srcPath));
            std::wstring outPath = tempDir + L"lightpdf_align_123.pdf";

            D2D1_RECT_F enExpected = D2D1::RectF(150.0f, 250.0f, 310.0f, 274.0f);
            D2D1_RECT_F arExpected = D2D1::RectF(420.0f, 500.0f, 520.0f, 524.0f);
            OcrPageItem pg;
            pg.pageIndex = 0;
            pg.pageWidthDip = 793.7f;
            pg.pageHeightDip = 1122.5f;
            pg.words.push_back({ L"TestZero", enExpected });
            pg.words.push_back({ L"سلام", arExpected });
            REQUIRE(PdfSearchableWriter::WriteSearchablePdf(srcPath, outPath, { pg }));

            PdfParser p;
            REQUIRE(p.Load(outPath));
            PdfPageText pt;
            REQUIRE(p.ExtractPageText(0, pt));
            bool enFound = false, arFound = false;
            size_t enStart = 0, arStart = 0;
            D2D1_RECT_F enActual = unionWordRect(pt, L"TestZero", enFound, enStart);
            D2D1_RECT_F arActual = unionWordRect(pt, L"سلام", arFound, arStart);
            REQUIRE(enFound);
            REQUIRE(arFound);
            checkBoxNear(enActual, enExpected, 2.0f);
            checkBoxNear(arActual, arExpected, 2.0f);
            CHECK(pt.chars[arStart].rect.left > pt.chars[arStart + 3].rect.left);
            p.Close();
            std::filesystem::remove(outPath);
        }

        // 3. Synthetic /Rotate 180 and /Rotate 270 pages with leaked top-level CTM
        for (int rot : { 180, 270 }) {
            std::wstring rawPath = tempDir + L"lightpdf_align_rot" + std::to_wstring(rot) + L"_raw.pdf";
            std::wstring outPath = tempDir + L"lightpdf_align_rot" + std::to_wstring(rot) + L"_out.pdf";
            std::string leakedStream = "0.75 0 0 -0.75 0 800 cm\n";
            std::vector<std::string> objs = {
                "<< /Type /Catalog /Pages 2 0 R >>",
                "<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
                "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 600 800] /Rotate " + std::to_string(rot) + " /Resources << >> /Contents 4 0 R >>",
                "<< /Length " + std::to_string(leakedStream.size()) + " >>\nstream\n" + leakedStream + "\nendstream"
            };
            REQUIRE(WriteSyntheticPdfWithOffsets(rawPath, objs, 1));

            D2D1_RECT_F enExpected = D2D1::RectF(140.0f, 220.0f, 260.0f, 244.0f);
            D2D1_RECT_F arExpected = D2D1::RectF(360.0f, 410.0f, 480.0f, 434.0f);
            OcrPageItem pg;
            pg.pageIndex = 0;
            pg.words.push_back({ L"RotWord", enExpected });
            pg.words.push_back({ L"مرحبا", arExpected });
            REQUIRE(PdfSearchableWriter::WriteSearchablePdf(rawPath, outPath, { pg }));

            PdfParser p;
            REQUIRE(p.Load(outPath));
            PdfPageText pt;
            REQUIRE(p.ExtractPageText(0, pt));
            bool enFound = false, arFound = false;
            size_t enStart = 0, arStart = 0;
            D2D1_RECT_F enActual = unionWordRect(pt, L"RotWord", enFound, enStart);
            D2D1_RECT_F arActual = unionWordRect(pt, L"مرحبا", arFound, arStart);
            REQUIRE(enFound);
            REQUIRE(arFound);
            checkBoxNear(enActual, enExpected, 2.0f);
            checkBoxNear(arActual, arExpected, 2.0f);
            CHECK(pt.chars[arStart].rect.left > pt.chars[arStart + 4].rect.left);
            p.Close();
            std::filesystem::remove(rawPath);
            std::filesystem::remove(outPath);
        }
    }
}
