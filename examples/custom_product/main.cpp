// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file main.cpp
 * @brief A pump with parts the stack does not have, and a check that it works
 *
 * Datapoint type, interface object, storage and bus driver are the product's
 * own. The program plays the rest of the bus: it sends telegrams, checks the
 * answers, restarts the device and checks what it still knows. It ends with 0
 * when everything was as expected.
 */

#include "product.hpp"
#include "pump_object.hpp"
#include "ram_storage.hpp"
#include "wire_driver.hpp"

#include "knx/platform/linux_platform.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <thread>

namespace {

using Octets = std::vector<uint8_t>;

constexpr knx::IndividualAddress kPumpAddress(1, 1, 10);
constexpr knx::GroupAddress kSwitchAddress(1, 0, 1);
constexpr knx::GroupAddress kStatusAddress(1, 0, 2);
constexpr uint16_t kTool = 0x110B;  // 1.1.11, who sends the telegrams

void check(bool ok, const char* what)
{
    std::printf("%s %s\n", ok ? "ok    " : "FAILED", what);
    if (!ok) {
        std::exit(1);
    }
}

/// A device restarts by a reset; this program has to go on.
class Platform final : public knx::platform::LinuxPlatform {
public:
    bool restartRequested{false};
    void restart() override { restartRequested = true; }
};

/// The pump, from power-up to power-down.
class Pump {
public:
    explicit Pump(Wire& wire) : _wire(wire)
    {
        auto bindings = knx::product::makeCommissionedBindings(kPumpProduct);
        bindings
            .onCommand<Port::Switch>([this](bool on) {
                _status.mode = on ? 1 : 0;
                _statusChanged = true;
            })
            .provideState<Port::Status>([this]() { return _status; })
            .addInterfaceObject(object);
        auto started = knx::product::startCommissionedProduct(
            platform, kPumpProduct, std::move(bindings),
            std::unique_ptr<knx::physical::Tp1MediumBackend>(std::make_unique<WireDriver>(wire)));
        check(started.isOk(), "the product starts");
        app = std::move(started.value());
        app->setTimeSource([this]() { return platform.millis(); });
        _status.litres = object.litres();
    }

    void loop()
    {
        app->loop();
        if (_statusChanged && app->publish<Port::Status>(_status).isOk()) {
            _statusChanged = false;
        }
    }

    void pumped(uint32_t litres)
    {
        object.addLitres(litres);
        _status.litres = object.litres();
    }

    template <typename Condition>
    bool loopUntil(Condition condition)
    {
        const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (!condition()) {
            if (std::chrono::steady_clock::now() > end) {
                return false;
            }
            loop();
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return true;
    }

    /// The next telegram from the device to @p destination, without its check octet.
    Octets expect(uint16_t destination)
    {
        Octets found;
        (void)loopUntil([&] {
            while (const auto frame = _wire.take()) {
                if (((*frame)[3] << 8 | (*frame)[4]) == destination) {
                    found.assign(frame->begin(), frame->end() - 1);
                    return true;
                }
            }
            return false;
        });
        return found;
    }

    /// A tool's request to the device itself; @return the answer from the APCI on.
    Octets request(std::initializer_list<uint8_t> apdu)
    {
        send(kPumpAddress.raw, false, apdu);
        const auto answer = expect(kTool);
        return answer.size() > 6 ? Octets(answer.begin() + 6, answer.end()) : Octets{};
    }

    void send(uint16_t destination, bool group, std::initializer_list<uint8_t> apdu)
    {
        Octets frame{0xBC,
                     kTool >> 8,
                     kTool & 0xFF,
                     static_cast<uint8_t>(destination >> 8),
                     static_cast<uint8_t>(destination & 0xFF),
                     static_cast<uint8_t>((group ? 0xE0 : 0x60) | (apdu.size() - 1))};
        frame.insert(frame.end(), apdu);
        uint8_t parity = 0xFF;
        for (const uint8_t octet : frame) {
            parity ^= octet;
        }
        frame.push_back(parity);
        _wire.put(std::move(frame));
    }

    Platform platform;
    PumpObject object;
    knx::product::CommissionedProductHandle<std::remove_const_t<decltype(kPumpProduct)>> app;

private:
    Wire& _wire;
    PumpStatus _status;
    bool _statusChanged{false};
};

/// The object's index, found as a tool finds it: by asking each for its type.
uint8_t findPumpObject(Pump& pump)
{
    for (uint8_t index = 0; index < 32; ++index) {
        const auto answer = pump.request({0x03, 0xD5, index, 1, 0x10, 0x01});  // A_PropertyValue_Read
        if (answer.size() == 8 && (answer[6] << 8 | answer[7]) == PumpObject::kType) {
            return index;
        }
    }
    check(false, "the interface object is found");
    return 0;
}

/// Switches the pump on and returns the status telegram that follows.
Octets switchOn(Pump& pump)
{
    pump.send(kSwitchAddress.raw, true, {0x00, 0x81});  // A_GroupValue_Write, on
    const auto status = pump.expect(kStatusAddress.raw);
    return status.size() > 8 ? Octets(status.begin() + 8, status.end()) : Octets{};
}

}  // namespace

int main()
{
    knx::objects::setPersistenceFactory(&RamStorage::create);
    Wire wire;

    {
        Pump pump(wire);
        // The individual address, as ETS assigns it: to the device in
        // programming mode, by broadcast (A_IndividualAddress_Write).
        pump.app->requestProgrammingMode(true);
        pump.send(0, true, {0x00, 0xC0, kPumpAddress.raw >> 8, kPumpAddress.raw & 0xFF});
        check(pump.loopUntil([&pump] { return pump.app->individualAddress() == kPumpAddress; }),
              "the individual address is assigned over the bus");
        pump.app->requestProgrammingMode(false);
        // ETS would download the group addresses; this is the shortcut for tests.
        check(pump.app->applyCommissionedGroupAddress<Port::Switch>(kSwitchAddress).isOk()
                  && pump.app->applyCommissionedGroupAddress<Port::Status>(kStatusAddress).isOk(),
              "the group addresses are set");

        pump.pumped(300);
        check(switchOn(pump) == Octets{1, 0, 0, 0x01, 0x2C}, "a command is answered with the product's own datapoint type");

        const uint8_t index = findPumpObject(pump);
        check(pump.request({0x03, 0xD7, index, 201, 0x10, 0x01, 0, 90}) == Octets{0x03, 0xD6, index, 201, 0x10, 0x01, 0, 90},
              "a tool sets a property");
        check(pump.object.serviceIntervalDays() == 90, "the object has the new value");
        check(pump.request({0x03, 0xD7, index, 202, 0x10, 0x01, 0, 0, 0, 0}) == Octets{0x03, 0xD6, index, 202, 0x00, 0x01},
              "the counter cannot be written");

        pump.send(kPumpAddress.raw, false, {0x03, 0x80});  // A_Restart
        check(pump.loopUntil([&pump] { return pump.platform.restartRequested; }), "the device restarts on request");
    }
    check(!RamStorage::memory().empty(), "the state is in the product's own storage");

    {
        Pump pump(wire);
        const uint8_t index = findPumpObject(pump);
        check(pump.request({0x03, 0xD5, index, 201, 0x10, 0x01}) == Octets{0x03, 0xD6, index, 201, 0x10, 0x01, 0, 90},
              "the property is there after the restart");
        check(pump.object.litres() == 300, "so is the counter");
        check(switchOn(pump) == Octets{1, 0, 0, 0x01, 0x2C}, "so are the addresses");

        check(pump.app->factoryReset().isOk() && pump.object.serviceIntervalDays() == PumpObject::kDefaultServiceInterval,
              "a factory reset sets the property back");
        check(pump.object.litres() == 300, "and leaves the counter");
    }
    std::puts("custom_product: everything as expected");
    return 0;
}
