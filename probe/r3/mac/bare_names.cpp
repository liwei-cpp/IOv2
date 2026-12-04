// Doubt 4, second round: a name without a codeset ("de_DE") gets LC_CTYPE data that decodes
// UTF-8. Are the strings IOv2's facets take from its other categories UTF-8 too? For every
// `locale -a` name: each category's link target, and the strings of that category classified
// as A (ASCII only), U (valid UTF-8 with non-ASCII) or X (not valid UTF-8).
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include <langinfo.h>
#include <locale.h>
#include <unistd.h>
#include <xlocale.h>

static int classify(const char* s)
{
    const auto* p = reinterpret_cast<const unsigned char*>(s);
    bool non_ascii = false;
    while (*p) {
        const unsigned c = *p;
        if (c < 0x80) { ++p; continue; }
        non_ascii = true;
        int n;
        unsigned min;
        if (c >= 0xC2 && c <= 0xDF) { n = 1; min = 0x80; }
        else if (c >= 0xE0 && c <= 0xEF) { n = 2; min = 0x800; }
        else if (c >= 0xF0 && c <= 0xF4) { n = 3; min = 0x10000; }
        else return 2;
        unsigned cp = c & (0x3Fu >> n);
        for (int i = 1; i <= n; ++i) {
            if ((p[i] & 0xC0) != 0x80) return 2;
            cp = (cp << 6) | (p[i] & 0x3F);
        }
        if (cp < min || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return 2;
        p += n + 1;
    }
    return non_ascii ? 1 : 0;
}

static std::string link_of(const std::string& name, const char* cat)
{
    char buf[1024];
    const std::string path = "/usr/share/locale/" + name + "/" + cat;
    const ssize_t n = readlink(path.c_str(), buf, sizeof buf - 1);
    if (n < 0) return access(path.c_str(), F_OK) == 0 ? "(file)" : "(none)";
    return std::string(buf, static_cast<size_t>(n));
}

int main()
{
    std::vector<std::string> names;
    if (FILE* f = popen("locale -a", "r")) {
        char line[256];
        while (std::fgets(line, sizeof line, f)) {
            line[std::strcspn(line, "\n")] = '\0';
            if (*line) names.emplace_back(line);
        }
        pclose(f);
    }
    const nl_item time_items[] = { D_T_FMT, D_FMT, T_FMT, T_FMT_AMPM, AM_STR, PM_STR, DAY_1, DAY_2, DAY_3, DAY_4,
        DAY_5, DAY_6, DAY_7, ABDAY_1, ABDAY_2, ABDAY_3, ABDAY_4, ABDAY_5, ABDAY_6, ABDAY_7, MON_1, MON_2, MON_3,
        MON_4, MON_5, MON_6, MON_7, MON_8, MON_9, MON_10, MON_11, MON_12, ABMON_1, ABMON_2, ABMON_3, ABMON_4,
        ABMON_5, ABMON_6, ABMON_7, ABMON_8, ABMON_9, ABMON_10, ABMON_11, ABMON_12, ERA, ERA_D_FMT, ALT_DIGITS };
    const char* cls = "AUX";
    int bare = 0, bare_x = 0, utf8_x = 0, other_x = 0;
    for (const auto& name : names) {
        locale_t loc = newlocale(LC_ALL_MASK, name.c_str(), nullptr);
        if (!loc) { std::printf("%-22s newlocale failed\n", name.c_str()); continue; }
        int t = 0, num = 0, mon = 0, msg = 0;
        for (nl_item it : time_items) t = std::max(t, classify(nl_langinfo_l(it, loc)));
        num = std::max(classify(nl_langinfo_l(RADIXCHAR, loc)), classify(nl_langinfo_l(THOUSEP, loc)));
        const lconv* lc = localeconv_l(loc);
        num = std::max({ num, classify(lc->decimal_point), classify(lc->thousands_sep) });
        mon = std::max({ classify(nl_langinfo_l(CRNCYSTR, loc)), classify(lc->currency_symbol),
            classify(lc->int_curr_symbol), classify(lc->mon_decimal_point), classify(lc->mon_thousands_sep),
            classify(lc->positive_sign), classify(lc->negative_sign) });
        msg = std::max(classify(nl_langinfo_l(YESEXPR, loc)), classify(nl_langinfo_l(NOEXPR, loc)));
        freelocale(loc);
        const bool any_x = t == 2 || num == 2 || mon == 2 || msg == 2;
        const bool is_bare = name.find('.') == std::string::npos && name != "C" && name != "POSIX";
        bare += is_bare;
        bare_x += is_bare && any_x;
        utf8_x += name.find(".UTF-8") != std::string::npos && any_x;
        other_x += !is_bare && name.find(".UTF-8") == std::string::npos && any_x;
        std::printf("%-22s time=%c %-28s numeric=%c %-28s monetary=%c %-28s messages=%c %s\n", name.c_str(),
            cls[t], link_of(name, "LC_TIME").c_str(), cls[num], link_of(name, "LC_NUMERIC").c_str(), cls[mon],
            link_of(name, "LC_MONETARY").c_str(), cls[msg], link_of(name, "LC_MESSAGES").c_str());
    }
    std::printf("summary: names=%zu bare=%d bare_with_X=%d utf8_with_X=%d other_with_X=%d\n", names.size(), bare,
        bare_x, utf8_x, other_x);
}
