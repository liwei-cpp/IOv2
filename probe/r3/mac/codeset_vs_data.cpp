// C1/mac/codeset_vs_data: does clocale_wrapper::is_utf8() agree with the encoding the locale's
// LC_CTYPE data actually decodes? On macOS nl_langinfo_l(CODESET) is worked out from the
// LC_CTYPE *name* (Apple Libc nl_langinfo.c:54-65: the part after '.', else C/POSIX/UTF-8, else
// ""), so a locale named without ".codeset" ("de_DE" gives CODESET="" on macOS 26) reports
// is_utf8()==false whatever its data is. This lists every `locale -a` name whose data decodes
// UTF-8 while is_utf8() says no (and the reverse).
// POSIX calls only (uselocale + mbrtowc), so it also runs on glibc as a sanity check.
// Build (macOS): clang++ -std=c++23 -I<IOv2>/include codeset_vs_data.cpp -o cvd && ./cvd
#include <IOv2/common/clocale_wrapper.h>
#include <langinfo.h>
#include <locale.h>
#include <unistd.h>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <string>
#include <vector>

static bool decodes_utf8(locale_t loc)
{
    locale_t old = uselocale(loc);
    std::mbstate_t st{};
    wchar_t wc = 0;
    // U+00E9 and U+4E2D as UTF-8; an 8-bit locale takes 0xC3 as one character
    const size_t r1 = std::mbrtowc(&wc, "\xC3\xA9", 2, &st);
    const bool e9 = (r1 == 2 && wc == 0xE9);
    st = {};
    const size_t r2 = std::mbrtowc(&wc, "\xE4\xB8\xAD", 3, &st);
    const bool zh = (r2 == 3 && wc == 0x4E2D);
    uselocale(old);
    return e9 && zh;
}

int main()
{
    std::vector<std::string> names;
    if (FILE* p = popen("locale -a", "r"))
    {
        char buf[256];
        while (std::fgets(buf, sizeof buf, p))
        {
            std::string s(buf);
            while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
            if (!s.empty()) names.push_back(s);
        }
        pclose(p);
    }
    int n = 0, mismatch = 0, utf8_data = 0;
    for (const auto& name : names)
    {
        locale_t loc = newlocale(LC_ALL_MASK, name.c_str(), nullptr);
        const char* mask = "ALL";
        if (!loc) { loc = newlocale(LC_CTYPE_MASK, name.c_str(), nullptr); mask = "CTYPE"; }
        if (!loc) { std::printf("REFUSED %s\n", name.c_str()); continue; }
        ++n;
        const std::string codeset = nl_langinfo_l(CODESET, loc);
        const bool data = decodes_utf8(loc);
        utf8_data += data;
        int wrapper = -1;   // -1: the wrapper refuses the name (LC_ALL_MASK)
        try { wrapper = IOv2::clocale_wrapper(name).is_utf8(); } catch (const IOv2::io_error&) {}
        char link[PATH_MAX] = {};
        const std::string path = "/usr/share/locale/" + name + "/LC_CTYPE";
        if (readlink(path.c_str(), link, sizeof link - 1) < 0) std::strcpy(link, "-");
        const bool bad = (wrapper != -1) && (wrapper != (int)data);
        mismatch += bad;
        std::printf("%s %-24s mask=%-5s CODESET=%-12s is_utf8=%2d data_utf8=%d link=%s\n",
                    bad ? "MISMATCH" : "ok      ", name.c_str(), mask, codeset.c_str(), wrapper,
                    (int)data, link);
        freelocale(loc);
    }
    std::printf("names=%zu built=%d data_utf8=%d mismatch=%d\n", names.size(), n, utf8_data, mismatch);
    return mismatch != 0;
}
