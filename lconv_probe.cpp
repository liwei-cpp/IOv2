// Single file. Does one thread's locale work disturb another's?
//   probe <mode> [rounds] [threads]
//   own   : localeconv() in two threads under two locales: one buffer or two
//   iov2  : IOv2's numeric/monetary backends, several locales at once
//   conf  : the same through locale<char> (public interface)
//   raw   : no IOv2: POSIX newlocale + uselocale + localeconv + freelocale; Windows setlocale + localeconv
//   raw1  : raw, every thread on one locale (control)
#include <IOv2/facet/monetary.h>
#include <IOv2/facet/numeric.h>
#include <IOv2/locale/locale.h>
#include <atomic>
#include <clocale>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>
using namespace IOv2;
#if defined(_WIN32)
static const char* names[] = {"en-US", "de-DE", "fr-FR", "ja-JP", "pl-PL", "sv-SE"};
#else
static const char* names[] = {"en_US.UTF-8", "de_DE.UTF-8", "fr_FR.UTF-8", "ja_JP.UTF-8", "pl_PL.UTF-8", "sv_SE.UTF-8"};
#endif
constexpr int N = 6;
using snap = std::vector<std::string>;
static std::string s(const char* p) { return p ? p : "(null)"; }
static snap iov2(int i)
{
    clocale_wrapper l(names[i]); clocale_user u(l);
    const auto a = detail::numeric_read_punct(); const auto m = detail::monetary_read_punct();
    return {a.decimal_point, a.thousands_sep, a.grouping, m.int_curr_symbol, m.currency_symbol, m.mon_decimal_point, m.mon_thousands_sep, m.negative_sign};
}
static snap of(const lconv* c) { return {s(c->decimal_point), s(c->thousands_sep), s(c->grouping), s(c->int_curr_symbol), s(c->currency_symbol), s(c->mon_decimal_point), s(c->mon_thousands_sep), s(c->negative_sign)}; }
static snap raw(int i)
{
#if defined(_WIN32)
    _configthreadlocale(_ENABLE_PER_THREAD_LOCALE);
    if (!std::setlocale(LC_ALL, names[i])) return {"refused"};
    return of(std::localeconv());
#else
    locale_t l = newlocale(LC_ALL_MASK, names[i], nullptr);
    if (!l) return {"refused"};
    locale_t o = uselocale(l); snap r = of(std::localeconv()); uselocale(o); freelocale(l); return r;
#endif
}
#if !defined(_WIN32)
// raw with one lock around newlocale alone
static std::mutex load_lock;
static snap rawm(int i)
{
    locale_t l;
    { std::lock_guard g(load_lock); l = newlocale(LC_ALL_MASK, names[i], nullptr); }
    if (!l) return {"refused"};
    locale_t o = uselocale(l); snap r = of(std::localeconv()); uselocale(o); freelocale(l); return r;
}
// no localeconv: newlocale and freelocale alone
static snap load(int i)
{
    locale_t l = newlocale(LC_ALL_MASK, names[i], nullptr);
    if (!l) return {"refused"};
    freelocale(l); return {"ok"};
}
#else
static snap rawm(int i) { return raw(i); }
static snap load(int i) { return raw(i); }
#endif
// floats through the shared "C" locale, mixed with named locales being loaded
static snap flt(int i)
{
    static const numeric<char> f(std::make_shared<numeric_conf<char>>("C"), std::make_shared<ctype<char>>(std::make_shared<ctype_conf<char>>("C")));
    thread_local int k = 0;
    if (k++ % 8 == 0) (void)iov2(i);
    ios_base<char> ios; std::string out; f.put(std::back_inserter(out), ios, 3.25 + i);
    double d = 0; f.get(out.begin(), out.end(), ios, d);
    return {out, std::to_string(d)};
}
static snap conf(int i)
{
    const numeric_conf<char> n{std::string(names[i])}; const monetary_conf<char> m{std::string(names[i])};
    return {n.decimal_point(), n.thousands_sep(), m.decimal_point(), m.thousands_sep(), m.curr_symbol_int(), m.curr_symbol_nat()};
}
int main(int argc, char** argv)
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    const std::string_view mode = argc > 1 ? argv[1] : "own";
    const int rounds = argc > 2 ? std::atoi(argv[2]) : 20000, nt = argc > 3 ? std::atoi(argv[3]) : 8;
    if (mode == "own")
    {
        clocale_wrapper a(names[1]), b(names[0]); clocale_user u(a);
        const lconv* p = std::localeconv(); const std::string before = p->decimal_point; const lconv* q = nullptr;
        std::thread([&] { clocale_user v(b); q = std::localeconv(); }).join();
        std::printf("RESULT own buffers=%s dp %s -> %s\n", p == q ? "SHARED" : "separate", before.c_str(), p->decimal_point);
        return 0;
    }
    const auto f = mode == "iov2" ? iov2 : mode == "conf" ? conf : mode == "rawm" ? rawm : mode == "flt" ? flt : mode == "load" ? load : raw;
    snap want[N];
    for (int i = 0; i < N; ++i) { want[i] = f(i); std::printf("%s dp=[%s]\n", names[i], want[i][0].c_str()); }
    std::atomic<long> bad{0}, runs{0}; std::vector<std::thread> ts;
    for (int t = 0; t < nt; ++t)
        ts.emplace_back([&, t] {
            for (int i = 0; i < rounds; ++i)
            {
                const int j = mode == "raw1" ? 0 : (t + i) % N;
                try { ++runs; const snap g = f(j); if (g != want[j] && bad++ < 3) std::printf("%s got dp=[%s]\n", names[j], g[0].c_str()); }
                catch (const std::exception& e) { if (bad++ < 3) std::printf("%s threw %s\n", names[j], e.what()); }
            }
        });
    for (auto& t : ts) t.join();
    std::printf("RESULT %.*s runs=%ld bad=%ld\n", (int)mode.size(), mode.data(), runs.load(), bad.load());
}
