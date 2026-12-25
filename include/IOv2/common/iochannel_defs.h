// SPDX-FileCopyrightText: 2026 liwei <liwei.cpp@gmail.com>
// SPDX-License-Identifier: MIT

/**
 * @file iochannel_defs.h
 * @lang{ZH}
 * 通道及通道迭代器的前向声明。
 * @endif
 * @lang{EN}
 * Forward declarations for channels and channel iterators.
 * @endif
 */

#pragma once

#include <IOv2/common/metafunctions.h>
#include <IOv2/device/device_concepts.h>

namespace IOv2
{
// Documented where they are defined: io/iochannel.h and io/iochannel_iterator.h.
template <io_device TDevice, typename TChar>
struct iochannel;

template <io_device TDevice, typename TChar>
struct ichannel;

template <io_device TDevice, typename TChar>
struct ochannel;

template <typename TChannel>
    requires (specialization_of<TChannel, iochannel> || specialization_of<TChannel, ichannel>)
class ichannel_iterator;

template <typename TChannel>
    requires (specialization_of<TChannel, iochannel> || specialization_of<TChannel, ochannel>)
class ochannel_iterator;
}
