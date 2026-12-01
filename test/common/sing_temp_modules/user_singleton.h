// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

#pragma once

// A singleton of the user's own: the common/sing_temp_modules suite and its plugin each
// construct an init of it.

#include <IOv2/common/sing_temp.h>

#include <memory>

struct user_singleton : IOv2::sing_temp<user_singleton>
{
    friend IOv2::sing_temp<user_singleton>;

    std::unique_ptr<int> owned = std::make_unique<int>(42);

private:
    user_singleton() = default;
    ~user_singleton() = default;
};
