# Open extension points

How a product adds what the stack does not have, without changing the stack:
its own datapoint types, its own interface objects, its own storage and its own
bus driver. The same work removes the copies and duplicated code that stood in
the way.

Status is in section 6. Nothing here has been released, so the APIs below
replace the old ones; there are no compatibility layers.

## 1. The rule

> A new device is a new product definition. If it needs a change under
> `include/` or `src/`, that is a defect of the stack.

What was open and what was not, before this work:

| Extension | Before | After |
|---|---|---|
| Medium / bus driver | open (`CustomStackPort`, physical layer interfaces) | unchanged, proven by the sample product |
| Storage | open (`setPersistenceFactory`) | unchanged, proven by the sample product |
| Platform | open (`platform::Platform`) | unchanged |
| Datapoint type | closed: an enum, a `std::variant` and two switches | open (section 3) |
| Interface object | closed: a fixed table of standard objects | open (section 4) |

The sample product (section 5) is what keeps the last column true.

## 2. Received frames

A received frame was copied into `NDataFrame`, a wrapper that held a whole
`LDataFrame` and a second copy of its hop count, and could then be queued in
the transport layer. The stack always installs the transport callback before it
opens the medium, so that queue was never used outside tests; it cost
`KNX_TRANSPORT_RX_QUEUE` frames of RAM (about 2 KB with 254-octet APDUs).

- The network layer passes on the `LDataFrame` it was given. `NDataFrame` is
  gone; the hop count is `LDataFrame::hopCount`, and nowhere else.
- The transport layer delivers to its callback or, without one, drops the frame.
  The queue, `popReceivedFrame()` and `KNX_TRANSPORT_RX_QUEUE` are gone. The
  buffer that absorbs bursts is the MAC layer's (`KNX_TP1_RX_QUEUE_FRAMES`),
  which can also answer BUSY.

**Followed by the rest of the frame path (25 December 2026).** Where a telegram
is stored now:

| Direction | Buffer | Why it stays |
|---|---|---|
| In | MAC ring | absorbs bursts, written by the medium |
| In | `Tp1DataLinkLayer::_rxFrame` | the decoded frame; every layer above works in it |
| In | the last frame, for comparison | duplicate suppression (03/02/02 §2.3) |
| Out | `ASendPipeline::_sendOperation.frame` | an application retry; secured afresh, so the plain form is needed |
| Out | `Tp1DataLinkLayer::_txOperation.buffer` | the encoded frame, for the medium's repetitions |
| Out | `ConnectionEntry::pendingData` | T_Data_Connected until its T_ACK |

- **In.** `LDataCallback` lends the frame (`LDataFrame&`), and `TDataIndication`
  and `ADataFrame` are views of its TPDU. The Secure Application Layer decrypts
  over the received octets once they are verified, and the APCI's data bits are
  unmasked in place. A callback that keeps a frame copies it. Nothing can be
  received into the buffer meanwhile: a nested receive answers Busy.
- **The coupler** delivers a frame locally and then forwards it, so
  `NetworkLayer::deliverLocalFrame()` hands up a copy.
- **Out.** A stepped send is encoded by `beginTransmit()` at once, not at the
  first poll, so the network layer keeps no frame; a refusal is still reported
  by that poll. The TX transform writes the secured TPDU into the frame of the
  layer below. `beginSendConnectedData()` keeps its data in the connection, and
  other sends on that connection answer Busy until it is out.

Permanent RAM of the network and transport layers: 56 octets less with 15-octet
APDUs (Cortex-M3), 560 with 254 (64-bit host). On the stack, the two Data
Secure hooks alone took 344 and 352 octets on `tp1-small`; they take 64 and 72.
Flash: +178 octets on `tp1-small`, -40 with Data Secure.

## 3. Datapoint types

### 3.1 What a datapoint type is

A C++ type, not a number looked up at run time:

```cpp
struct BoilerCodec {
    using Value = BoilerState;                                   // what handlers see
    static constexpr DptFormat kFormat{24};                      // width on the bus
    static Result<size_t> encode(const Value&, std::span<uint8_t>);
    static Result<void> decode(std::span<const uint8_t>, Value&);
};
using BoilerDpt = application::DptType<BoilerCodec, 60000, 1>;   // 60000.001
```

The catalogue types are made the same way (`dpt::ValueTemp` is
`DptType<Dpt9, 9, 1>`), so a product's type has no lesser status. A standard
sub-type newer than the catalogue is one line: `DptType<Dpt9, 9, 32>`.
Main or sub numbers from 60 000 are the manufacturer's (03/07/02 §1.2).

A port names the type once; the value type follows from it:

```cpp
StatePort<Port::Boiler, "boiler", "Boiler state", BoilerDpt>
```

Before, a port gave the value type and the datapoint type separately, and a
mismatch was found at run time.

### 3.2 No run-time value type

`DptValue`, a variant over every value type, is removed. It was the closed
list; it also put every configured codec in the image through one switch, and
sized each queued publish for the largest alternative.

- `publish<Port>(value)` encodes with the port's codec at the call and hands the
  core octets. Handlers and state providers decode and encode with the port's
  codec in their own thunk.
- Everything below the typed shell (port core, group objects, BAU) works on
  octets. Only the codecs a product names are linked.
- `GroupObject::get<Dpt>()` and `set<Dpt>(value)` are the typed access to a
  group object. A `Dpt` whose main number is not the object's is refused.

### 3.3 What the runtime needs to know of a type

`DptFormat`: the width in bits, and how to read the octets as a number (none,
unsigned, signed, DPT 9 float, IEEE float). The width sizes the value storage
and the Group Object Descriptor; the number kind serves the send-on-change
threshold. Both are in the port table in flash, next to the DPT number, so they
work for a type the stack has never seen.

The difference of two integers of up to 64 bits is taken without loss. With
floating point enabled the threshold is a `double`, so the comparison itself is
exact to 2^53. A DPT 9 value that becomes "invalid data", or valid again, always
counts as a change; before, such a publish was suppressed.

### 3.4 The catalogue is complete

Every type of the standard (03/07/02 v02.02.01), and the later ones that ETS
has: 475. A codec that no port uses is not linked, so they cost a product
nothing.

- **One set of names, the standard's.** `DPT_Value_Temp` is `dpt::ValueTemp`;
  `test_dpt_layout` derives each name from the standard's and compares. The
  value has the same name in namespace `value`: `value::HVACMode`,
  `value::DateTime`.
- **A type is declared as the standard writes it**, field by field, and the
  declaration is the codec (`dpt_fields.hpp`). The same test turns every
  declaration back into the standard's formula, such as `U16U16U8r6B2`.
- **A number that is scaled on the bus is not a plain integer.**
  `value::Scaling::of(50)` is 50 % and `fromRaw(50)` is 50 steps of 1/255;
  neither happens by mistake, on its own or inside a colour.
- **No type needs the heap.** A text is a `value::Text<14>`, stored in place.
- DPT 200 to 205 have a status or command octet (Z8) that a receiver of a group
  telegram cannot tell apart, so they are for interface object properties.

## 4. Interface objects

### 4.1 Declaring one

A product derives from `objects::ProductInterfaceObject` and returns its
property table, the same `PropertyHandler` table the stack's own objects have:

```cpp
class BoilerObject final : public objects::ProductInterfaceObject {
    InterfaceObjectType objectType() const override { return InterfaceObjectType(50001); }
    objects::KernelBinding kernelBinding() const override;
};
bindings.addInterfaceObject(boiler);   // with the handlers, before the start
```

- Object types 50 001 to 65 535 are the manufacturer's, and property
  identifiers from 201 (03/07/03 §2.1, §3.1). The stack's own types are refused.
- Several objects of one type are instances 1, 2, … in the order added, so a
  device can have one per channel.
- `KNX_PRODUCT_INTERFACE_OBJECTS` is the capacity. 0 leaves the feature out;
  `addInterfaceObject()` is then a compile error that names the symbol. The
  `tp1-*` profiles have 0, like the other optional features.
- Property identifiers are 1 to 255. 256 and up exist only for the extended
  services, and nothing in the stack uses them.

The base class is not `InterfaceObject` itself, so that the hooks below cost
the stack's own objects nothing.

### 4.2 What the table and the object say

`PropertyHandler` gains what used to live in tables keyed by standard object
types:

- the read and write access level (3/3 unless stated);
- whether the value is part of the persistent state.

The standard's objects keep their tables by type: those are checked against the
standard's text as tables, and an object type has one meaning there.

The rest are virtual functions of `ProductInterfaceObject` with a default
answer: the Datapoint Type the extended description reports, function
properties, the persistence slot, and what a Master Reset sets back. An object
that changes a persisted value by itself calls `persistedValueChanged()`.

### 4.3 Persistence

A persisted property is saved in the same two banks as the stack's own, so it
changes together with the download it belongs to. A key has 8 bits for the
object, and manufacturer types have 16, so the object states a
`persistenceSlot()` from 0 to 15 that is unique in the product (keys 0x6000 to
0x6FFF, object types the standard does not assign). It is explicit, not the
order of adding, because reordering two lines must not swap two objects' stored
values. A duplicate slot, or a persisted property without one, fails the start.

A property is stored whole, with the number of elements in use. Restoring sets
that number first. Both directions are needed for that, also of a property that
a management client may only read. An empty array has no record, so what the
object starts with stays.

### 4.4 One path for a property access

The classic and the extended property services each had their own sequence of
checks, and routed by object type, which cannot tell instances apart. Both now
resolve to an object index and ask one `PropertyGateway`, which checks in this
order: access policy, existence, direction, access level. Each service only
translates the outcome into its own answer. Behind the gateway is one
interface, `PropertyBackend`, and one list of objects in index order, which is
also what `PID_IO_LIST` reports. Function properties take the same route.

### 4.5 Security

A product's object is subject to the same access levels and, on a device with
Data Secure, the same Access Policy as any object the policy does not name:
written only with the Tool Key once Security Mode is on, and readable. A value
that must not be read in plain therefore has no read direction.

### 4.6 Not included

ETS load procedures that write a product's object during the download. The
exporter does not generate them; an ETS plug-in, a DCA or another management
client can use the object.

## 5. The sample product

`examples/custom_product` is a CMake project of its own that finds an
*installed* KNstaX, so it can only use what a product can use. It has its own
datapoint type, an interface object with a persisted property, a storage class
and a bus driver, and it runs: its test sends telegrams through the driver and
checks the answers, including after a restart.

CI installs the library and builds and runs the sample. If the sample ever
needs a change in the stack, that is the defect of section 1.

Writing it found three such defects, now corrected:

- `startCommissionedProduct()` builds and starts the product in one call, which
  left no moment to add an interface object. The objects are part of the
  bindings.
- The receive task assumed that every TP1 backend wakes it, and looked at one
  that does not only every 10 seconds. `setQueueNotifyCallback()` now returns
  whether the backend will notify, and the default is no.
- The installed package did not find ZLIB, nor ask for C++23.

## 6. Order and status

Each step is pushed when the host, profile, sanitizer, thread, size, ESP-IDF
and firmware checks pass.

| Step | Contents | Status |
|---|---|---|
| 1 | Section 2 | done |
| 2 | Section 3 | done |
| 3 | Section 4 | done |
| 4 | Section 5 | done |
