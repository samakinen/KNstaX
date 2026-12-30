# Build configuration

`Kconfig` is the one schema for what a build contains: features, table sizes and
policies. ESP-IDF resolves it with `idf.py menuconfig`. Every other build resolves
it from a **profile** and the product's own fragment. This page explains the
profiles, the rules the options follow, and the size gate. The help text of each
option is in [Kconfig](../../Kconfig) and
[Kconfig.standalone](../../Kconfig.standalone).

## Choosing a configuration

```cmake
include(${KNSTAX_DIR}/cmake/knx_config.cmake)
knx_configure(PROFILE tp1-small
              OVERRIDES ${CMAKE_CURRENT_SOURCE_DIR}/knx.defconfig)
add_subdirectory(${KNSTAX_DIR} knstax)
```

A fragment is a list of `CONFIG_KNX_X=value` lines. An unknown symbol or a value
Kconfig rejects stops the configure step. The build writes the result to
`<build>/knx-config/knx.config`, and the `knx_menuconfig` target edits it.

The CMake options `-DKNX_FEATURE_NETIP=OFF`, `-DKNX_SECURE_ENABLED=OFF` and the like are
accepted as overrides over the profile. They are deprecated.

| Profile | For |
|---|---|
| `tp1-small` | A TP1 end device on a part with 128 KiB of flash and 20 KiB of RAM. The default on bare metal |
| `tp1-standard` | A TP1 end device on a larger Cortex-M, with error logging and the optional management services |
| `full` | Every device feature, without test infrastructure |
| `host-test` | The host test suite with everything on. The default on a host |
| `host-small` | The host suite with the `tp1-small` capacities and every feature |
| `host-minimal` | The host suite with the `tp1-small` features and capacities, plus KNXnet/IP |
| `host-tp1` | `host-minimal` without KNXnet/IP |

## Rules

1. **Every option has a value in every build.** `config.hpp` holds no defaults of
   its own.
2. **A capacity is a promise.** When a table or queue is full the stack returns an
   error, and the negative response KNX defines where there is one. It does not
   overwrite or grow.
3. **A feature that is off is absent.** Its sources are not compiled, ETS does not
   see it, and a product that uses it does not compile.
4. **The product file follows the configuration.** The table sizes and the APDU
   length ETS is told are the firmware's own.
5. **What the product knows comes from the product.** The number of group objects,
   the datapoint types that are linked, and the size of the parameter image follow
   from the product definition and are not options.

## Features

| Option (`KNX_…`) | `tp1-small` | `tp1-standard` | `full`, `host-test` |
|---|:-:|:-:|:-:|
| `ENABLE_FUNCTION_PROPERTIES` | y | y | y |
| `ENABLE_PROPERTY_EXT`, `ENABLE_MEMORY_EXT` | n | y | y |
| `ENABLE_NETWORK_PARAMETER` | n | y | y |
| `ENABLE_GO_DIAGNOSTICS` | n | y | y |
| `ENABLE_REFERENCE_OBJECTS` | n | n | y |
| `PRODUCT_INTERFACE_OBJECTS` | 0 | 0 | 4 |
| `DPT_FLOAT` | n | y | y |
| `ENABLE_DPT_CATALOGUE` | n | n | y |
| `ENABLE_SECURITY` | n | n | y |
| `ENABLE_COUPLER` | n | n | y |
| `HEAP_POLICY` | `init_only` | `init_only` | `free` |
| `LOG_LEVEL` | 0 | 1 | 3, 5 |

`ENABLE_SECURITY` selects the services ETS needs with a secure device; see
[Data Secure](data_secure.md). It can be switched on in either `tp1-*` profile.
KNXnet/IP and the coupler select `ENABLE_REFERENCE_OBJECTS`. The services a TP1 end
device needs for ETS commissioning are always built.

## Capacities

| Option (`KNX_…`) | `tp1-small` | `tp1-standard` | `full`, `host-test` |
|---|---:|---:|---:|
| `MAX_APDU_LENGTH` | 15 | 55 | 254 |
| `TP1_RX_QUEUE_FRAMES` | 4 | 8 | 32 |
| `ADDRESS_TABLE_ENTRIES` | 128 | 255 | 256 |
| `ASSOCIATION_TABLE_ENTRIES` | 160 | 400 | 512 |
| `ADDITIONAL_INDIVIDUAL_ADDRESSES` | 0 | 4 | 16 |
| `MEMORY_REGIONS` | 4 | 4 | 8 |
| `TRANSPORT_CONNECTIONS` | 1 | 1 | 1 |
| `AUTHORIZED_PARTNERS` | 1 | 1 | 16 |
| `MAX_GROUP_OBJECT_PAYLOAD_BYTES` | 14 | 14 | 16, 86 |
| `SEND_PIPELINE_DEPTH` | 2 | 4 | 8 |
| `PENDING_ACTION_CAPACITY` | 8 | 16 | 0 |
| `CALLBACK_CAPTURE_BYTES` | 8 | 8 | 0 |

An ESP-IDF build starts from the defaults in `Kconfig`, which are the values of
`full`, with the coupler and Data Secure off. The capacities of the key tables are in
[Data Secure](data_secure.md#key-tables).

`MAX_APDU_LENGTH` has the largest effect on RAM, because every frame buffer is
sized from it. At 15 the device uses standard frames only: a TP1 frame is at most 23
octets, against 263 at 254. ETS then downloads in 12-octet writes, which is slower
but correct.

## Heap and static storage

With `init_only` the stack allocates while it starts. The product calls
`knx::heap::lock()` when start-up is over, and a later allocation is an error. See
the [product authoring guide](product_authoring_guide.md#heap-policy-lock-the-heap-after-start-up).

The device is one object. `CommissionedProductStorage` places it in static storage,
so that the linker counts its RAM. With a bus driver passed by reference and
`objects::lendPersistence()`, about 100 octets of heap are left, used at start-up.

## Size gate

`test/baremetal/size_gate` links a 60-object TP1 device for four combinations of
profile and core and compares it with the budgets in `budgets/`. CI runs it for
every change.

```bash
sh test/baremetal/size_gate/run_gate.sh <build-dir> tp1-small cortex-m3
```

- The Cortex-M3 and M4 devices run under QEMU: an ETS download and group traffic,
  with the heap locked. The heap figure is what that run used. The Cortex-M0+ device
  is linked only.
- The gate fails when flash or RAM exceeds the budget, when a feature that is off
  leaves a symbol in the image, and when code in RAM calls into flash.
- The plain Cortex-M3 budget also adds reservations for the application, board
  support, persistence and stack, and checks that the whole fits the part.
- A budget is the measured figure plus about 2 %. A change that needs a higher one
  says why. When a figure falls well below its budget the gate asks for a lower one.
- For a pull request the job shows the change against its base.

The current figures are in the [README](../../README.md#footprint-and-capacity).
