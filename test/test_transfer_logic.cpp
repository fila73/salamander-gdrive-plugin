#include <cstdio>
#include <cstdlib>
#include "../src/gdrive_transfer_logic.h"
#include "../src/gdrive_local_fs.h"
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

    // --- Reserved device names (extra)
    CHECK(IsReservedDeviceName(L"CONIN$"));
    CHECK(IsReservedDeviceName(L"conout$.txt"));
    CHECK(IsReservedDeviceName(L"COM\x00B9"));
    CHECK(IsReservedDeviceName(L"com\x00B2.log"));
    CHECK(IsReservedDeviceName(L"LPT\x00B3"));
    CHECK(!IsSafeLocalComponent(L"LPT\x00B9.txt"));
    CHECK(!IsReservedDeviceName(L"COM\x00B4"));

    // --- Collisions within one operation
    {
        WrittenPathSet w;
        CHECK(w.TryAdd(L"C:\\Dst\\Report.txt"));
        CHECK(!w.TryAdd(L"C:\\Dst\\Report.txt"));
        CHECK(!w.TryAdd(L"c:\\dst\\REPORT.TXT")); // case-insensitive
        CHECK(!w.TryAdd(L"C:/Dst/report.txt"));   // slash normalized
        CHECK(w.Contains(L"C:\\DST\\report.txt"));
        CHECK(w.TryAdd(L"C:\\Dst\\Other.txt"));
        w.Clear();
        CHECK(!w.Contains(L"C:\\Dst\\Report.txt"));
    }

    // --- Long names / paths
    CHECK(!IsNameTooLong(std::wstring(255, L'a')));
    CHECK(IsNameTooLong(std::wstring(256, L'a')));
    CHECK(!IsLocalPathTooLong(std::wstring(259, L'a')));
    CHECK(IsLocalPathTooLong(std::wstring(260, L'a')));
    CHECK(IsLocalPathTooLong(std::wstring(253, L'a'), 7));
    CHECK(!IsLocalPathTooLong(std::wstring(252, L'a'), 7));
    CHECK(IsLocalPathTooLong(std::wstring(248, L'a'), 0, true));

    // --- Delete / recurse decision for local sources
    {
        LocalEntryPolicy f = ClassifyLocalEntry(0x20);
        CHECK(f.upload && f.mayDelete && !f.recurse && !f.reportSkipped);
        LocalEntryPolicy d = ClassifyLocalEntry(kAttrDirectory);
        CHECK(d.recurse && d.mayDelete && !d.reportSkipped);
        LocalEntryPolicy j = ClassifyLocalEntry(kAttrDirectory | kAttrReparsePoint);
        CHECK(!j.recurse && !j.upload && !j.mayDelete && j.reportSkipped);
        LocalEntryPolicy sl = ClassifyLocalEntry(0x20 | kAttrReparsePoint);
        CHECK(sl.upload && !sl.mayDelete && sl.reportSkipped);
    }

    // --- Non-ASCII case folding (NTFS-like)
    {
        WrittenPathSet w;
        CHECK(w.TryAdd(L"C:\\D\\\u010Caj.txt")); CHECK(!w.TryAdd(L"C:\\D\\\u010Daj.txt"));
        CHECK(w.TryAdd(L"C:\\D\\\u00C9.txt"));   CHECK(!w.TryAdd(L"C:\\D\\\u00E9.TXT"));
        CHECK(w.TryAdd(L"C:\\D\\\u0414"));       CHECK(!w.TryAdd(L"C:\\D\\\u0434"));
        CHECK(w.TryAdd(L"C:\\D\\stra\u00DFe"));  CHECK(w.TryAdd(L"C:\\D\\strasse")); // sharp s != ss
    }

    // --- Cloud-files placeholders (OneDrive) are not links; name-surrogate / unknown tags are
    CHECK(ClassifyLocalEntry(FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT, 0x9000701A).recurse);
    CHECK(ClassifyLocalEntry(FILE_ATTRIBUTE_REPARSE_POINT, 0x9000601A).mayDelete);
    CHECK(!ClassifyLocalEntry(FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT, 0xA0000003).recurse);
    CHECK(!ClassifyLocalEntry(FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT).recurse); // unknown tag
    {
        const wchar_t* od = L"C:\\Users\\filip\\OneDrive";
        DWORD a = GetFileAttributesW(od);
        if (a != INVALID_FILE_ATTRIBUTES)
        {
            LocalEntryPolicy po = GetLocalEntryPolicy(od);
            printf("OneDrive attrs=0x%lx recurse=%d\n", a, (int)po.recurse);
            CHECK(po.recurse);
        }
    }

    // --- Real junction on disk (mklink /J); skipped when it cannot be created
    {
        wchar_t tmp[MAX_PATH];
        GetTempPathW(MAX_PATH, tmp);
        std::wstring root = std::wstring(tmp) + L"gdxfer_test_" + std::to_wstring(GetCurrentProcessId());
        std::wstring target = root + L"\\target", src = root + L"\\src", link = src + L"\\junc";
        CreateDirectoryW(root.c_str(), NULL);
        CreateDirectoryW(target.c_str(), NULL);
        CreateDirectoryW(src.c_str(), NULL);
        HANDLE hf = CreateFileW((target + L"\\precious.txt").c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (hf != INVALID_HANDLE_VALUE) CloseHandle(hf);
        hf = CreateFileW((src + L"\\plain.txt").c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (hf != INVALID_HANDLE_VALUE) CloseHandle(hf);
        std::wstring cmd = L"cmd /c mklink /J \"" + link + L"\" \"" + target + L"\" >nul";
        if (_wsystem(cmd.c_str()) == 0)
        {
            LocalEntryPolicy p = GetLocalEntryPolicy(link);
            CHECK(!p.recurse && !p.mayDelete && !p.upload && p.reportSkipped);
            CHECK(GetLocalEntryPolicy(src).recurse);
            std::vector<LocalChild> kids;
            CHECK(EnumerateLocalDir(src, kids) && kids.size() == 2);
            int seenJ = 0, seenF = 0;
            for (auto& k : kids)
            {
                if (k.name == L"junc") { seenJ++; CHECK(!k.policy.recurse && !k.policy.mayDelete); }
                if (k.name == L"plain.txt") { seenF++; CHECK(k.policy.upload && k.policy.mayDelete); }
            }
            CHECK(seenJ == 1 && seenF == 1);
            RemoveDirectoryW(link.c_str()); // removes only the junction
            CHECK(GetFileAttributesW((target + L"\\precious.txt").c_str()) != INVALID_FILE_ATTRIBUTES);
        }
        else
            printf("NOTE: mklink /J unavailable, junction test skipped\n");

        // read-only file: delete failure (open handle) restores attributes; later delete works
        std::wstring ro = src + L"\\ro.txt";
        hf = CreateFileW(ro.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_READONLY, NULL);
        if (hf != INVALID_HANDLE_VALUE)
        {
            CHECK(!DeleteLocalSource(ro, false));
            CHECK(GetFileAttributesW(ro.c_str()) & FILE_ATTRIBUTE_READONLY);
            CloseHandle(hf);
            CHECK(DeleteLocalSource(ro, false));
            CHECK(GetFileAttributesW(ro.c_str()) == INVALID_FILE_ATTRIBUTES);
        }
        DeleteFileW((target + L"\\precious.txt").c_str());
        DeleteFileW((src + L"\\plain.txt").c_str());
        RemoveDirectoryW(target.c_str());
        RemoveDirectoryW(src.c_str());
        RemoveDirectoryW(root.c_str());
    }

    // --- Unique temp name / reserve
    {
        std::wstring t = L"C:\\d\\x";
        std::wstring a = MakeTempPartPath(t, 0x0000ABCDu), b = MakeTempPartPath(t, 0x0000ABCEu);
        CHECK(a == L"C:\\d\\x.0000abcd.gdpart");
        CHECK(a != b);
        CHECK(a.size() == t.size() + kTempSuffixReserve);
        CHECK(a != L"C:\\d\\x.gdpart"); // never collides with a remote file named "x.gdpart"
        CHECK(MakeTempPartPath(t, 0xFFFFFFFFu) == L"C:\\d\\x.ffffffff.gdpart");
    }
    // --- Move verification helpers
    CHECK(IsUploadVerified("abc", 10, 10));
    CHECK(!IsUploadVerified("", 10, 10));
    CHECK(!IsUploadVerified("abc", 9, 10));
    CHECK(IsUploadVerified("abc", 0, 0));
    CHECK(IsDownloadSizeOk(-1, 5));
    CHECK(IsDownloadSizeOk(5, 5));
    CHECK(!IsDownloadSizeOk(5, 4));
    CHECK(!IsDownloadSizeOk(0, 1));
    CHECK(IsGoogleNativeMime("application/vnd.google-apps.document"));
    CHECK(IsGoogleNativeMime("application/vnd.google-apps.spreadsheet"));
    CHECK(!IsGoogleNativeMime("application/pdf"));
    CHECK(!IsGoogleNativeMime(""));
    CHECK(FitsMultipartUpload(1000) && FitsMultipartUpload(0xFFFFFFFFLL));
    CHECK(!FitsMultipartUpload(0x100000000LL) && !FitsMultipartUpload(-1));

    printf(g_fail ?"FAILED (%d)\n" : "ALL OK\n", g_fail);
    return g_fail ? 1 : 0;
}
