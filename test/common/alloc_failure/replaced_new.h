// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

// Controls the global operator new that replaced_new.cpp puts in place of the library's for
// every test of this suite. Each countdown and count is the calling thread's.

#pragma once

namespace iov2_test::alloc
{
    // The n-th allocation from now throws std::bad_alloc; until then, and after disarm(),
    // allocations succeed.
    void arm(int n);
    void disarm();

    // Allocations made so far, failed ones included.
    long count();
}
