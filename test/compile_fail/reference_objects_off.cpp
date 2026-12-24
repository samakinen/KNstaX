// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file reference_objects_off.cpp
 * @brief Must not compile: an optional interface object in a build without them
 *
 * The test that builds this passes when the compiler names the setting to turn
 * on. Do not write that name here: the compiler may quote this file.
 */

#include "knx/bau/bau.hpp"

void declareObject(knx::bau::BusAccessUnit& bau)
{
    bau.management().setReferenceInterfaceObjectTypes({knx::InterfaceObjectType::textCatalogue()});
}
