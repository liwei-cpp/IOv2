// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

// The allocations fail by arm(n), from the global operator new of replaced_new.cpp.

#include "replaced_new.h"

#include <IOv2/common/stamp_input_iterator.h>
#include <IOv2/device/mem_device.h>
#include <IOv2/io/iochannel.h>
#include <IOv2/io/iochannel_iterator.h>

#include <gtest/gtest.h>

#include <new>
#include <string>

namespace
{
    using iov2_test::alloc::arm;
    using iov2_test::alloc::disarm;

    // What is left to read on a channel.
    template <typename TChannel>
    std::string rest(TChannel& channel)
    {
        std::string s;
        while (auto c = channel.bumpc())
            s += *c;
        return s;
    }
}

// The stamp over an ichannel_iterator records what it read, to put it back on rollback().
// Defaulted, its copy assignment took the other channel first and then copied the record: an
// allocation failing in that copy left the target on the other channel with part of the other
// record, and what it had read from its own channel was lost. Each allocation of the
// assignment fails in turn; a failed assignment leaves the target as it was.
TEST(StampInputIteratorAllocFailure, ACopyAssignmentThatFailsLeavesTheTargetAsItWas)
{
    const long allocations_before = iov2_test::alloc::count();
    int failures = 0;
    bool assigned = false;
    for (int n = 1; !assigned && n <= 64; ++n)
    {
        SCOPED_TRACE("allocation #" + std::to_string(n) + " fails");
        IOv2::mem_device dev_a("abcdef");
        IOv2::mem_device dev_b("uvwxyz");
        IOv2::ichannel chan_a(dev_a);
        IOv2::ichannel chan_b(dev_b);
        IOv2::stamp_input_iterator a(IOv2::ichannel_iterator{chan_a});
        IOv2::stamp_input_iterator b(IOv2::ichannel_iterator{chan_b});
        ++a; ++a;               // "ab" read from A
        ++b; ++b; ++b; ++b;     // "uvwx" read from B

        arm(n);
        try
        {
            a = b;
            disarm();
            assigned = true;
            // a now stands for B's reading: rolling it back puts "uvwx" back on B.
            a.rollback();
            EXPECT_EQ(rest(chan_a), "cdef");
            EXPECT_EQ(rest(chan_b), "uvwxyz");
        }
        catch (const std::bad_alloc&)
        {
            disarm();
            ++failures;
            // a still stands for A's reading.
            a.rollback();
            EXPECT_EQ(rest(chan_a), "abcdef");
            EXPECT_EQ(rest(chan_b), "yz");
        }
    }
    ASSERT_TRUE(assigned);
    // Under Valgrind, its own operator new replaces this suite's, so nothing is counted and
    // nothing can be made to fail: the loop above then tested the plain assignment alone.
    if (iov2_test::alloc::count() == allocations_before)
        GTEST_SKIP() << "the suite's operator new is not in use (Valgrind replaces it)";
    EXPECT_GT(failures, 0);   // the copy allocates, so some allocation was made to fail
}
