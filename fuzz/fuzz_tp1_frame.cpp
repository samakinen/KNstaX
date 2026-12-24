// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

// TP1 frames as they come off the bus (03/02/02 §2.2).

#include "fuzz_support.hpp"

#include "knx/datalink/frame_codec.hpp"
#include "knx/datalink/tp1_data_link_layer.hpp"

#include <array>

using knx::datalink::FrameCodec;
using knx::datalink::LDataFrame;

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    knx::fuzz::Input input(data, size);
    // Half of the inputs get a right checksum: a fuzzer rarely finds one.
    const bool fixChecksum = (input.u8() & 1u) != 0u;
    std::vector<uint8_t> wire = input.rest();
    if (fixChecksum && !wire.empty()) {
        wire.back() = FrameCodec::calculateChecksum(std::span<const uint8_t>(wire).first(wire.size() - 1));
    }
    (void)FrameCodec::verifyChecksum(wire);

    LDataFrame frame;
    if (FrameCodec::decodeFrame(wire, frame).isError()) return 0;
    FUZZ_CHECK(frame.isValid());

    // What was accepted can be sent on, as a coupler does, and means the same.
    std::array<uint8_t, LDataFrame::MAX_FRAME_SIZE + 8u> buffer{};
    const auto encoded = FrameCodec::encodeFrame(frame, buffer);
    FUZZ_CHECK(encoded.isOk());
    LDataFrame again;
    FUZZ_CHECK(FrameCodec::decodeFrame(std::span<const uint8_t>(buffer).first(encoded.value()), again).isOk());
    FUZZ_CHECK(again.source.raw == frame.source.raw);
    FUZZ_CHECK(again.destination.raw == frame.destination.raw);
    FUZZ_CHECK(again.destinationType == frame.destinationType);
    FUZZ_CHECK(again.hopCount == frame.hopCount);
    FUZZ_CHECK(std::equal(again.tpdu.begin(), again.tpdu.end(), frame.tpdu.begin(), frame.tpdu.end()));
    return 0;
}
