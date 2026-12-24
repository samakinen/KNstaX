// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

// cEMI L_Data, the payload of KNXnet/IP routing and tunnelling (03/06/03 §4.1.5).

#include "fuzz_support.hpp"

#include "knx/datalink/tp1_data_link_layer.hpp"
#include "knx/netip/cemi.hpp"

using knx::datalink::LDataFrame;

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    LDataFrame frame;
    uint8_t messageCode = 0;
    if (knx::netip::decodeCemiLData({data, size}, frame, messageCode).isError()) return 0;

    std::vector<uint8_t> buffer(LDataFrame::MAX_FRAME_SIZE + 16u);
    const auto encoded = knx::netip::encodeCemiLData(frame, messageCode, buffer);
    if (encoded.isError()) return 0;  // the encoder also refuses frames that are not valid to send
    buffer.resize(encoded.value());
    buffer.shrink_to_fit();
    LDataFrame again;
    uint8_t againCode = 0;
    FUZZ_CHECK(knx::netip::decodeCemiLData(buffer, again, againCode).isOk());
    FUZZ_CHECK(againCode == messageCode);
    FUZZ_CHECK(again.source.raw == frame.source.raw);
    FUZZ_CHECK(again.destination.raw == frame.destination.raw);
    FUZZ_CHECK(again.destinationType == frame.destinationType);
    FUZZ_CHECK(std::equal(again.tpdu.begin(), again.tpdu.end(), frame.tpdu.begin(), frame.tpdu.end()));
    return 0;
}
