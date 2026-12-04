// P1: boundaries of the new Windows code (b36011c3, b606cdc4, 71bdafae), in one process.
//  parse [start]  composite-name parsing: bare CRT _wsetlocale(LC_ALL, name) vs clocale_wrapper(name);
//                 an invalid-parameter handler reports and ends the process (rerun from the next index)
//  single         single-category _wsetlocale with composite / odd names (bare CRT)
//  restore        clocale_use's io_error (white box: all_name made unreadable) from a nested per-thread state
//  names          clocale_native_name / ctype_name in several thread locales, and their round trip
#define NOMINMAX
#include <windows.h>
#include <IOv2/common/clocale_wrapper.h>
#include <clocale>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

static std::string nar(const wchar_t* w)
{
    if (!w)
        return "(null)";
    std::string s;
    for (; *w; ++w)
        s += *w < 0x80 ? static_cast<char>(*w) : '?';
    return s;
}
static std::string nar(const char* c)
{
    if (!c)
        return "(null)";
    std::string s;
    for (; *c; ++c)
        s += static_cast<unsigned char>(*c) < 0x80 ? *c : '?';
    return s;
}
static std::wstring wid(const std::string& s)
{
    std::wstring w;
    for (char c : s)
        w += static_cast<wchar_t>(static_cast<unsigned char>(c));
    return w;
}
static std::string state()
{
    return "mode=" + std::to_string(_configthreadlocale(0)) + " LC_ALL=" + nar(_wsetlocale(LC_ALL, nullptr));
}
static int g_index = -1;
static void __cdecl on_invalid(const wchar_t*, const wchar_t*, const wchar_t*, unsigned, uintptr_t)
{
    std::printf("    !! invalid parameter at case %d: the CRT would end the process\n", g_index);
    std::fflush(stdout);
    TerminateProcess(GetCurrentProcess(), 7);
}
template <class F> static void in_thread(F f) { std::thread(f).join(); }

static const std::string C4 = "LC_COLLATE=C;LC_CTYPE=C;LC_MONETARY=C;LC_NUMERIC=C;";
static std::vector<std::string> parse_cases()
{
    return {
        C4 + "LC_TIME=C",                                                  // 0 baseline
        "LC_COLLATE=C;;LC_CTYPE=C;LC_MONETARY=C;LC_NUMERIC=C;LC_TIME=C",   // 1 empty segment
        C4 + "LC_TIME=C;",                                                 // 2 trailing ;
        ";" + C4 + "LC_TIME=C",                                            // 3 leading ;
        C4 + "LC_TIME=C;LC_TIME=C",                                        // 4 duplicate
        "LC_ALL=C;" + C4 + "LC_TIME=C",                                    // 5 LC_ALL=
        C4 + "LC_TIME=C;LC_ALL=C",                                         // 6 LC_ALL= at end
        "=C;" + C4 + "LC_TIME=C",                                          // 7 = first
        "=",                                                               // 8 only =
        "lc_collate=C;lc_ctype=C;lc_monetary=C;lc_numeric=C;lc_time=C",    // 9 lower case
        C4 + "LC_TIME=English_United States.1252,a=b",                     // 10 = inside a value
        C4 + "LC_TIME=",                                                   // 11 empty value at end
        "LC_COLLATE=;LC_CTYPE=C;LC_MONETARY=C;LC_NUMERIC=C;LC_TIME=C",     // 12 empty value in middle
        "LC_COLLATE=;LC_CTYPE=;LC_MONETARY=;LC_NUMERIC=;LC_TIME=",         // 13 all empty
        "LC_TIME=C;LC_NUMERIC=C;LC_MONETARY=C;LC_CTYPE=C;LC_COLLATE=C",    // 14 reversed
        "English_United States.1252,a=b",                                  // 15 plain name with =
        "LC_TIME",                                                         // 16 LC_ without =
        "LC_",                                                             // 17
        "LC_TIME;LC_CTYPE",                                                // 18
        "LC_COLLATE =C;LC_CTYPE=C;LC_MONETARY=C;LC_NUMERIC=C;LC_TIME=C",   // 19 space before =
        "LC_COLLATE= C;LC_CTYPE=C;LC_MONETARY=C;LC_NUMERIC=C;LC_TIME=C",   // 20 space after =
        C4 + "LC_TIME==C",                                                 // 21 value "=C"
        C4 + "LC_TIME=LC_TIME=C",                                          // 22 value a composite piece
        "LC_COLLATE=C;LC_CTYPE=German_Germany.1252;LC_MONETARY=C;LC_NUMERIC=C;LC_TIME=French_France.1252", // 23
        C4 + "LC_TIME=.utf8",                                              // 24 code page only
        C4 + "LC_TIME=" + std::string(129, 'x').insert(0, ".1252"),        // 25 long-ish but only .cp (len 134)
    };
}

static void parse(int start)
{
    const auto cases = parse_cases();
    for (int i = start; i < static_cast<int>(cases.size()); ++i)
    {
        g_index = i;
        const std::string& n = cases[i];
        std::printf("[%d] \"%.100s\"%s\n", i, n.c_str(), n.size() > 100 ? "..." : "");
        in_thread([&] {
            _configthreadlocale(_ENABLE_PER_THREAD_LOCALE);
            const wchar_t* r = _wsetlocale(LC_ALL, wid(n).c_str());
            std::printf("    CRT : %s\n", r ? ("-> " + nar(r)).c_str() : "NULL");
        });
        in_thread([&] {
            try
            {
                IOv2::clocale_wrapper w(n);
                std::printf("    IOv2: built, all=%s ctype_name=%s\n", nar(w.handle()->all_name.c_str()).c_str(),
                            w.ctype_name().c_str());
            }
            catch (const std::exception& e)
            {
                std::printf("    IOv2: %s\n", e.what());
            }
            std::printf("    after: %s\n", state().c_str());
        });
    }
}

static void single()
{
    const std::string comp = "LC_COLLATE=C;LC_CTYPE=German_Germany.1252;LC_MONETARY=C;LC_NUMERIC=C;LC_TIME=C";
    const std::string names[] = {comp, "LC_CTYPE=German_Germany.1252", "German_Germany.1252;x", "LC_TIME",
                                 "nb-NO", "Norwegian Bokm\xE5l_Norway.1252"};
    for (int cat : {LC_CTYPE, LC_TIME})
        for (const auto& n : names)
            in_thread([&] {
                _configthreadlocale(_ENABLE_PER_THREAD_LOCALE);
                const char* r = std::setlocale(cat, n.c_str());
                std::printf("  setlocale(%s, \"%s\") -> %s | LC_ALL now %s\n", cat == LC_CTYPE ? "LC_CTYPE" : "LC_TIME",
                            nar(n.c_str()).c_str(), nar(r).c_str(), nar(_wsetlocale(LC_ALL, nullptr)).c_str());
            });
}

static void restore()
{
    for (const wchar_t* bogus : {L"bogus", L"LC_COLLATE=bogus;LC_CTYPE=bogus;LC_MONETARY=bogus;LC_NUMERIC=bogus;LC_TIME=bogus"})
        for (bool nested : {false, true})
            in_thread([&] {
                IOv2::clocale_wrapper fr("French_France.1252");
                fr.handle()->all_name = bogus;   // a name setlocale refuses: the io_error path of clocale_use
                if (nested)
                {
                    _configthreadlocale(_ENABLE_PER_THREAD_LOCALE);
                    _wsetlocale(LC_ALL, L"German_Germany.1252");
                }
                const std::string before = state();
                try
                {
                    IOv2::clocale_user g(fr);
                    std::printf("  [%s] guard built?! %s\n", nar(bogus).c_str(), state().c_str());
                }
                catch (const IOv2::io_error& e)
                {
                    std::printf("  [%s, %s] io_error \"%s\"\n    before: %s\n    after : %s\n", nar(bogus).c_str(),
                                nested ? "nested per-thread German" : "global mode", e.what(), before.c_str(),
                                state().c_str());
                }
            });
}

static void names()
{
    const char* thread_locales[] = {nullptr, "C", "French_France.1252", "Japanese_Japan.932", ".utf8", "en-US.utf8"};
    const char* wnames[] = {"", "English_United States.1252", "ja-JP", "en-US.utf8", "nb-NO", "C"};
    for (const char* tl : thread_locales)
        in_thread([&] {
            if (tl)
            {
                _configthreadlocale(_ENABLE_PER_THREAD_LOCALE);
                if (!std::setlocale(LC_ALL, tl))
                    std::printf("  (thread locale %s refused)\n", tl);
            }
            const std::string before = state();
            std::printf("thread %s [%s] cp=%u\n", tl ? tl : "(global)", before.c_str(), ___lc_codepage_func());
            const std::string native = IOv2::detail::clocale_native_name(LC_ALL);
            std::printf("  native_name=%s  restored=%s\n", native.c_str(), state() == before ? "yes" : ("NO " + state()).c_str());
            for (const char* n : wnames)
            {
                try
                {
                    IOv2::clocale_wrapper w(n);
                    const auto* h = w.handle();
                    std::string rt;
                    try
                    {
                        IOv2::clocale_wrapper w2(w.ctype_name());
                        rt = (w2.handle()->ctype_cp == h->ctype_cp && w2.handle()->ctype_bcp47 == h->ctype_bcp47) ? "ok" : "DIFF";
                    }
                    catch (const std::exception& e)
                    {
                        rt = std::string("THROW ") + e.what();
                    }
                    std::printf("  \"%s\": ctype_name=%s cp=%u bcp=%s utf8=%d roundtrip=%s restored=%s\n", n,
                                w.ctype_name().c_str(), h->ctype_cp, nar(h->ctype_bcp47.c_str()).c_str(), w.is_utf8(),
                                rt.c_str(), state() == before ? "yes" : ("NO " + state()).c_str());
                }
                catch (const std::exception& e)
                {
                    std::printf("  \"%s\": %s\n", n, e.what());
                }
            }
        });
}


static void bcp()
{
    const wchar_t* firsts[] = {nullptr, L"C", L"French_France.1252", L"Japanese_Japan.932", L"German_Germany.1252", L""};
    const wchar_t* targets[] = {L"English_United States.1252", L"English_United Kingdom.1252", L"German_Germany.1252", L"French_France.1252", L"en-US"};
    for (const wchar_t* t : targets)
        for (const wchar_t* f : firsts)
            in_thread([&] {
                _configthreadlocale(_ENABLE_PER_THREAD_LOCALE);
                if (f)
                    _wsetlocale(LC_ALL, f);
                const wchar_t* r = _wsetlocale(LC_ALL, t);
                const wchar_t* b1 = ___lc_locale_name_func()[LC_CTYPE];
                std::string s1 = nar(b1);
                _wsetlocale(LC_ALL, t);
                std::printf("  first=%-22s target=%-28s -> %-28s ctype_bcp47=%s (again: %s)\n", f ? nar(f).c_str() : "(none)",
                            nar(t).c_str(), nar(r).c_str(), s1.c_str(), nar(___lc_locale_name_func()[LC_CTYPE]).c_str());
            });
}

int main(int argc, char** argv)
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    _set_invalid_parameter_handler(on_invalid);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    const std::string m = argc > 1 ? argv[1] : "";
    if (m == "parse")
        parse(argc > 2 ? std::atoi(argv[2]) : 0);
    else if (m == "single")
        single();
    else if (m == "restore")
        restore();
    else if (m == "names")
        names();
    else if (m == "bcp")
        bcp();
    return 0;
}
