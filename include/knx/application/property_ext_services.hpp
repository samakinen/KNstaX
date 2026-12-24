// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file property_ext_services.hpp
 * @brief KNX extended property services (A_PropertyExt* / A_FunctionPropertyExt*)
 *
 * Implements 03/03/07 Application Layer v02.01.01 §3.4.3.2, §3.4.5 and §3.4.8.
 * Profiles v02.01.01 §9.1.2.3 makes these mandatory for the KNX Data Security
 * profile, which is why a Data Secure product needs them even on mask 07B0.
 *
 * These are not a wider-integer restatement of PropertyServices.  They address
 * an interface object by (object type, object instance) rather than by object
 * index, carry 12-bit property IDs, use a 16-bit start index, and answer every
 * request — including failures — with a return code from the shared KNX Error
 * Code Set.  That last point is the one that matters at commissioning time: a
 * silent refusal leaves the tool waiting.
 *
 * They answer through the same PropertyGateway as the classic PropertyServices,
 * so both service families
 * report the same property at the same index with the same datatype, size and
 * access: they describe the same object.
 */

#pragma once

#include "knx/config.hpp"
#include "knx/application/apci_services.hpp"
#include "knx/application/function_property_services.hpp"
#include "knx/application/property_services.hpp"
#include "knx/types.hpp"
#include "knx/util/inplace_function.hpp"
#include "knx/util/result.hpp"

#include <cstdint>
#include <optional>
#include <span>

namespace knx {
namespace application {

/**
 * @brief Extended property services
 *
 * Server (device) side: decodes the requests a management client sends and
 * produces the matching responses.
 */
class PropertyExtServices {
public:
    using ValueResponseCallback = util::InplaceFunction<void(
        const IndividualAddress& destination,
        APCIService service,
        const PropertyExtValueResponse& response), ::knx::config::callbackBytes(32)>;

    using DescriptionResponseCallback = util::InplaceFunction<void(
        const IndividualAddress& destination,
        const PropertyExtDescriptionResponse& response), ::knx::config::callbackBytes(32)>;

    using FunctionResponseCallback = util::InplaceFunction<void(
        const IndividualAddress& destination,
        const FunctionPropertyExtResponse& response), ::knx::config::callbackBytes(32)>;

    /// The interface objects are reached through @p access.
    explicit PropertyExtServices(const PropertyGateway& access) : _access(access) {}

    void setValueResponseCallback(ValueResponseCallback callback) {
        _valueResponseCallback = std::move(callback);
    }
    void setDescriptionResponseCallback(DescriptionResponseCallback callback) {
        _descriptionResponseCallback = std::move(callback);
    }
    void setFunctionResponseCallback(FunctionResponseCallback callback) {
        _functionResponseCallback = std::move(callback);
    }
    /// A_PropertyExtValue_Read → A_PropertyExtValue_Response
    util::Result<void> handleValueRead(const IndividualAddress& source,
                                       const PropertyExtValueRequest& request);

    /// A_PropertyExtValue_WriteCon → A_PropertyExtValue_WriteConRes.
    /// @param confirmed false for _WriteUnCon, which must not answer.
    util::Result<void> handleValueWrite(const IndividualAddress& source,
                                        const PropertyExtValueRequest& request,
                                        bool confirmed);

    /// A_PropertyExtDescription_Read → A_PropertyExtDescription_Response
    util::Result<void> handleDescriptionRead(const IndividualAddress& source,
                                             const PropertyExtDescriptionRequest& request);

    /// A_FunctionPropertyExtCommand / _State_Read → _State_Response
    util::Result<void> handleFunctionProperty(const IndividualAddress& source,
                                              const FunctionPropertyExtRequest& request,
                                              FunctionPropertyInvocation invocation);

private:
    const PropertyGateway& _access;
    ValueResponseCallback _valueResponseCallback;
    DescriptionResponseCallback _descriptionResponseCallback;
    FunctionResponseCallback _functionResponseCallback;

    void sendValueFailure(const IndividualAddress& destination,
                          APCIService service,
                          const PropertyExtValueRequest& request,
                          KnxReturnCode returnCode);
};

} // namespace application
} // namespace knx
