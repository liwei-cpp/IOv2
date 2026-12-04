// I4: I3 plus what a normal return produced: the wrapper's fields (create*, copy) or the thread's
// locale inside the guard (user), compared with the unfailed run.
// I3: the I2 sweep in one process. For each k a fresh thread (global locale mode, fresh per-thread
// state) runs the case with the k-th allocation failing; an access violation is caught with SEH in
// a frame that holds no C++ objects. Usage: i3.exe <case> [maxk]
#include "../hook.h"

#include <IOv2/common/clocale_wrapper.h>

#include <clocale>
#include <cstring>
#include <map>
#include <new>
#include <optional>
#include <string>
#include <thread>
#include <typeinfo>

using namespace IOv2;

static std::string g_case;
static char g_outcome[2048];
static void* g_crash_ret = nullptr;
static unsigned long g_crash_code = 0;
static void* g_crash_addr = nullptr;

static const std::string composite = "LC_COLLATE=C;LC_CTYPE=English_United States.1252;LC_MONETARY=C;"
                                     "LC_NUMERIC=C;LC_TIME=Japanese_Japan.932";

static void state(char* buf, std::size_t n)
{
    const wchar_t* w = _wsetlocale(LC_ALL, nullptr);
    std::snprintf(buf, n, "mode=%d LC_ALL=%ls", _configthreadlocale(0), w ? w : L"(null)");
}

// Returns allocations used when not failed. Runs with the hook armed at k (0: count only).
static void run_case(long k)
{
    std::optional<clocale_wrapper> w, target;
    std::optional<clocale_user> guard;
    if (g_case == "user" || g_case == "copy" || g_case == "assign" || g_case == "restore_nested")
        w.emplace("French_France.1252");
    if (g_case == "assign")
        target.emplace("C");
    if (g_case == "restore_nested")
    {
        _configthreadlocale(_ENABLE_PER_THREAD_LOCALE);
        _wsetlocale(LC_ALL, L"German_Germany.1252");
        guard.emplace(*w);
    }
    char before[256];
    state(before, sizeof before);
    hook_arm(k);
    const char* what = "returned";
    std::string detail;
    try
    {
        if (g_case == "enter")
        {
            detail::clocale_saved s = detail::clocale_enter_thread_mode();
            hook_disarm();
            detail::clocale_restore(s);
        }
        else if (g_case == "create" || g_case == "create_plain" || g_case == "create_empty")
        {
            w.emplace(g_case == "create" ? composite : g_case == "create_plain" ? std::string("English_United States.1252") : std::string(""));
            hook_disarm();
            const auto* h = w->handle();
            char b[400];
            std::snprintf(b, sizeof b, "{all=%ls ctype=%s cbcp=%ls colbcp=%ls tbcp=%ls cp=%u/%u/%u}", h->all_name.c_str(),
                          h->ctype_name.c_str(), h->ctype_bcp47.c_str(), h->collate_bcp47.c_str(), h->time_bcp47.c_str(),
                          h->ctype_cp, h->collate_cp, h->time_cp);
            detail = b;
        }
        else if (g_case == "user")
        {
            clocale_user g(*w);
            hook_disarm();
            const wchar_t* now = _wsetlocale(LC_ALL, nullptr);
            detail = (now && w->handle()->all_name == now) ? "{inside=wrapper's locale}" : "{inside=OTHER}";
            char b[300];
            std::snprintf(b, sizeof b, "{inside: %ls}", now ? now : L"(null)");
            if (detail == "{inside=OTHER}") detail += b;
        }
        else if (g_case == "copy")
        {
            clocale_wrapper c(*w);
            hook_disarm();
            detail = c.handle()->all_name == w->handle()->all_name ? "{copy same}" : "{copy DIFFERENT}";
        }
        else if (g_case == "assign")
            *target = *w;
        else if (g_case == "native")
        {
            const std::string n = detail::clocale_native_name(LC_ALL);
            hook_disarm();
            detail = n;
        }
        else if (g_case == "restore_nested")
            guard.reset();
    }
    catch (const std::bad_alloc&)
    {
        what = "bad_alloc";
    }
    catch (const io_error& e)
    {
        what = "io_error";
        detail = e.what();
        if (detail.size() > 40)
            detail.resize(40);
    }
    catch (const std::exception& e)
    {
        what = typeid(e).name();
    }
    const long used = hook_disarm();
    char after[256];
    state(after, sizeof after);
    std::snprintf(g_outcome, sizeof g_outcome, "%s%s%s used=%ld hit=%ld from=0x%llX | after: %s", what,
                  detail.empty() ? "" : " ", detail.c_str(), used, (long)g_failed,
                  g_fail_ret ? hook_rva(g_fail_ret) + 0x140000000ULL : 0ULL, after);
    (void)before;
}

static int filter(EXCEPTION_POINTERS* ep)
{
    g_crash_code = ep->ExceptionRecord->ExceptionCode;
    g_crash_addr = ep->ExceptionRecord->ExceptionAddress;
    g_crash_ret = *reinterpret_cast<void**>(ep->ContextRecord->Rsp);
    return EXCEPTION_EXECUTE_HANDLER;
}

// No C++ objects in this frame, so SEH may be used here.
static int guarded(long k)
{
    __try
    {
        run_case(k);
        return 0;
    }
    __except (filter(GetExceptionInformation()))
    {
        hook_disarm();
        return 1;
    }
}

int main(int argc, char** argv)
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    if (argc < 2)
        return 2;
    g_case = argv[1];
    long n = 0;
    std::thread([&] {
        guarded(0);
        n = g_count;
    }).join();
    std::printf("case %s: unfailed run: %s\n", g_case.c_str(), g_outcome);
    std::string base = g_outcome;
    const auto braces = [](const std::string& o) { auto a = o.find('{'); auto b = o.rfind('}'); return a == std::string::npos ? std::string() : o.substr(a, b - a + 1); };
    const std::string base_detail = braces(base);
    const long maxk = argc > 2 ? std::atol(argv[2]) : n + 1;
    std::map<std::string, int> tally;
    for (long k = 1; k <= maxk; ++k)
    {
        int crashed = 0;
        std::thread([&] { crashed = guarded(k); }).join();
        if (crashed)
        {
            std::printf("k=%ld CRASH 0x%08lX at 0x%llX, [rsp]=0x%llX, failed alloc from 0x%llX\n", k, g_crash_code,
                        hook_rva(g_crash_addr) + 0x140000000ULL, hook_rva(g_crash_ret) + 0x140000000ULL,
                        g_fail_ret ? hook_rva(g_fail_ret) + 0x140000000ULL : 0ULL);
            ++tally["CRASH"];
        }
        else
        {
            std::printf("k=%ld %s\n", k, g_outcome);
            std::string key = g_outcome;
            key = key.substr(0, key.find(' '));
            if (key == "returned")
            {
                const std::string d = braces(g_outcome);
                const bool after_ok = std::string(g_outcome).find("after: mode=2 LC_ALL=C") != std::string::npos
                                   || g_case == "restore_nested";
                key += (d == base_detail ? "-same" : "-DIFFERENT");
                if (!after_ok)
                    key += "-afterwrong";
            }
            else if (std::string(g_outcome).find("after: mode=2 LC_ALL=C") == std::string::npos && g_case != "restore_nested")
                key += "-afterwrong";
            ++tally[key];
        }
    }
    std::printf("summary %s:", g_case.c_str());
    for (auto& [key, c] : tally)
        std::printf(" %s=%d", key.c_str(), c);
    std::printf("\n");
    return 0;
}
