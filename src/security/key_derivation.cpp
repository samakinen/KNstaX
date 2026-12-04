// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

#include "knx/security/key_derivation.hpp"

#include <limits>

// Key derivation backend: mbedTLS PBKDF2-SHA256 only (KNX-compliant).
// mbedTLS 4 (TF-PSA-Crypto) has PKCS#5 only through PSA.
#include "mbedtls/version.h"
#if MBEDTLS_VERSION_MAJOR >= 4
#include <psa/crypto.h>
#else
#include "mbedtls/pkcs5.h"
#include "mbedtls/md.h"
#endif

namespace knx {
namespace security {

namespace {

#if MBEDTLS_VERSION_MAJOR >= 4

util::Result<void> pbkdf2Sha256(std::span<const uint8_t> password,
                                std::span<const uint8_t> salt,
                                uint32_t iterations,
                                std::span<uint8_t> output)
{
    if (psa_crypto_init() != PSA_SUCCESS) {
        return util::ErrorCode::OperationFailed;
    }
    // The inputs in the order PSA requires: cost, salt, password.
    psa_key_derivation_operation_t operation = PSA_KEY_DERIVATION_OPERATION_INIT;
    const bool ok = psa_key_derivation_setup(&operation, PSA_ALG_PBKDF2_HMAC(PSA_ALG_SHA_256)) == PSA_SUCCESS
        && psa_key_derivation_input_integer(&operation, PSA_KEY_DERIVATION_INPUT_COST, iterations) == PSA_SUCCESS
        && psa_key_derivation_input_bytes(&operation, PSA_KEY_DERIVATION_INPUT_SALT, salt.data(), salt.size())
               == PSA_SUCCESS
        && psa_key_derivation_input_bytes(&operation, PSA_KEY_DERIVATION_INPUT_PASSWORD, password.data(),
                                          password.size())
               == PSA_SUCCESS
        && psa_key_derivation_output_bytes(&operation, output.data(), output.size()) == PSA_SUCCESS;
    (void)psa_key_derivation_abort(&operation);
    return ok ? util::Result<void>::ok() : util::Result<void>(util::ErrorCode::OperationFailed);
}

#else

constexpr mbedtls_md_type_t kPbkdf2DigestType = MBEDTLS_MD_SHA256;

util::Result<void> pbkdf2Sha256(std::span<const uint8_t> password,
                                std::span<const uint8_t> salt,
                                uint32_t iterations,
                                std::span<uint8_t> output)
{
    if (output.size() > std::numeric_limits<uint32_t>::max()) return util::ErrorCode::InvalidParameter;

    const uint32_t outLen32 = static_cast<uint32_t>(output.size());

#ifdef ESP_PLATFORM
    const int ret = mbedtls_pkcs5_pbkdf2_hmac_ext(
        kPbkdf2DigestType,
        password.data(), password.size(),
        salt.data(), salt.size(),
        iterations,
        outLen32,
        output.data());
    if (ret != 0) {
        return util::ErrorCode::OperationFailed;
    }
    return util::Result<void>::ok();
#else
    mbedtls_md_context_t md_ctx;
    mbedtls_md_init(&md_ctx);

    const mbedtls_md_info_t* md_info = mbedtls_md_info_from_type(kPbkdf2DigestType);
    if (!md_info) {
        mbedtls_md_free(&md_ctx);
        return util::ErrorCode::OperationNotSupported;
    }

    const int setupRet = mbedtls_md_setup(&md_ctx, md_info, 1);
    if (setupRet != 0) {
        mbedtls_md_free(&md_ctx);
        return util::ErrorCode::OperationFailed;
    }

    const int ret = mbedtls_pkcs5_pbkdf2_hmac(
        &md_ctx,
        password.data(), password.size(),
        salt.data(), salt.size(),
        iterations,
        outLen32,
        output.data());

    mbedtls_md_free(&md_ctx);
    if (ret != 0) {
        return util::ErrorCode::OperationFailed;
    }
    return util::Result<void>::ok();
#endif
}

#endif // MBEDTLS_VERSION_MAJOR

} // namespace

util::Result<void> KeyDerivation::pbkdf2(std::span<const uint8_t> password,
                           std::span<const uint8_t> salt,
                           uint32_t iterations,
                           std::span<uint8_t> output) {
    return pbkdf2Sha256(password, salt, iterations, output);
}

}  // namespace security
}  // namespace knx
