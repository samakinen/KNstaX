// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file product_interface_objects_off.cpp
 * @brief Must not compile: an interface object of the product in a build without room for one
 *
 * The test that builds this passes when the compiler names the setting to
 * raise. Do not write that name here: the compiler may quote this file.
 */

#include "knx/bau/bau.hpp"

void addObject(knx::bau::BusAccessUnit& bau, knx::objects::ProductInterfaceObject& object)
{
    (void)bau.management().addInterfaceObject(object);
}
