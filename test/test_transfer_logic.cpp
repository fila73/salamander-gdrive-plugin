#include <cstdio>
#include "../src/gdrive_transfer_logic.h"
using namespace GDriveXfer;

static int g_fail = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); g_fail++; } } while (0)

int main()
{
    // --- IsSafeLocalComponent
    CHECK(IsSafeLocalComponent(L"report.txt"));
    CHECK(IsSafeLocalComponent(L"a b (1).doc"));
    CHECK(IsSafeLocalComponent(L"COM10"));
    CHECK(IsSafeLocalComponent(L"console.txt"));
    CHECK(!IsSafeLocalComponent(L""));
    CHECK(!IsSafeLocalComponent(L"."));
    CHECK(!IsSafeLocalComponent(L".."));
    CHECK(!IsSafeLocalComponent(L"..\\evil"));
    CHECK(!IsSafeLocalComponent(L"a/b"));
    CHECK(!IsSafeLocalComponent(L"a\\b"));
    CHECK(!IsSafeLocalComponent(L"C:foo"));
    CHECK(!IsSafeLocalComponent(L"a:stream"));
    CHECK(!IsSafeLocalComponent(L"name."));
    CHECK(!IsSafeLocalComponent(L"name "));
    CHECK(!IsSafeLocalComponent(L"CON"));
    CHECK(!IsSafeLocalComponent(L"con.txt"));
    CHECK(!IsSafeLocalComponent(L"Nul.tar.gz"));
    CHECK(!IsSafeLocalComponent(L"COM1"));
    CHECK(!IsSafeLocalComponent(L"lpt9.log"));
    CHECK(!IsSafeLocalComponent(L"a*b"));

    // --- Resolve
    std::wstring out = L"unchanged";
    CHECK(!ResolveLocalComponent(L"..", false, L'_', out) && out == L"unchanged");
    CHECK(!ResolveLocalComponent(L"x/y", false, L'_', out));
    CHECK(ResolveLocalComponent(L"ok.txt", false, L'_', out) && out == L"ok.txt");
    CHECK(ResolveLocalComponent(L"..", true, L'_', out) && IsSafeLocalComponent(out));
    CHECK(ResolveLocalComponent(L"a/b:c", true, L'_', out) && out == L"a_b_c");
    CHECK(ResolveLocalComponent(L"nul.txt", true, L'_', out) && out == L"_nul.txt" && IsSafeLocalComponent(out));
    CHECK(ResolveLocalComponent(L"x. ", true, L'_', out) && out == L"x");
    CHECK(ResolveLocalComponent(L"a/b", true, L'/', out) && out == L"a_b"); // bad replacement char
    CHECK(ResolveLocalComponent(L"a/b", true, L'.', out) && IsSafeLocalComponent(out));

    // --- Tree decision
    CHECK(ShouldDeleteSource(XferResult::Done));
    CHECK(!ShouldDeleteSource(XferResult::Skipped));
    CHECK(!ShouldDeleteSource(XferResult::Failed));
    {
        TreeOutcome t;
        CHECK(t.ShouldRemoveSourceFolder() && t.Result() == XferResult::Done); // empty folder
        t.Add(XferResult::Done); t.Add(XferResult::Done);
        CHECK(t.ShouldRemoveSourceFolder() && t.Result() == XferResult::Done);
        t.Add(XferResult::Skipped);
        CHECK(!t.ShouldRemoveSourceFolder() && t.Result() == XferResult::Skipped);
        t.Add(XferResult::Failed);
        CHECK(!t.ShouldRemoveSourceFolder() && t.Result() == XferResult::Failed);
    }

    printf(g_fail ? "FAILED (%d)\n" : "ALL OK\n", g_fail);
    return g_fail ? 1 : 0;
}
