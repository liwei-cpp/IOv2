// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

// The allocations are counted by the global operator new of replaced_new.cpp.

#include "replaced_new.h"

#include <IOv2/common/prefix_tree.h>

#include <gtest/gtest.h>

#include <memory>
#include <string>

namespace
{
    using tree_type = IOv2::prefix_tree<char, int>;

    // The shapes a teardown meets: the root alone, branches over shared prefixes, and a chain of
    // nodes with one child each.
    void fill(tree_type& tree, int shape)
    {
        if (shape == 1)
        {
            tree.add("abc", 1);
            tree.add("abd", 2);
            tree.add("ab", 3);
            tree.add("x", 4);
        }
        else if (shape == 2)
            tree.add(std::string(1000, 'a'), 1);
    }
}

// Taking a tree apart used to queue its nodes in a std::vector. Its growth could fail, and under
// MSVC's iterator debugging so could its default constructor, which is noexcept: the process
// ended, even when the tree went by the unwinding from a bad_alloc of add. The queue is now
// threaded through the nodes, and no allocation is left to fail.
TEST(PrefixTreeAllocFailure, TakingATreeApartAllocatesNothing)
{
    for (int shape = 0; shape < 3; ++shape)
    {
        SCOPED_TRACE("shape " + std::to_string(shape));
        auto tree = std::make_unique<tree_type>();
        fill(*tree, shape);

        const long before = iov2_test::alloc::count();
        tree.reset();
        const long after = iov2_test::alloc::count();
        EXPECT_EQ(after, before);
    }
}
