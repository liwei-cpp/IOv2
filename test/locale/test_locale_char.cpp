// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

#include <IOv2/common/defs.h>
#include <IOv2/facet/collate.h>
#include <IOv2/facet/collate_details.h>
#include <IOv2/facet/ctype.h>
#include <IOv2/facet/ctype_details.h>
#include <IOv2/facet/facet_common.h>
#include <IOv2/facet/messages.h>
#include <IOv2/facet/messages_details.h>
#include <IOv2/facet/numeric.h>
#include <IOv2/facet/timeio.h>
#include <IOv2/facet/timeio_details.h>
#include <IOv2/locale/locale.h>

#include <support/exe_path.h>
#include <support/platform.h>
#include <support/platform_macros.h>
#include <support/test_child.h>

#include <gtest/gtest.h>

#include <array>
#include <barrier>
#include <clocale>
#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

namespace
{
    // A UTF-8 locale every platform has. Windows has no "C.UTF-8".
#if !IOV2_TEST_WINDOWS
    constexpr const char* kUtf8 = "C.UTF-8";
#else
    constexpr const char* kUtf8 = "en_US.UTF-8";
#endif

    // A composite facet is built by whichever of its create_rules the locale can
    // satisfy, in the order the rule lists them: collate<char> first, ctype<char>
    // only if the collate branch cannot be taken.
    struct test_ext1
    {
        using create_rules = IOv2::facet_create_rule<IOv2::collate<char>, IOv2::ctype<char>>;
        test_ext1(std::shared_ptr<IOv2::collate<char>> p_obj)
            : m_p1(std::move(p_obj))
        {}

        test_ext1(std::shared_ptr<IOv2::ctype<char>> p_obj)
            : m_p2(std::move(p_obj))
        {}

        std::shared_ptr<IOv2::collate<char>> m_p1;
        std::shared_ptr<IOv2::ctype<char>> m_p2;
    };

    // A pack is all-or-nothing: both confs must be present for this rule to fire.
    struct test_ext2
    {
        using create_rules = IOv2::facet_create_rule<IOv2::facet_create_pack<IOv2::ctype_conf<char>, IOv2::collate_conf<char>>>;

        test_ext2(std::shared_ptr<IOv2::ctype_conf<char>> p_obj1,
                  std::shared_ptr<IOv2::collate_conf<char>> p_obj2)
            : m_obj1(std::move(p_obj1))
            , m_obj2(std::move(p_obj2))
        {}

        std::shared_ptr<IOv2::ctype_conf<char>> m_obj1;
        std::shared_ptr<IOv2::collate_conf<char>> m_obj2;
    };

    // A rule whose alternatives are a single facet and a pack, so the fallback
    // branch itself depends on another composite.
    struct test_ext3
    {
        using create_rules = IOv2::facet_create_rule<IOv2::timeio_conf<char>,
                                                      IOv2::facet_create_pack<test_ext2, IOv2::numeric<char>>>;

        test_ext3(std::shared_ptr<IOv2::timeio_conf<char>> p_obj1)
            : m_obj1(std::move(p_obj1))
        {}

        test_ext3(std::shared_ptr<test_ext2> p_obj2,
                  std::shared_ptr<IOv2::numeric<char>> p_obj3)
            : m_obj2(std::move(p_obj2))
            , m_obj3(std::move(p_obj3))
        {}

        std::shared_ptr<IOv2::timeio_conf<char>> m_obj1;
        std::shared_ptr<test_ext2> m_obj2;
        std::shared_ptr<IOv2::numeric<char>> m_obj3;
    };

    // Derives from a facet the locale does hold, but declares no create_rules of
    // its own -- so nothing can synthesise it.
    struct test_ext4 : IOv2::timeio_conf<char>
    {
        using BT = IOv2::timeio_conf<char>;
        using BT::BT;
    };

    // Hold two first-time constructions at the same point so both callers miss
    // ori_facet_buf's cache before either can publish its object.
    struct synchronised_conf final : IOv2::abs_ft
    {
        explicit synchronised_conf(const std::string&)
            : abs_ft(id())
        {
            construction_gate->arrive_and_wait();
        }

        static IOv2::facet_id_t id() noexcept
        {
            return IOv2::type_id_v<synchronised_conf>();
        }

        inline static std::barrier<>* construction_gate = nullptr;
    };

    // The corresponding race at locale's derived-facet cache: both callers build
    // a candidate before either reaches the cache insertion.
    struct synchronised_composite
    {
        using create_rules = IOv2::facet_create_rule<IOv2::ctype_conf<char>>;

        explicit synchronised_composite(std::shared_ptr<IOv2::ctype_conf<char>> conf)
            : m_conf(std::move(conf))
        {
            construction_gate->arrive_and_wait();
        }

        std::shared_ptr<IOv2::ctype_conf<char>> m_conf;
        inline static std::barrier<>* construction_gate = nullptr;
    };

    constexpr std::array locale_environment = {
        "LC_ALL", "LC_CTYPE", "LC_COLLATE", "LC_MONETARY",
        "LC_NUMERIC", "LC_TIME", "LANG",
    };

    // Clears the locale variables while it lives, then puts back what was there.
    // A child started meanwhile inherits the cleared set; this process resolved
    // its own names at startup and does not see the change.
    class cleared_locale_environment
    {
    public:
        cleared_locale_environment()
        {
            for (const char* name : locale_environment)
            {
                m_saved.push_back(iov2_test::sys::env_is_set(name)
                                      ? std::optional<std::string>(iov2_test::sys::get_env(name))
                                      : std::nullopt);
                iov2_test::sys::unset_env(name);
            }
        }

        ~cleared_locale_environment()
        {
            for (std::size_t i = 0; i < locale_environment.size(); ++i)
            {
                if (m_saved[i])
                    iov2_test::sys::set_env(locale_environment[i], *m_saved[i]);
                else
                    iov2_test::sys::unset_env(locale_environment[i]);
            }
        }

        cleared_locale_environment(const cleared_locale_environment&) = delete;
        cleared_locale_environment& operator=(const cleared_locale_environment&) = delete;

    private:
        std::vector<std::optional<std::string>> m_saved;
    };

    int run_locale_environment_child(const std::string& mode)
    {
        const cleared_locale_environment cleared;
        if (mode == "all")
            iov2_test::sys::set_env("LC_ALL", kUtf8);
        else if (mode == "category")
            iov2_test::sys::set_env("LC_CTYPE", kUtf8);
        else if (mode == "lang")
            iov2_test::sys::set_env("LANG", kUtf8);
        else if (mode == "empty")
        {
            // On Windows setting a variable to "" removes it, which resolves the same.
            for (const char* name : {"LC_ALL", "LC_CTYPE", "LANG"})
                iov2_test::sys::set_env(name, "");
        }
        else if (mode == "invalid")
            iov2_test::sys::set_env("LC_ALL", "IOv2.locale.does.not.exist");
        else if (mode == "ctype-only")
            iov2_test::sys::set_env("LC_CTYPE", "UTF-8");   // macOS: LC_CTYPE is all it has

        return run_test_child("LocaleChar.InitialLocaleNamesFollowTheEnvironment", mode);
    }

    std::string resource_dir(const char* leaf)
    {
        std::filesystem::path p = exe_path();
        p = p.remove_filename() / ".." / leaf;
        return std::filesystem::canonical(p).string();
    }

    // What the C library takes for the native environment in category,
    // setlocale(category, ""), with the process locale put back after. On Windows it is the
    // user's default named as clocale_wrapper names it: the narrow name the CRT reports may
    // not read back (newer Windows reports quc as "K'iche' (Latin)_Guatemala.1252").
    std::string native_locale_name(int category)
    {
#if IOV2_TEST_WINDOWS
        (void)category;
        return IOv2::clocale_wrapper("").ctype_name();
#else
        const std::string saved = std::setlocale(LC_ALL, nullptr);
        const char* name = std::setlocale(category, "");
        std::string res = name != nullptr ? name : "C";
        std::setlocale(LC_ALL, saved.c_str());
        return res;
#endif
    }
}

TEST(LocaleChar, Traits)
{
    static_assert(std::is_nothrow_move_constructible_v<IOv2::locale<char>>);
    static_assert(std::is_nothrow_move_assignable_v<IOv2::locale<char>>);
    SUCCEED();
}

// Whether involve_msg takes a T after the encoding name. A concept, so that a call
// that does not compile is an answer rather than an error.
template <typename T>
concept involve_msg_takes = requires(const IOv2::locale<char>& l, T t) { l.involve_msg("d", "l", "zh_CN.UTF-8", t); };

// involve_msg's throw_if_fail takes a bool and nothing that merely converts to one, so
// a fourth string is a compile error rather than true.
TEST(LocaleChar, InvolveMsgTakesOnlyABoolForThrowIfFail)
{
    static_assert(involve_msg_takes<bool>);
    static_assert(!involve_msg_takes<const char*>);
    static_assert(!involve_msg_takes<int>);
    SUCCEED();
}

TEST(LocaleChar, ANamedLocaleHoldsTheConfForItsOwnCharType)
{
    auto loc = IOv2::locale<char>(kUtf8);

    EXPECT_TRUE(loc.has<IOv2::ctype_conf<char>>());
    EXPECT_TRUE(loc.get<IOv2::ctype_conf<char>>());
}

TEST(LocaleChar, AConfForAnotherCharTypeIsAbsent)
{
    auto loc = IOv2::locale<char>(kUtf8);

    EXPECT_FALSE(loc.has<IOv2::ctype_conf<wchar_t>>());
    EXPECT_FALSE(loc.get<IOv2::ctype_conf<wchar_t>>());
}

TEST(LocaleChar, RemoveDropsTheConf)
{
    auto loc = IOv2::locale<char>(kUtf8);

    auto loc_r = loc.remove<IOv2::ctype_conf<char>>();
    EXPECT_FALSE(loc_r.has<IOv2::ctype_conf<char>>());
    EXPECT_FALSE(loc_r.get<IOv2::ctype_conf<char>>());
}

TEST(LocaleChar, InvolveInstallsAConfiguredConf)
{
    auto loc = IOv2::locale<char>(kUtf8).involve(std::make_shared<IOv2::ctype_conf<char>>("zh_CN.UTF-8"));

    EXPECT_TRUE(loc.has<IOv2::ctype_conf<char>>());
}

TEST(LocaleChar, ADerivedFacetIsBuiltOnceAndCached)
{
    auto loc1 = IOv2::locale<char>("zh_CN.UTF-8");

    EXPECT_TRUE(loc1.has<IOv2::ctype<char>>());
    auto p1 = loc1.get<IOv2::ctype<char>>();
    ASSERT_TRUE(p1);

    // The second get<>() must hand back the interned object, not rebuild it.
    auto p2 = loc1.get<IOv2::ctype<char>>();
    EXPECT_EQ(p1, p2);
}

TEST(LocaleChar, RemovingTheConfRemovesTheDerivedFacet)
{
    auto loc2 = IOv2::locale<char>("zh_CN.UTF-8").remove<IOv2::ctype_conf<char>>();

    EXPECT_FALSE(loc2.has<IOv2::ctype<char>>());
    EXPECT_FALSE(loc2.get<IOv2::ctype<char>>());
}

TEST(LocaleChar, InvolvingTheConfAgainRestoresTheDerivedFacet)
{
    auto loc2 = IOv2::locale<char>("zh_CN.UTF-8").remove<IOv2::ctype_conf<char>>();
    auto loc3 = loc2.involve(std::make_shared<IOv2::ctype_conf<char>>("zh_CN.UTF-8"));

    EXPECT_TRUE(loc3.has<IOv2::ctype<char>>());
    EXPECT_TRUE(loc3.get<IOv2::ctype<char>>());
}

TEST(LocaleChar, ACompositeTakesTheFirstRuleItCanSatisfy)
{
    auto loc1 = IOv2::locale<char>("en_US.UTF-8");

    EXPECT_TRUE(loc1.has<test_ext1>());
    auto p = loc1.get<test_ext1>();
    ASSERT_TRUE(p);

    EXPECT_TRUE(p->m_p1);
    EXPECT_FALSE(p->m_p2);
}

TEST(LocaleChar, ACompositeFallsBackWhenTheFirstRuleCannotBeSatisfied)
{
    auto loc2 = IOv2::locale<char>("en_US.UTF-8").remove<IOv2::collate_conf<char>>();

    EXPECT_TRUE(loc2.has<test_ext1>());
    auto p = loc2.get<test_ext1>();
    ASSERT_TRUE(p);

    EXPECT_FALSE(p->m_p1);
    EXPECT_TRUE(p->m_p2);
}

TEST(LocaleChar, ACompositeIsBuiltFromTheLocalesOwnConfs)
{
    auto loc1 = IOv2::locale<char>("en_US.UTF-8");

    EXPECT_TRUE(loc1.has<test_ext2>());
    auto ptr2 = loc1.get<test_ext2>();
    ASSERT_TRUE(ptr2);

    EXPECT_EQ(ptr2->m_obj1, loc1.get<IOv2::ctype_conf<char>>());
    EXPECT_EQ(ptr2->m_obj2, loc1.get<IOv2::collate_conf<char>>());
}

TEST(LocaleChar, ACompositePackFailsWhenItsSecondDependencyIsMissing)
{
    auto loc = IOv2::locale<char>("en_US.UTF-8").remove<IOv2::collate_conf<char>>();

    EXPECT_FALSE(loc.has<test_ext2>());
    EXPECT_FALSE(loc.get<test_ext2>());
}

TEST(LocaleChar, ANestedRuleTakesItsSingleFacetBranchFirst)
{
    auto loc1 = IOv2::locale<char>("en_US.UTF-8");

    EXPECT_TRUE(loc1.has<test_ext3>());
    auto ptr = loc1.get<test_ext3>();
    ASSERT_TRUE(ptr);

    EXPECT_TRUE(ptr->m_obj1);
    EXPECT_EQ(ptr->m_obj1, loc1.get<IOv2::timeio_conf<char>>());
    EXPECT_FALSE(ptr->m_obj2);
    EXPECT_FALSE(ptr->m_obj3);
}

TEST(LocaleChar, ANestedRuleFallsBackToThePackOfComposites)
{
    auto loc2 = IOv2::locale<char>("en_US.UTF-8").remove<IOv2::timeio_conf<char>>();

    EXPECT_TRUE(loc2.has<test_ext3>());
    auto ptr = loc2.get<test_ext3>();
    ASSERT_TRUE(ptr);

    EXPECT_FALSE(ptr->m_obj1);
    EXPECT_TRUE(ptr->m_obj2);
    EXPECT_TRUE(ptr->m_obj3);
}

TEST(LocaleChar, RemovingOneConfLeavesTheOthersDerivable)
{
    auto loc1 = IOv2::locale<char>("en_US.UTF-8");
    auto loc2 = loc1.remove<IOv2::timeio_conf<char>>();

    EXPECT_FALSE(loc2.has<IOv2::timeio<char>>());
    EXPECT_FALSE(loc2.get<IOv2::timeio<char>>());

    EXPECT_TRUE(loc2.has<IOv2::ctype<char>>());
    EXPECT_TRUE(loc2.get<IOv2::ctype<char>>());
}

TEST(LocaleChar, AFacetWithNoCreateRuleIsNeverSynthesised)
{
    // test_ext4 derives from a conf the locale does hold, but declares no
    // create_rules of its own, so there is nothing to build it from.
    auto loc1 = IOv2::locale<char>("en_US.UTF-8");

    EXPECT_FALSE(loc1.has<test_ext4>());
    EXPECT_FALSE(loc1.get<test_ext4>());
}

TEST(LocaleChar, MessagesTranslateThroughTheBoundCatalogue)
{
    IOv2::base_ft<IOv2::messages>::bind_text_domain("messages", resource_dir("IOv2TestResources"));

    auto loc = IOv2::locale<char>("en_US.UTF-8").involve_msg("messages", "zh_CN", "zh_CN.UTF-8");
    auto msg = loc.get<IOv2::messages<char>>();
    ASSERT_TRUE(msg);

    std::string ref1 = "\xe8\xaf\xb7";               //请
    std::string ref2 = "\xe8\xb0\xa2\xe8\xb0\xa2";   //谢谢
    EXPECT_EQ(msg->translate("please"), ref1);
    EXPECT_EQ(msg->translate("thank you"), ref2);
    EXPECT_EQ(msg->translate(""), "");
    EXPECT_NE(msg->head_entry(), "");
}

TEST(LocaleChar, AMissingCatalogueLeavesEveryMessageUntranslated)
{
    // The directory above bin/ holds no catalogue, so every lookup falls back to
    // the msgid and the header entry stays empty.
    IOv2::base_ft<IOv2::messages>::bind_text_domain("messages", resource_dir("."));

    auto loc = IOv2::locale<char>("en_US.UTF-8").involve_msg("messages", "zh_CN", "zh_CN.UTF-8");
    auto msg = loc.get<IOv2::messages<char>>();
    ASSERT_TRUE(msg);

    EXPECT_EQ(msg->translate("please"), "please");
    EXPECT_EQ(msg->translate("thank you"), "thank you");
    EXPECT_EQ(msg->translate(""), "");
    EXPECT_EQ(msg->head_entry(), "");

    // A failed, non-strict load is deliberately not cached; strict mode must
    // retry the same lookup and surface the load error.
    EXPECT_THROW((void)IOv2::locale<char>("en_US.UTF-8")
                     .involve_msg("messages", "zh_CN", "zh_CN.UTF-8", true),
                 IOv2::io_error);
}

TEST(LocaleChar, HasFindsACompositeAlreadyInTheCache)
{
    // has<composite>() cache-hit fast path: populating the derived-facet cache via
    // get<>() first means the following has<>() must find it in m_facets and return
    // true without rebuilding through the ft_wrapper.
    auto loc = IOv2::locale<char>("en_US.UTF-8");
    EXPECT_TRUE(loc.get<test_ext2>());
    EXPECT_TRUE(loc.has<test_ext2>());
}

TEST(LocaleChar, InvolveRejectsAnEmptyFacetPointer)
{
    auto loc = IOv2::locale<char>("en_US.UTF-8");
    EXPECT_THROW((void)loc.involve(nullptr), IOv2::io_error);
}

TEST(LocaleChar, InitialLocaleNameRejectsAnUnresolvedCategory)
{
    // Only the five resolved LC categories are accepted; LC_ALL is not one of them.
    EXPECT_THROW((void)IOv2::initial_locale_name(LC_ALL), IOv2::io_error);
}

TEST(LocaleChar, AnIdenticalInvolveMsgHandsBackTheInternedConf)
{
    IOv2::base_ft<IOv2::messages>::bind_text_domain("messages", resource_dir("IOv2TestResources"));

    // The first involve_msg builds and interns the messages_conf; the second with an
    // identical (domain, lang, cvt) under the same bound directory must hit the cache
    // (try_get_msg's hit path, exercising msg_key equality) and hand back the very same
    // interned conf.
    auto loc1 = IOv2::locale<char>("en_US.UTF-8").involve_msg("messages", "zh_CN", "zh_CN.UTF-8");
    auto loc2 = IOv2::locale<char>("en_US.UTF-8").involve_msg("messages", "zh_CN", "zh_CN.UTF-8");

    auto c1 = loc1.get<IOv2::messages_conf<char>>();
    auto c2 = loc2.get<IOv2::messages_conf<char>>();
    ASSERT_TRUE(c1);
    ASSERT_TRUE(c2);
    EXPECT_EQ(c1, c2);
}

TEST(LocaleChar, MessagesCacheKeepsTheFirstNonNullEntryAndIgnoresNullEntries)
{
    IOv2::base_ft<IOv2::messages>::bind_text_domain("messages", resource_dir("IOv2TestResources"));

    const std::string lang = IOv2::base_ft<IOv2::messages>::filter_lang("messages", "zh_CN");
    const std::filesystem::path dirname = IOv2::base_ft<IOv2::messages>::get_dirname("messages");
    auto loc = IOv2::locale<char>("en_US.UTF-8")
                   .involve_msg("messages", "zh_CN", "zh_CN.UTF-8");
    auto interned = loc.get<IOv2::messages_conf<char>>();
    ASSERT_TRUE(interned);

    auto duplicate = std::make_shared<IOv2::messages_conf<char>>(
        "messages", lang, "zh_CN.UTF-8", dirname, true);
    ASSERT_NE(duplicate, interned);
    EXPECT_EQ(IOv2::s_ori_facet_buf.put_msg<char>(
                  duplicate, "messages", lang, dirname, "zh_CN.UTF-8"),
              interned);

    EXPECT_FALSE(IOv2::s_ori_facet_buf.put_msg<char>(
        nullptr, "unused-domain", "unused-language", "unused-directory"));
}

TEST(LocaleChar, MessagesCacheKeyDistinguishesEveryField)
{
    const IOv2::detail::msg_key key{
        .domain = "domain", .lang = "lang", .dirname = "directory", .cvt = "encoding",
    };

    EXPECT_NE(key, (IOv2::detail::msg_key{
                       .domain = "other", .lang = "lang",
                       .dirname = "directory", .cvt = "encoding"}));
    EXPECT_NE(key, (IOv2::detail::msg_key{
                       .domain = "domain", .lang = "other",
                       .dirname = "directory", .cvt = "encoding"}));
    EXPECT_NE(key, (IOv2::detail::msg_key{
                       .domain = "domain", .lang = "lang",
                       .dirname = "other", .cvt = "encoding"}));
    EXPECT_NE(key, (IOv2::detail::msg_key{
                       .domain = "domain", .lang = "lang",
                       .dirname = "directory", .cvt = "other"}));
}

TEST(LocaleChar, ConcurrentFirstBaseFacetRequestsShareTheInternedObject)
{
    std::barrier gate(2);
    synchronised_conf::construction_gate = &gate;

    std::shared_ptr<IOv2::abs_ft> first;
    std::shared_ptr<IOv2::abs_ft> second;
    std::thread first_thread([&] {
        first = IOv2::s_ori_facet_buf.try_get<synchronised_conf>("locale-cache-race");
    });
    std::thread second_thread([&] {
        second = IOv2::s_ori_facet_buf.try_get<synchronised_conf>("locale-cache-race");
    });
    first_thread.join();
    second_thread.join();
    synchronised_conf::construction_gate = nullptr;

    ASSERT_TRUE(first);
    EXPECT_EQ(first, second);
}

TEST(LocaleChar, ConcurrentFirstCompositeRequestsShareThePublishedObject)
{
    IOv2::locale<char> loc(kUtf8);
    std::barrier gate(2);
    synchronised_composite::construction_gate = &gate;

    std::shared_ptr<synchronised_composite> first;
    std::shared_ptr<synchronised_composite> second;
    std::thread first_thread([&] { first = loc.get<synchronised_composite>(); });
    std::thread second_thread([&] { second = loc.get<synchronised_composite>(); });
    first_thread.join();
    second_thread.join();
    synchronised_composite::construction_gate = nullptr;

    ASSERT_TRUE(first);
    EXPECT_EQ(first, second);
    EXPECT_EQ(first->m_conf, loc.get<IOv2::ctype_conf<char>>());
}

TEST(LocaleChar, InitialLocaleNamesFollowTheEnvironment)
{
    if (in_test_child())
    {
        const std::string mode = test_child_arg();
        const auto expect_all = [](const char* expected) {
            EXPECT_EQ(IOv2::initial_locale_name(LC_CTYPE), expected);
            EXPECT_EQ(IOv2::initial_locale_name(LC_COLLATE), expected);
            EXPECT_EQ(IOv2::initial_locale_name(LC_MONETARY), expected);
            EXPECT_EQ(IOv2::initial_locale_name(LC_NUMERIC), expected);
            EXPECT_EQ(IOv2::initial_locale_name(LC_TIME), expected);
        };

        // A category no variable names takes the native environment's default.
        const auto expect_native = [](int category) {
            EXPECT_EQ(IOv2::initial_locale_name(category), native_locale_name(category));
        };

        if (mode == "all" || mode == "lang")
            expect_all(kUtf8);
        else if (mode == "category")
        {
            EXPECT_EQ(IOv2::initial_locale_name(LC_CTYPE), kUtf8);
            expect_native(LC_COLLATE);
        }
        else if (mode == "empty")
        {
            for (int category : {LC_CTYPE, LC_COLLATE, LC_MONETARY, LC_NUMERIC, LC_TIME})
                expect_native(category);
#if IOV2_TEST_WINDOWS
            // The user's default locale: the UCRT reads no variable for it.
            EXPECT_NE(IOv2::initial_locale_name(LC_CTYPE), "C");
#else
            EXPECT_EQ(IOv2::initial_locale_name(LC_CTYPE), "C");
#endif
        }
        else if (mode == "ctype-only")
        {
            // Taken although newlocale(LC_ALL_MASK) rejects it, not dropped for "C".
            EXPECT_EQ(IOv2::initial_locale_name(LC_CTYPE), "UTF-8");
            expect_native(LC_COLLATE);
        }
        else
            expect_all("C"); // an invalid LC_ALL falls back to "C", not to the default

        if (mode == "all")
        {
            IOv2::base_ft<IOv2::messages>::bind_text_domain(
                "messages", resource_dir("IOv2TestResources"));
            auto implicit = IOv2::locale<char>(kUtf8)
                                .involve_msg("messages", "zh_CN");
            auto explicit_name = IOv2::locale<char>(kUtf8)
                                     .involve_msg("messages", "zh_CN", kUtf8);
            EXPECT_EQ(implicit.get<IOv2::messages_conf<char>>(),
                      explicit_name.get<IOv2::messages_conf<char>>());
        }
        return;
    }

    for (const char* mode : {"all", "category", "lang", "empty", "invalid"})
        EXPECT_EQ(run_locale_environment_child(mode), 0) << "child mode: " << mode;
#if IOV2_TEST_MACOS
    EXPECT_EQ(run_locale_environment_child("ctype-only"), 0) << "child mode: ctype-only";
#endif
}
