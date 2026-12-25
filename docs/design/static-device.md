# Design: the device as one object

**Status:** done. Continues P6 of
[memory-reductions.md](memory-reductions.md) (R9, R10 and the part of R5 that is ownership).

## 1. The problem

A KNX device is built once, at start-up, and runs until power is lost. The stack nevertheless
built it as a tree of separately allocated objects. Measured at `fdfa789` with the size gate
(LTO, Arm GNU Toolchain 13.2.Rel1, QEMU for the heap):

| | `tp1-small` M3 | `tp1-small` secure M3 | `tp1-standard` M4 |
|---|---:|---:|---:|
| Heap at the end of start-up | 7 108 B | 8 924 B | 9 572 B |
| Allocations | 40 | 41 | 41 |
| Flash, KNstaX | 77 965 B | 99 829 B | 91 580 B |
| of which destructors | 2 520 B | 2 622 B | 2 650 B |
| of which `unique_ptr`, `close()`, vector growth | 1 220 B | 1 240 B | 1 220 B |

What that costs:

- 8 B or more of allocator header per block, and a pointer to reach it.
- Code to take the device apart, which a device never does.
- RAM that is known only after running the device. A product that is 100 B too large links, is
  flashed, and fails in `operator new`.

## 2. Decision

**The device is one object, and every part of it is a member.** Whoever creates the product
decides where that object lives: in static storage on a small part, or on the heap where that is
more convenient. The stack does not decide it.

This is not a build option. There is one ownership structure for every target; ESP32 and host
builds get the same smaller code and one allocation in place of dozens.

### Options weighed

| Option | Why not |
|---|---|
| An arena behind `operator new` | Declined before (small-target-profile.md §12, decision 2). It removes the headers but keeps the pointers and the teardown code, and the size is still known only at run time. |
| Static objects inside the stack | One device per program. Couplers, tests and simulations hold several. |
| Opaque storage in the product runtime, sized by a constant | Keeps the internal headers private, at the price of a number that has to be right for every configuration. |
| **Members, with the headers visible to the product template** | Chosen. The compiler computes the size. The price is that three internal headers move under `include/knx/bau/`, marked internal. |

## 3. Steps

Each step builds, passes every suite and is measured on its own.

1. **Parts that share their owner's life become members.** Management services, transport
   connections, the group object store, the interface object manager, the inbound event queue.
2. **The device in one block.** The types nested in `BusAccessUnit` that its own parts need move
   to `bau_types.hpp` (the nested names stay as aliases), which ends the include cycle.
   `DeviceModel`, `GroupRuntime`, `DeviceManagement`, the stack port and its layers become
   members, and `BusAccessUnit` a member of the product runtime.
3. **Tables sized by the product.** The group object array and its values are sized from the
   product definition, which is `constexpr`, so they become arrays in the runtime.
4. **Static placement.** A product may declare the storage itself. `startCommissionedProduct()`
   stays as it is. A device in static storage is never destroyed, so its destructors are not
   linked.

What a product hands in as a `unique_ptr`, the bus driver and the storage backend, it can also lend
(step 4).

## 4. Rules

Those of memory-reductions.md §8.1 hold: one behaviour, every target gains, product code keeps
compiling, everything is measured. `KNX_HEAP_POLICY` and `knx::heap::lock()` stay: a product's own
code still allocates.

## 5. Status

### Step 1

| | `tp1-small` M3 | `tp1-small` secure M3 | `tp1-standard` M4 |
|---|---:|---:|---:|
| Allocations | 40 → 18 | 41 → 20 | 41 → 18 |
| Static RAM + heap | 7 402 → 7 102 B | 9 218 → 8 898 B | 11 061 → 10 745 B |
| Flash, KNstaX | 77 965 → 74 805 B | 99 829 → 96 797 B | 91 580 → 88 106 B |

- **Transport connections.** The capacity is `KNX_TRANSPORT_CONNECTIONS`, 1 by default, which is
  what a device has by 03/03/04 and what the table was always initialised with. The lists the
  connection timers return were sized for 16 and now follow it. Connection indices still run
  through 16 values: with one entry, an index kept by an unfinished send would otherwise name the
  next partner's connection.
- **Inbound group events** no longer pass through a platform queue. Both ends are on the owner
  task, so it protected nothing; on FreeRTOS it was a queue object per device.
- **Found unused and removed:** the `PersistenceManager` the object manager allocated and only
  compared with null, the device object's description, which no property read, and three
  connection table functions.
- **Order information** is a view of the product's text instead of a copy.

### Step 2

Compared with step 1:

| | `tp1-small` M3 | `tp1-small` secure M3 | `tp1-standard` M4 |
|---|---:|---:|---:|
| Allocations | 18 → 8 | 20 → 9 | 18 → 8 |
| Static RAM + heap | 7 102 → 7 046 B | 8 898 → 8 834 B | 10 745 → 10 689 B |
| Flash, KNstaX | 74 805 → 75 129 B | 96 797 → 97 403 B | 88 106 → 88 612 B |

- **Flash grows by 300 to 600 B.** Members far into a large object need longer instructions to
  reach, and the destructors of the parts are separate functions now. Step 4 stops linking the
  destructors.
- **`BusMedium`** is what the `create*StackPort()` functions return: the physical layer, or a
  coupler's two. The device builds its lower stack in place from it, because the layers refer to
  each other and cannot be moved. Product code that passes the result on compiles unchanged.
- **A coupler's second medium and routing engine stay allocated.** An ordinary device in a build
  that supports couplers would otherwise carry their RAM.
- **Read-only access is checked now.** A `const` device used to hand out a modifiable one through
  its pointer. The read-only views gained the three accessors that had relied on it.

### Step 3

Compared with step 2:

| | `tp1-small` M3 | `tp1-small` secure M3 | `tp1-standard` M4 |
|---|---:|---:|---:|
| Allocations | 8 → 5 | 9 → 5 | 8 → 5 |
| Static RAM + heap | 7 046 → 7 038 B | 8 834 → 8 830 B | 10 689 → 10 681 B |
| Flash, KNstaX | 75 129 → 75 291 B | 97 403 → 97 691 B | 88 612 → 89 369 B |

- **The gain is a size the compiler knows**, not a smaller one: a product with too many ports for
  the part no longer fails at start-up once step 4 places the device statically.
- **Four tables** follow from the number of ports: the group objects, their values, the group
  object table's load segment and PID_GO_SECURITY_FLAGS. The product runtime holds them and lends
  them to the device (`util::LendableArray`). A device that adds more objects than the product
  declares, or that has no product, allocates as before.
- **The last value sent** of an object with a transmit policy has a buffer of its own. Among the
  values it would have moved the whole pool to the heap with the first policy.

### Step 4

Compared with step 3, with the reference device in static storage:

| | `tp1-small` M3 | `tp1-small` secure M3 | `tp1-standard` M4 |
|---|---:|---:|---:|
| Allocations | 5 → 2 | 5 → 2 | 5 → 2 |
| Heap at the end of start-up | 6 744 → 64 B | 8 536 → 104 B | 9 192 → 104 B |
| Static RAM + heap | 7 038 → 7 046 B | 8 830 → 8 838 B | 10 681 → 10 689 B |
| Flash, KNstaX | 75 291 → 74 571 B | 97 691 → 96 767 B | 89 369 → 88 546 B |

All four steps together:

| | `tp1-small` M3 | `tp1-small` secure M3 | `tp1-standard` M4 |
|---|---:|---:|---:|
| Allocations | 40 → 2 | 41 → 2 | 41 → 2 |
| Static RAM + heap | −356 B | −380 B | −372 B |
| Flash, KNstaX | −3 394 B | −3 062 B | −3 034 B |

- **`CommissionedProductStorage`** is the memory of one product. `startCommissionedProduct()` with
  it as the first argument builds the product there and returns a pointer. The handle on the heap
  stays as it was. The storage never destroys the product.
- **A failed start closes the device and leaves it in place.** Destroying it there would have
  linked every destructor into every product. `EndpointRuntime::start()` answers
  `OperationNotReady` until `stop()` has made room.
- **Lent backends:** `startCommissionedProduct()` takes a `Tp1MediumBackend&`, and
  `objects::lendPersistence()` a storage backend. The MAC layer is a member of the device. A build
  with TP1 and KNXnet/IP therefore has its 250 to 700 B in an IP device too. One configured for
  KNXnet/IP alone does not.
- **Virtual destructors** went where nothing is deleted through the base: `BusAccessUnit` (now
  final, without virtual functions), `NetworkLayer`, `TransportLayer`, `InterfaceObject`.
- **The Cortex-M0+ gate means something now.** That device is linked and not run, so its RAM
  budget had covered 0.3 KB of static data and none of the heap.

What is left, and why:

- The **storage namespace** (a `std::string`) and the **record buffer** for saving (one APDU) are
  allocated once at start-up. `ObjectPersistence`, which products implement, takes
  `const std::string&`. Changing that would break them for some 550 B of flash.
- **R5** beyond ownership: the layers still call each other through callbacks set at start-up,
  although their addresses are fixed now. Tests replace those callbacks, so this needs a design of
  its own.
- About **1 KB of destructors**: of what is replaced when a device is initialised again, and of
  what the interfaces own through a `unique_ptr`.
