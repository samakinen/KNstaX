# KNstaX Product Authoring Guide

This guide describes how to define, build, and start a KNX endpoint product in KNstaX.

For normal KNX devices, KNstaX has one canonical authoring path:
`startCommissionedProduct(...)` from `include/knx/product/commissioned_product.hpp`.
Other lower-level surfaces are advanced-only and are not the recommended path
for ETS-commissioned product firmware.

---

> Does the device need something the stack does not have: a datapoint type, an
> interface object, a storage chip, a transceiver? None of these takes a change
> to the stack. [`examples/custom_product`](../../examples/custom_product/) has
> one of each.

## Architecture Overview

The product layer has two tiers.

**Tier 1 — Product-definition layer**

Owns the typed model of ports, DPTs, keys, persistence intent, and export
metadata. This is the single source of truth for what a product is. Start here
for every new product.

Headers:
- `include/knx/product/endpoint_definition.hpp`
- `include/knx/product/endpoint_semantics.hpp`
- `include/knx/product/endpoint_export.hpp`
- Umbrella: `include/knx/product/endpoint.hpp`

**Tier 2 — Runtime layer**

Assembles the KNX stack from a product definition and a transport, wires ETS
commissioning, parameter delivery, and persistence, and returns a running
`CommissionedProductRuntime`. This is the intended authoring surface for all
new products.

Headers:
- `include/knx/product/commissioned_product.hpp`
- `include/knx/product/commissioned_product_expert.hpp` (test and demo use only)

---

## What Each Tier Gives You

### Product-definition layer

- Typed logical port IDs checked at compile time.
- Unique logical ID enforcement via `static_assert`.
- DPT, direction, readability, writability, transmit behavior, and persistence
  expressed once in the definition.
- Display name and key captured alongside type — the same definition drives both
  the embedded runtime and the ETS catalog exporter.
- Composable semantic helpers in `endpoint_semantics.hpp` for common signal
  types (switch, percent, temperature, HVAC mode, RGB, and others).
- `makeEndpointDefinition(...)` plus `makeEndpointExportDescriptor(...)` give the
  natural path to ETS catalogue generation.

See `examples/esp_idf_switch/main/product.hpp` for the intended shape: one
`constexpr` definition shared by both the firmware binary and the export build
target; the host build's `tp1_switch_ets_knxprod` target exports from it.

### Runtime layer

`commissioned_product.hpp` provides:

- `makeCommissionedProduct(...)` — wraps an endpoint definition into one compiled
  object; `makeCommissionedProduct<kParameters>(...)` also names the product's
  parameter layout.
- `makeCommissionedBindings(...)` — a fluent builder for all firmware callbacks:
  `onCommand`, `onStateWrite`, `provideState`, `onParametersChanged`,
  `onProgrammingModeChanged`, `onLifecycleChanged`, `onFactoryReset`, `onFault`.

  A binding is stored as a two-word entry, and only for the ports that can
  use it: command handlers for ports that accept bus writes, state-write
  handlers for those that also have a state (readable ports that accept
  writes, such as a state in/out port), state providers for readable ports.
  Registering a handler a port cannot use (`onCommand` on a read-only state
  port, `onStateWrite` on a command port, `provideState` on a port that is not
  readable) is a compile-time error.

  A callable that is trivially copyable and no larger than a pointer (a
  captureless lambda, a function pointer, a lambda capturing one pointer,
  reference or integer) is stored inside the entry and costs no memory beyond
  it. A larger or non-trivial capture (a `std::string`, a `std::shared_ptr`,
  several references) is allocated on the heap, which is the default. Pass a
  non-zero capacity to forbid the heap altogether; the number is then the
  maximum capture size in bytes:

  ```cpp
  makeCommissionedBindings<8>(kMyProduct)   // no heap; pointer-sized captures only
      .onCommand<Port::Relay>([](bool v) { gpio_set(PIN, v); })
      .provideState<Port::Relay>([]() -> bool { return gpio_read(PIN); });
  ```

  A compile-time error is emitted for any callable that does not fit inline or
  is larger than N bytes. The inline limit is `sizeof(void*)`, so 4 bytes on a
  Cortex-M: capture a pointer to the state the handler needs rather than the
  state itself. The bindings are move-only.

- `CommissionedProductRuntime::compiledEndpoint()` (and
  `EndpointRuntime::compiledDefinition()`) build the compiled definition, the
  runtime and export descriptors with the port keys and display names, on demand
  and return it **by value**. The runtime does not keep a copy; the port table it
  works from is read-only data and carries no strings. Bind the result with
  `const auto compiled = app.compiledEndpoint();` (or `const auto&`, which keeps
  the temporary alive) and use it for diagnostics, such as logging the ports a
  project left unlinked. `EndpointRuntime::identity()` returns the product
  identity without building anything.

  Publishes and read responses requested before the stack has started are queued
  and sent when it starts. The queue is twice the port count by default; the
  `KNX_PENDING_ACTION_CAPACITY` option (Kconfig, menu Capacities) sets a smaller
  fixed size, 8 in the `tp1-small` profile. A request made with the queue full
  fails with `QueueFull`.

  The communication objects are one table, allocated once at start from the port
  table: 12 bytes per port on a 32-bit target plus the datapoint's value bytes.
  Their datapoint types are read from the port table in flash.
  The product API does not change. In a profile that sets
  `KNX_CALLBACK_CAPTURE_BYTES` (8 in `tp1-small` and `tp1-standard`), the stack's
  own callbacks keep only that many bytes of capture; the bindings you register
  are not affected (`BindingCapacity` sizes those).

- `startCommissionedProduct(...)` — assembles the stack, wires persistence and
  management, and returns a `CommissionedProductRuntime`.
- `DeviceLifecycleState` — a three-state enum (`Uncommissioned`, `Commissioning`,
  `Operational`) that removes the need for manual individual-address arithmetic
  in firmware loops.
- KNX-state persistence namespace derived automatically from `ProductIdentity`
  and `PersistencePolicy`, with an override path in `CommissionedProductOptions`.

**CO-table size** is fixed at compile time by `kPortCount` — the number of ports
in the endpoint definition. There is no API to add communication objects beyond
the definition, so table overflow is impossible by construction.
`CommissionedProductRuntime::kPortCount` and `registeredGroupObjectCount()` expose
this as a verifiable invariant.

**ETS parameter delivery**: the parameters are one image, a byte array of
exactly the layout's size that the runtime owns. ETS writes into it with
`A_Memory_Write`; at `LoadCompleted` the stack checks every value against its
declared bounds, stores the image with the layout's fingerprint, and calls
`onParametersChanged` with a view over the new values. `parameters()` gives the
same view at any time; reading a parameter is a load at a constant offset.
`expert::loadParameterImage` takes the same path in tests and demos.

---

## Authoring A New Product — Step by Step

**1. Define a logical port enum.**

Use a `uint16_t` underlying type. Values are logical identifiers, not runtime
slot indices; they do not need to be sequential.

```cpp
enum class SwitchPort : uint16_t {
    RelayCommand = 0,
    RelayState   = 1,
};
```

**2. Build the endpoint definition.**

Use semantic helpers from `endpoint_semantics.hpp` where they fit. Use raw
`CommandPort`, `StatePort`, or `StateInOutPort` for types not covered by helpers.

```cpp
constexpr auto kSwitchProduct = makeCommissionedProduct(
    makeEndpointDefinition<
        SwitchPort,
        semantics::SwitchCommand<SwitchPort::RelayCommand, "relay_command", "Relay Command">,
        semantics::SwitchState  <SwitchPort::RelayState,   "relay_state",   "Relay State">>(
        ProductIdentity{
            .productKey         = "my_switch",
            .productDisplayName = "My Switch",
            .manufacturerId     = ManufacturerId(0x00FA),
            .medium             = endpoint::Medium::TP1,
            .applicationNumber  = 1,
            .applicationVersion = 1,
            .firmwareRevision   = 1,
            .maxApduLength      = 254,
        },
        PersistencePolicy{
            .namespacePrefix = "my_switch",
            .schemaVersion   = 1,
            .persistKnxState = true,
        }));
```

Put this `constexpr` in its own header (e.g. `product.hpp`) with no hardware
or platform dependencies so the same object can be used by the firmware binary
and the ETS export build target.

**3. Add parameters if needed (optional).**

```cpp
enum class SwitchParam : uint8_t { DefaultState, OffDelayS };

inline constexpr auto kSwitchParameters = params::parameterLayout(params::parameterBlock<SwitchParam>(
    {.key = "switch", .name = "Switch"},
    params::param<SwitchParam::DefaultState, bool>({.name = "State after start"}),
    params::param<SwitchParam::OffDelayS, uint16_t>(
        {.name = "Switch-off delay", .def = 0, .min = 0, .max = 3600, .unit = "s"})));

constexpr auto kSwitchProduct = makeCommissionedProduct<kSwitchParameters>(
    makeEndpointDefinition<...>(...));
```

The firmware reads them through a view, once after start and again when ETS
has downloaded new ones:

```cpp
bindings.onParametersChanged([](params::ViewFor<kSwitchParameters> p) {
    g_offDelayS = p.block<SwitchParam>().get<SwitchParam::OffDelayS>();
});
// ... after startCommissionedProduct():
g_offDelayS = app->parameters().block<SwitchParam>().get<SwitchParam::OffDelayS>();
```

A product with several identical channels declares the channel's block once
and repeats it: `params::repeat<8>(kInputBlock)`, read with
`parameters().block<In>(channel)`. `setParameter<Id>(value)` changes a
parameter from the device itself. The [ETS export guide](ets_export_guide.md)
describes options, conditions and sections.

**4. Build the bindings and start the product.**

```cpp
auto result = startCommissionedProduct(
    platform,
    kSwitchProduct,
    makeCommissionedBindings(kSwitchProduct)
        .onCommand<SwitchPort::RelayCommand>([&](bool on) {
            relayOn = on;
            relayDirty = true;
        })
        .provideState<SwitchPort::RelayState>([&]() {
            return relayOn;
        })
        .onLifecycleChanged([](DeviceLifecycleState s) {
            // drive a status LED or indicator here
        })
        .onFault([](FaultInfo f) {
            // log or signal fault
        }),
    std::unique_ptr<physical::Tp1MediumBackend>(new physical::NullTp1MediumBackend()));

if (result.isError()) return 1;

// A CommissionedProductHandle<> — a unique_ptr owning the runtime. The runtime
// carries the endpoint and parameter state inline and is far too large to
// return by value through an MCU task's stack frame, so it is built directly
// on the heap. The product model stays entirely compile-time either way.
auto app = std::move(result.value());
```

The last argument to `startCommissionedProduct` accepts any of:
- `std::unique_ptr<physical::Tp1MediumBackend>` — TP1 medium backend
- `std::unique_ptr<physical::Tp1MacPhysical>` — TP1 MAC physical
- `std::unique_ptr<physical::IpTunnelingPhysical>` — KNXnet/IP tunneling
- `std::unique_ptr<physical::IpRoutingPhysical>` — KNXnet/IP routing

**On a small part, keep the product in static storage.** The linker then
counts its RAM, so a product that does not fit fails to link and not in the
field, and the code that would take the device apart is left out:

```cpp
static knx::objects::FlashLogPersistence persistence(flashLog);
static CommissionedProductStorage<decltype(kSwitchProduct)> storage;
static physical::TpUartMediumBackend backend(uartHal, platform);

knx::objects::lendPersistence(&persistence);
auto result = startCommissionedProduct(storage, platform, kSwitchProduct,
                                       std::move(bindings), backend);
if (result.isError()) restart();
auto* const app = result.value();
```

The product, the bus driver and the storage backend stay yours and must
outlive each other in that order; on a device they never go away. The storage
takes one start: after a failed one, restart the device. The medium argument
may also be any of those above, and options such as the factory Tool Key
follow it as `CommissionedProductOptions`. `ports/gd32f1/example` is a
complete firmware built this way.

**5. Drive the runtime and publish state.**

```cpp
knx::product::SendingGate gate(platform.millis(), startDelayMs);  // below
for (;;) {
    app->loop();

    const auto step = gate.update(platform.millis(),
                                  app->lifecycleState() == DeviceLifecycleState::Operational);
    if (step.becameOperational) {
        app->forEachUnlinkedTransmitObject([](auto, uint16_t number, std::string_view name) {
            log("object %u %.*s has no group address", number, int(name.size()), name.data());
        });
    }
    if (step.firstSinceStart) relayDirty = true;  // the one-off sends after a start
    if (relayDirty && gate.sending()) {
        relayDirty = false;
        (void)app->publish<SwitchPort::RelayState>(relayOn);
    }

    serviceProgrammingControls(*app, controls, platform.millis());  // below
    platform.delay(5);
}
```

**When the device sends.** `knx::product::SendingGate`
(`knx/product/sending_gate.hpp`) holds the device's own telegrams until it is
Operational and a delay after the start is over: an ETS parameter ("delay
after bus voltage recovery"), a random one, or both, so a bus-wide power-up
does not make every device send at once. It reports when the device becomes
Operational (when the association table is the project's, and the time to
report the objects the project left unlinked with
`forEachUnlinkedTransmitObject()`), when sending starts or resumes after
programming mode, and the first start of sending since the start, for the
one-off sends.

**Bus power failure.** On a TP1 medium with a bus power signal (TP-UART2
`SAVE`, STKNX `KNX_OK`), the stack saves the Data Secure replay state by
itself when the loss is debounced, and wakes the owner through the work
available callback. A product with an earlier warning, such as the power-fail
interrupt (`setPowerFailIsrHandler()`), may call `requestPowerFailSave()`
from it as well, to gain the debounce time.

**The programming button and LED.** Every product uses
`knx::product::ProgrammingControls` (`knx/product/programming_controls.hpp`),
so that every KNstaX device behaves the same:

| Gesture | Effect |
|---|---|
| Press and release (before 10 s) | Programming mode on, or off if it was on |
| Hold 10 s | LED flashes fast (5 Hz): factory reset armed |
| ... and release within 5 s | Factory reset |
| ... or keep holding past 15 s | Disarmed; releasing does nothing |
| Programming mode on for 15 min | Programming mode off, whoever turned it on |

The LED, by priority: the fast flash of an armed factory reset; a slow blink
(1 Hz) while the product identifies itself; steady on in programming mode;
otherwise the product's own indication. A button held down when the device
starts is ignored until released. The class is pure logic: the firmware
samples the button, applies the event, and drives the LED:

```cpp
template <typename App>
void serviceProgrammingControls(App& app, ProgrammingControls& controls, uint32_t nowMs)
{
    switch (controls.update(buttonPressed(), app.isProgrammingModeActive(), nowMs)) {
        case ProgrammingControlsEvent::EnterProgrammingMode:    app.requestProgrammingMode(true); break;
        case ProgrammingControlsEvent::LeaveProgrammingMode:
        case ProgrammingControlsEvent::ProgrammingModeTimedOut: app.requestProgrammingMode(false); break;
        case ProgrammingControlsEvent::FactoryReset:            (void)app.factoryReset(); break;  // restarts
        default: break;
    }
    setLed(controls.ledOn(nowMs));
}
```

Programming mode is set, never toggled: ETS turns it off over the bus as well,
and a toggle applied after that would turn it back on.

**Factory reset.** `app->factoryReset()` is the Master Reset ETS does with
Erase Code 02h, then a restart through the platform. Use it rather than
erasing the product's storage, which would also lose what a Master Reset
keeps, the Data Secure sending sequence number above all. What the product
keeps outside the stack goes back to ex-factory in its `onFactoryReset`
binding, which every factory reset reaches before the restart: the device's
own, and ETS's Master Reset with Erase Code 02h or 07h.

```cpp
bindings.onFactoryReset([]() { eraseOutputStates(); });
```

A record of the product's own in the same store (an actuator's output states,
say) takes a key from
`InterfaceObjectManager::kProductKeyIdFirst`..`kProductKeyIdLast`, which the
stack never uses.

**6. Keep commissioning data out of normal firmware paths.**

Group addresses are written by ETS and restored automatically from persistence.
Firmware should not contain hardcoded group address bindings in the normal start
path. Only put `applyCommissionedGroupAddress(...)` calls in explicit smoke-test
or demo helpers, clearly labeled as non-production.

---

## Transport Options

`startCommissionedProduct(...)` is transport-neutral. Pass the appropriate
transport object as the last argument:

| Transport | When to use |
|---|---|
| `Tp1MediumBackend` | Most embedded TP1 products |
| `Tp1MacPhysical` | TP1 with direct MAC access |
| `IpTunnelingPhysical` | KNXnet/IP tunneling (e.g. ETS-over-IP connection) |
| `IpRoutingPhysical` | KNXnet/IP routing (IP backbone) |

---

## Bounded Storage for Embedded Targets

On constrained embedded targets where heap allocation must be avoided, pass a
capacity to `makeCommissionedBindings`:

```cpp
makeCommissionedBindings<8>(kMyProduct)
```

The number is the maximum capture size in bytes of a binding, and with it the
bindings never allocate. A callable has to be trivially copyable and fit in a
pointer (`sizeof(void*)`, 4 bytes on a Cortex-M); the compiler emits a
`static_assert` failure for any other. With the default capacity of 0 the same
callables are stored inline and larger ones go to the heap.

The CO-table size is bounded at compile time by the number of ports in the
definition — it is impossible to register more communication objects than the
definition declares.

---

## Choosing Port Types

| Signal | Helper | Raw type |
|---|---|---|
| Boolean command (switch on/off) | `semantics::SwitchCommand<>` | `CommandPort<Id, Key, Name, application::dpt::Switch>` |
| Boolean state (readable) | `semantics::SwitchState<>` | `StatePort<Id, Key, Name, application::dpt::Switch>` |
| Percentage (DPT 5.001, `value::Scaling::of(50)` is 50 %) | `semantics::PercentCommand<>` / `semantics::PercentState<>` | — |
| Temperature (DPT 9.001) | `semantics::TemperatureState<>` / `semantics::TemperatureStateInOut<>` | — |
| HVAC mode | `semantics::HvacModeStateInOut<>` | — |
| RGB colour | `semantics::RgbColorCommand<>` / `semantics::RgbColorState<>` | — |
| Bidirectional state | — | `StateInOutPort<Id, Key, Name, Dpt>` |

A port names its datapoint type once, and the type of the value its handlers
and `publish<Id>()` use follows from it: `bool` for `dpt::Switch`, `float` for
`dpt::ValueTemp`, `value::ColourRGBW` for `dpt::ColourRGBW`.

### Finding a datapoint type

Every type of the standard is there under the standard's name, without `DPT_`
and the underscores: what ETS and the standard call `DPT_HVACMode` (20.102) is
`dpt::HVACMode`, and its value is `value::HVACMode`. A type that no port names
is not in the firmware. The list with numbers and units is
`include/knx/application/dpt_catalog.inc`; the values are in
`include/knx/application/dpt_values.hpp`.

```cpp
publish<Port::Level>(value::Scaling::of(50));               // 50 %, 80h on the bus
publish<Port::Mode>(value::HVACMode::Comfort);
publish<Port::Name>("Kitchen");                             // dpt::String88591
publish<Port::Clock>({value::DayOfWeek::Monday, 12, 30, 0});  // dpt::TimeOfDay

.onCommand<Port::Level>([](value::Scaling level) { setDimmer(level.to()); })  // 0…100
```

A number whose step on the bus is not its unit is a type of its own, so that
50 % cannot be sent as 50 steps of 1/255: `of()` takes units, `to()` gives them
back, `raw()` and `fromRaw()` are the octets. When no sub-type fits, the main
types in general are `dpt::Unsigned8`, `dpt::Float16` and so on.

### A datapoint type the catalogue does not have

A datapoint type is a codec and two numbers, and the product's own have the same
standing as the standard's. No change to the stack is needed.

A sub-type with the layout of a known main type is one line:

```cpp
using MyScale = application::DptType<application::Dpt5, 5, 60001>;
```

A layout of its own is a list of fields (`dpt_fields.hpp`), most significant bit
first:

```cpp
struct PumpStatus {
    uint8_t mode{0};
    bool running{false};
    uint32_t litres{0};
    // As the standard would write it: U4r3B1U32.
    using Layout = DptFields<PumpStatus, Field<&PumpStatus::mode, 4>, Reserved<3>,
                             Flag<&PumpStatus::running>, Field<&PumpStatus::litres, 32>>;
};
using PumpStatusDpt = application::DptType<PumpStatus::Layout, 60001, 1>;

using StatusPort = StatePort<Port::Status, "status", "Status", PumpStatusDpt>;
```

- Main and sub numbers from 60 000 are the manufacturer's (03/07/02 §1.2).
- A field can have a range, `Field<&PumpStatus::mode, 4, 0, 5>`. `publish()`
  returns `InvalidParameter` for a value outside it, a state provider's value is
  then not sent, and for such a value from the bus the handler is not called.
- Any type with `Value`, `kFormat`, `encode()` and `decode()` is a codec too, for
  a layout that fields cannot describe; see `dpt.hpp`.
- For a type that is a number, name how it reads, e.g.
  `kFormat{32, DptNumeric::Signed}`: the change threshold of a transmit policy
  then works on it. Otherwise any difference counts as a change.
- The type may be up to `KNX_MAX_GROUP_OBJECT_PAYLOAD_BYTES` wide; a port of a
  wider one does not compile.
- The ETS product file gets the size and the numbers from the type.

---

## Interface objects of your own

Group objects are for the installation. For settings, counters and commands that
belong to a tool (a DCA, a service program, your production line), a product adds
interface objects. Management clients read and write their properties with the
same services as those of the standard's objects.

```cpp
class Meter final : public objects::ProductInterfaceObject {
public:
    uint16_t limit{100};
    uint32_t total{0};

    void count(uint32_t amount) { total += amount; persistedValueChanged(); }

    InterfaceObjectType objectType() const override { return InterfaceObjectType(50001); }
    objects::KernelBinding kernelBinding() const override {
        return {kProperties.data(), kProperties.size(), {const_cast<Meter*>(this)}};
    }
    uint8_t persistenceSlot() const override { return 0; }
    void onMasterReset(application::EraseCode code) override;   // set back limit and total

private:
    static const std::array<objects::PropertyHandler, 3> kProperties;
};

constexpr objects::ScalarPropertyData<Meter, uint16_t> kLimit{
    [](const Meter& m) { return util::Result<uint16_t>(m.limit); },
    [](Meter& m, const uint16_t& v) { m.limit = v; return util::Result<void>::ok(); }};
// kTotal in the same way

constexpr std::array<objects::PropertyHandler, 3> Meter::kProperties{
    objects::objectTypeProperty<50001>(),
    objects::persistedProperty(objects::ScalarProperty<Meter, uint16_t>::make(
        static_cast<application::PropertyID>(201), application::PropertyDataType::UnsignedInt,
        objects::PropertyCapability::ReadWrite, &kLimit)),
    objects::persistedProperty(objects::ScalarProperty<Meter, uint32_t>::make(
        static_cast<application::PropertyID>(202), application::PropertyDataType::UnsignedLong,
        objects::PropertyCapability::ReadWrite, &kTotal), objects::PropertyCapability::ReadOnly),
};

Meter meter;                          // must outlive the product
bindings.addInterfaceObject(meter);   // makeCommissionedBindings(...), before the start
```

- Object types from 50 001 and property identifiers from 201 are the
  manufacturer's. The first property is `objectTypeProperty`.
- A mistake in the declaration (a type or slot that is not allowed, a table
  without `objectTypeProperty`) makes the start fail, and the log says why.
- Two objects of one type are its instances 1 and 2, in the order added.
- `CONFIG_KNX_PRODUCT_INTERFACE_OBJECTS` is how many the product may add. The
  `tp1-*` profiles have 0, and the call then does not compile and says so.
- `persistedProperty()` stores the value with the device's configuration.
  `persistenceSlot()` (0 to 15) is where: unique in the product, and never to be
  changed or reused, like a parameter's offset. `limit` above can be written over
  the bus, `total` only read; both are stored.
- An object with persisted properties overrides `onMasterReset()`. The stack does
  not know the values it started with, so what the object does not set back
  survives a factory reset.
- `withAccessLevels(property, read, write)` limits who may use a property on a
  device with A_Authorize keys. With Data Secure active, writing needs the Tool Key
  and reading does not: give a secret no read direction.
- `FunctionProperty::make(id)` declares a command; the object runs it in
  `invokeFunctionProperty()`.
- `datapointType()` names the Datapoint Type of a property for tools that show it.
- Everything is called from the context that calls `loop()`. Call
  `persistedValueChanged()` from there too.

---

## In-Repo References

**Working examples:**

- `examples/esp_idf_switch/` — `main/product.hpp` + `main/main.cpp`, the
  canonical shape on real hardware
- `examples/esp_idf_temperature_sensor/`, `examples/esp_idf_low_power_sensor/`
- `examples/tp1_thermostat/main.cpp` — the richest parameter schema in the tree
- `examples/tp1_line_coupler/` — the same authoring path with `CouplerOptions`

See [`../../examples/README.md`](../../examples/README.md) for what each one is for.

**Unit tests:**

- `test/unit/test_product_commissioned_surface.cpp`
- `test/unit/test_product_endpoint_public_surface.cpp`
- `test/unit/test_product_endpoint_semantics.cpp`
- `test/unit/test_product_endpoint_policies.cpp`

**Conformance evidence:**

- `test/conformance/test_conformance_evidence_commissioned.cpp` — CE-2cp through CE-11cp

**DPT reference:**

- `include/knx/application/dpt_catalog.inc` — the catalogue itself, one line per
  sub-type, and the source both the runtime codecs and the exporter read
- `include/knx/product/endpoint_semantics.hpp` — the named helpers, which pick
  the KNX-standard sub-type for each signal so you do not have to

## Port modifiers

Two KNX communication flags are per-object policy that only a minority of ports
want, so they are not parameters on every semantic alias. Reach them with the
transformers instead:

```cpp
// Refresh this object from the bus after a reset (KNX flag I).
semantics::ReadOnInit<semantics::TemperatureStateInOut<Port::Setpoint, "setpoint">>

// Send this object's telegrams at raised priority.
semantics::WithPriority<semantics::AlarmState<Port::Alarm, "alarm">, Priority::Urgent>

// They compose.
semantics::WithPriority<
    semantics::ReadOnInit<semantics::SwitchStateInOut<Port::Mode, "mode">>,
    Priority::Urgent>
```

Both carry through to the runtime *and* to the generated `.knxprod`, so what
ETS shows is what the device does. They are defaults: the flags and the
priority an integrator sets in ETS replace them at the download.

Use them sparingly, in both cases for the same reason — they cost bus capacity
that every other device on the line shares:

- **`ReadOnInit`** makes the device issue `A_GroupValue_Read` after reset. The
  answer reaches the port's handler (`onCommand`, `onStateWrite`) like a write.
  KNX 03/05/01 §4.12.5.2.4.1.3 explicitly warns against enabling it by default,
  because a whole-installation power-up turns into a read storm. It earns its
  keep on values the device cannot derive locally — a setpoint or operating mode
  owned by another device — not on sensor outputs the device produces itself.
- **`WithPriority`** raises a port above the `Priority::Low` default that is
  correct for routine sensor traffic. A device that sends everything at Urgent
  degrades the line for everyone.

## Group object memory

A communication object costs 12 bytes, plus its value in the group object
table's shared value pool: as many octets as its datapoint type needs (one for
a DPT 1 switch, two for a DPT 9 temperature). About 16 bytes per object in all.

`CONFIG_KNX_MAX_GROUP_OBJECT_PAYLOAD_BYTES` (16 by default) bounds the largest
value, and sizes the slot of an object whose datapoint type the stack does not
know. Date-stamped and metering types are wider than that, up to 86 octets for
DPT 284; a port whose type does not fit does not compile, and says so. A text of
variable length (DPT 24, 28 and 267) can be as long as this bound: a longer one
from the bus is cut, as the standard asks. Any other value of the wrong size is
refused.

## Heap policy: lock the heap after start-up

In a profile with `KNX_HEAP_POLICY=init_only` (`tp1-small`, `tp1-standard`) the
stack allocates while it starts and not afterwards. Call `knx::heap::lock()`
(`knx/util/heap.hpp`) once your own start-up is over, after
`startCommissionedProduct()` returns and your product has built what it needs.
From then on an allocation through `operator new` is a defect: it traps in a
debug build, and in a release build it fails as an exhausted heap does
(`operator new` aborts, `new (std::nothrow)` returns null). Your own code is
included: the lock covers every allocation in the image, not only the stack's.

- Persistence is part of this. A `Persistence` backend should write to its own
  storage (flash) and not allocate per save; the stack's save buffer is
  reserved when persistence starts.
- Register `knx::heap::setHighWaterHook()` with a function that returns your
  allocator's peak (on newlib, the highest `_sbrk` break minus the heap start);
  `knx::heap::highWater()` then reports it. `_sbrk` is yours, so the stack
  cannot read it.
- `knx::heap::setViolationHandler()` lets a test run on and list every
  allocation after the lock (its size and caller) instead of trapping. The size
  gate (`test/baremetal/size_gate`) does this.
- In a `free` profile (the default on hosts and ESP-IDF) `lock()` only records
  the state; calling it is harmless.
- A port's first transmit policy that is not the inert default allocates its
  slot. Call `reserveTransmitPolicy()` for every port the product may give a
  policy (cyclic sending, send on change, a minimum interval) before `lock()`;
  `setTransmitPolicy()` on those ports then never allocates.
- Cyclic sending begins with a port's first `publish()`. For a state that is
  known at start and may never change, such as a contact, call `setValue()`: it
  sends nothing, and the interval begins. Each cyclic telegram carries what the
  port's state provider returns at that moment.
- Capacities that are promises for the whole run are part of the product
  object: the transport connection entries (one on an end device) and the
  group objects with their values. The persistence save buffer is reserved
  when the stack starts. A host-side table
  that grows after start (`BusAccessUnit::addGroupObject`, an ETS-driven table
  beyond what was reserved) allocates and so belongs before `lock()`.
- With Data Secure, the key tables are fixed arrays of the `KNX_SECURITY_*`
  capacities (Kconfig, "Security Configuration"), reserved whether ETS fills
  them or not. Size them to the product: the `SecurityPolicy` key table sizes
  it declares, which the `.knxprod` promises ETS, must fit them (a compile
  error for a `constexpr` product, InvalidParameter from `start()` otherwise).
  `KNX_SECURITY_FIRMWARE_KEYS` bounds `setGroupKey()` / `setDeviceKey()`.

## Persistence on MCUs without NVS: `FlashLog`

ESP-IDF stores commissioned state in NVS and hosts in files. A bare-metal build
has no default and stores through what the product registers with
`objects::setPersistenceFactory()`. For internal flash that is
`objects::FlashLog` (`knx/objects/flash_log.hpp`) behind
`objects::FlashLogPersistence`.

The board describes a region of its flash and implements erase, program and
read for it, in C (`knx_flash_hal_t`, `knx/objects/flash_hal.h`):

```cpp
static knx::objects::FlashLog g_log(board::flashHal());  // two banks, e.g. 2 × 4 KiB

int main() {
    knx::objects::setPersistenceFactory([]() -> std::unique_ptr<knx::objects::ObjectPersistence> {
        return std::make_unique<knx::objects::FlashLogPersistence>(g_log);
    });
    auto app = std::move(knx::product::startCommissionedProduct(/* ... */).value());
    for (;;) {
        app->loop();
        (void)g_log.service();  // erases one page, or compacts, when there is work
    }
}
```

What to know:

- **The region** is reserved for the stack: an even number of pages, split into
  two banks. Keep it out of the linker script's flash.
- **Saves never erase.** They program into space erased beforehand, so a save
  takes microseconds per write unit and can run on a power-fail warning.
  Erasing is `service()`'s job, one page per call, so the CPU stalls on an
  erase only when the main loop chooses. On most parts an erase stops code
  running from flash for milliseconds; put interrupt code that must keep
  running in RAM.
- **Power cuts.** A record cut short is ignored, so each id keeps either its
  old or its new value. The stack writes nothing when a save finds the state
  unchanged, and a single changed record in place; for more than one, its own
  bank switch on top makes a whole ETS
  download atomic: the next boot has the previous download or the new one,
  never a mixture.
- **Size the banks** for the live state twice over plus a reserve: a full save
  writes every record again before dropping the old ones. A save that needs a
  compaction while the spare bank still waits for its erase fails with
  `StorageFull`, so call `service()` from every loop iteration.
  `statistics().freeBytes` shows the room left after a download.
- **String keys** (`save(std::string, ...)`) are not stored and return
  `OperationNotSupported`. The stack uses the numeric ids only; the string half
  serves the KNXnet/IP multicast timer, which a TP1 device does not have.
- On parts with ECC flash (STM32G0, L4), the HAL's `read` must report an ECC
  error as a failed read instead of faulting.

## Persistence schema version — bump it when the layout changes

```cpp
PersistencePolicy{
    .namespacePrefix = "my_product",
    .schemaVersion   = 1,     // ← increment on any port/parameter change
    .persistKnxState = true,
}
```

Commissioned state is persisted as a **positional byte layout**: the parameter
block is decoded in declaration order, and interface-object blobs are written
back into properties without a length negotiation. A firmware update that adds,
removes or reorders a port or a parameter therefore cannot safely read what the
previous firmware wrote — the bytes land in the wrong fields.

`schemaVersion` is stored alongside the data and compared on every boot. When it
differs, the whole namespace is discarded and the device comes up
uncommissioned, so ETS re-downloads. That is deliberately blunt: a device that
silently comes up mis-parameterised is far worse than one that asks to be
downloaded again.

**Rules of thumb**

- Adding, removing or reordering a **parameter** → bump.
- Adding, removing or reordering a **port** → bump.
- Changing a parameter's *value kind* (and therefore its byte width) → bump.
- Changing only a display name, a group, or a default value → no bump needed;
  the layout is unchanged.
- Updating KNstaX → no bump needed: the stack stores a number of its own beside
  the version, and discards the state when its part of the layout has changed.

Forgetting to bump is the dangerous direction, and it fails silently. If in
doubt, bump — the cost is one ETS download.

## Reaching the BAU directly

Product firmware should not need to. If you do, note that the advanced
`BusAccessUnit` surface is grouped into facets rather than flattened:

| Facet | Covers |
|---|---|
| `bau.transmission()` | Retry policy, send outcomes, automatic read responses, drop counters |
| `bau.management()` | Programming mode, coupler role, the standard's optional interface objects (these need `CONFIG_KNX_ENABLE_REFERENCE_OBJECTS=y`, which the `tp1-*` profiles leave off) |
| `bau.link()` | Raw frame injection and promiscuous mode — bypasses filtering and the group-object runtime entirely; for sniffers, bridges and tests |

Each is a non-owning view holding one reference, so `bau.transmission().poll()`
costs what the direct call did. They must not outlive the BAU.
