// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file security_access_policy.hpp
 * @brief KNX Access Policies for management services (03/4/1 §6.2).
 *
 * KNX Data Secure is not only a transport wrapper: a device that can be
 * secured has to *refuse* the management services that would undo that
 * security when they arrive unprotected.  Without this, the whole feature is
 * decorative — anybody on the bus can switch Data Secure off with a single
 * plain telegram and then talk to the device in the clear.
 *
 * The Access Policies are specified per communication partner (Role) and per
 * protection (none / A / A+C).  This stack does not implement configurable
 * Roles, so the policy is evaluated against the two facts the S-AL reports:
 * whether the request was secured at all, and whether it used the Tool Key
 * (which is what grants the Role "Tool").  Everything else is "Unlisted".
 */

#pragma once

#include "knx/application/apci_services.hpp"
#include "knx/types.hpp"

#include <cstdint>

namespace knx {
namespace application {

/// Interface Object Type of the Security Interface Object (03/05/01 §6.3).
inline constexpr uint16_t kSecurityInterfaceObjectType = 17u;
/// The KNXnet/IP Parameter Object, whose IP Secure properties have Access
/// Policies of their own (03/08/09 §2.3.1).
inline constexpr uint16_t kKnxNetIpParameterObjectType = 11u;

/**
 * @brief May this request touch a property of the Security Interface Object?
 *
 * 03/05/01 §6.3 gives the key tables, the Tool Key and the Security Individual
 * Address Table an Access Policy of 00C/00C and adds, for each of them, that
 * "these requirements are exclusive: other Roles, security features or
 * services shall not have access to this Property".  §1.3 states the intent
 * plainly: a device must protect keys "from any access".
 *
 * PID_SECURITY_MODE (§6.3.5) is the one property with an explicit extra
 * sentence, and it is the reason this function exists: "This Property shall
 * only be writeable using Secure Communication, regardless of its value. […]
 * Even if Security Mode is disabled, it shall only be possible to enable it by
 * using secure communication."  Hence the policy does not consult the current
 * security mode at all — a disabled device is exactly the case the sentence
 * calls out.
 *
 * @param propertyId PID within the Security Interface Object.
 * @param write      true for a write/command, false for a read/state read.
 */
[[nodiscard]] bool securityObjectAccessPermitted(uint16_t propertyId,
                                                 bool write,
                                                 bool securityModeEnabled,
                                                 const RequestSecurity& security) noexcept;

/**
 * @brief May this property be read, or described, in the current Security Mode?
 *
 * With Security Mode on, a property is readable with A+C only, except the few
 * whose policy (AN193 §2.2.4.6, 03/05/01) says otherwise: 3FF/1FF ones stay
 * readable in plain, 3FF/00C ones need the Tool Key.  A type or property the
 * standard does not define, a product's own included, follows the general rule:
 * application parameters "shall not be available in plain" (03/04/01
 * §6.2.6.3.7).  The Security Interface Object has its own rules on top, see
 * securityObjectAccessPermitted().
 */
[[nodiscard]] bool propertyReadPermitted(uint16_t objectType,
                                         uint16_t propertyId,
                                         bool securityModeEnabled,
                                         const RequestSecurity& security) noexcept;

/**
 * @brief May this management service run, given how it was secured?
 *
 * The services whose policy does not depend on the property they address.  With
 * Security Mode off the device is an ordinary plain device and all are open:
 * that is how it gets commissioned in the first place.  With it on, those that
 * reconfigure the device need the Tool Key, and reading memory or a device
 * descriptor needs A+C (3FF/0CC).
 *
 * Property reads are decided by propertyReadPermitted().  Finding a device (the
 * individual address, serial number and network parameter reads) and
 * A_Authorize_Request are open to everyone (3FF/3FF, 03/03/07 Table 11); the
 * level the latter grants does not open these services.  Group communication is
 * the Group Object Security Flags' business.
 *
 * @param securityModeEnabled PID_SECURITY_MODE of the Security Interface Object.
 */
[[nodiscard]] bool managementServicePermitted(APCIService service,
                                              bool securityModeEnabled,
                                              const RequestSecurity& security) noexcept;

} // namespace application
} // namespace knx
