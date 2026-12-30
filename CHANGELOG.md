# Changelog

What a product built on KNstaX notices. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and versions follow
[Semantic Versioning](https://semver.org/): before 1.0 a minor version may
change the API, and **Changed** and **Removed** say what to do about it.

## [Unreleased]

### Added

- **The complete datapoint type catalogue**: all 475 types of 03/07/02 and ETS.
  New are, among others, the HVAC types 200 to 224, the metering and
  date-stamped types 256 to 284, forecasts (273, 274), the HSV and HSVW colours,
  and texts of variable length (24.001, 28.001, 267.001). A test compares each
  layout and name with the standard's.
- **Bare-metal Cortex-M** without an RTOS or a crypto library
  (`KNX_PLATFORM=baremetal`, `CooperativePlatform`), with a reference port for
  the GD32F103 in `ports/gd32f1`.
- **TP-UART2** backend over a board's UART HAL, with bus power-fail handling.
- `FlashLogPersistence`: power-cut-safe storage for MCUs without NVS.
- Kconfig as the configuration of standalone builds too, with profiles, table
  capacities, optional features and heap policies. `tp1-small` fits a part
  with 128 KiB of flash and 20 KiB of RAM.
- Data Secure on such parts: portable AES-128, fixed-capacity key tables, a
  seeded random source, device certificate helpers, and sending sequence
  numbers that are never reused after a reset or a power cut.
- KNX IP devices: KNXnet/IP Device Management (version 1) over UDP and TCP,
  plain or in a KNXnet/IP Secure session, so that a secured backbone can be
  commissioned. Not yet run against ETS.
- ETS parameters as a `constexpr` layout read in place from the downloaded
  image, and the ETS product file built with the firmware from the same
  definition and configuration.
- `ProgrammingControls`, factory reset from the device, `PID_IO_LIST`, access
  levels from the profile tables, group object diagnostics.
- Coupler: persisted filter table and configuration, Type 3 filter loading.
- Fuzz targets for everything that decodes received or stored octets
  (`fuzz/`), and ThreadSanitizer, fuzzing and ESP-IDF builds in CI.
- `SECURITY.md`: how to report a vulnerability.
- **A product in static storage**: `CommissionedProductStorage`, a bus driver
  passed by reference and `objects::lendPersistence()` leave about 100 octets
  of heap, used at start-up. The linker counts the rest.
- **A product can define its own datapoint types**, without a change to the
  stack: a codec and a number make one, `DptType<Codec, 60001, 1>`, and it
  works in ports, transmit policies and the ETS product like the standard's.
- **A product can add interface objects of its own**, with
  `addInterfaceObject()` on the bindings: properties and function properties that ETS plug-ins and
  other tools reach by the usual services, several instances of a type, access
  levels, and values stored with the device's configuration
  (`KNX_PRODUCT_INTERFACE_OBJECTS`, 0 in the `tp1-*` profiles).
- `examples/custom_product`: a product with a datapoint type, an interface
  object, storage and a bus driver of its own, on the installed library. CI
  builds and runs it.
- The datapoint catalogue has every sub-type of 03/07/02 whose layout the
  stack knows, over 300, and new codecs: DPT 23, 25, 26, 27, 29 (64-bit
  energy), 30, 206, 217, 219, 221, 222, 225, 235, 238, 249 to 254 (tunable
  white, RGBW, relative colour control) and 255.
- **The security failures log and report** of Data Secure as the standard
  describes them: `PID_SECURITY_FAILURES_LOG` counts failures by type, keeps
  the latest ones and can be cleared; `PID_SECURITY_REPORT` flags them, and
  with `PID_SECURITY_REPORT_CONTROL` on they are broadcast. The log survives a
  power cut, and failures cannot wear out the flash: endless ones cost about
  one write a day (`KNX_SECURITY_FAILURE_LOG_SAVE_MAX_S`).
- Data Secure requests with authentication only are verified and answered
  alike. With Security Mode off the Tool may switch it on that way.

### Changed

- **Group objects are numbered from 1** where ETS sees them, as the standard
  says: in the product file, the association table, `PID_GO_SECURITY_FLAGS`
  and group object diagnostics. They were numbered from 0, and ETS never wrote
  the flags of object 0. `GroupObjectIndex` still starts at 0;
  `GroupObjectIndex::fromNumber()` and `number()` convert. **A product must
  raise its application version**, and a device needs a new download after the
  update: the state it stored is discarded, its device certificate is not.
- A product without an order number reports its product key in
  `PID_ORDER_INFO`, as its product file already did.
- In Security Mode most plain reads are refused, as the standard's access
  policies ask: property values and descriptions, memory, and the device
  descriptor, which reads as FFFFh. A tool needs the Tool Key or a
  point-to-point key. With Security Mode off nothing changes, except that
  `PID_SECURITY_REPORT_CONTROL` always needs the Tool Key.
- **Received frames are handled in `loop()`**, no longer on the receive task.
  Nothing is answered while `loop()` is not called: an owner that sleeps must
  be woken by the work-available callback, and its stack needs room for
  management and Data Secure. On ESP-IDF, set
  `CONFIG_ESP_MAIN_TASK_STACK_SIZE` (the examples use 12288) when `app_main`
  calls `loop()`.
- `SecurityFailure` has the standard's error types, and
  `SecurityInterfaceObject::getFailureCount()`, `getLastFailure()` and
  `getLastFailureSource()` gave way to `failureCount(type)` and
  `failureLog()`.
- **Telegrams are no longer copied from layer to layer.** That frees up to
  560 octets of RAM and more of the stack, above all with Data Secure. The
  transport layer's callback gets a `TDataIndication` and the data link layer's
  an `LDataFrame&`, both lent for the call: copy what you keep. The transforms
  are `TxTransform` and `RxTransform`.
- **The device is one object** without parts of its own on the heap: 5 blocks
  in place of 40 with the product on the heap, 2 with it in static storage,
  and 3 KiB less flash (`tp1-small`).
  - The `create*StackPort()` functions return a `BusMedium` in place of a
    `std::unique_ptr<BusAccessStackPort>`; code that passes the result on
    needs no change.
  - `KNX_TRANSPORT_CONNECTIONS` (1) says how many transport connections the
    device accepts at once; `ConnectionTable::init()` takes no number.
  - `DeviceObject::setOrderInfo()` keeps a view of the text, which must outlive
    the device, and `setSerialNumber()` refuses anything but six octets.
  - `BusAccessUnit` and the standard interface objects are final, and an
    `InterfaceObject` is not deleted through its base.
  - After a failed `EndpointRuntime::start()`, call `stop()` before the next.
- One error type, `util::ErrorCode`, in every `Result`.
- **Datapoint types are C++ types**, `application::dpt::Temperature`. A port
  names only that, and its value type follows: drop the value type argument of
  `CommandPort`, `StatePort` and `StateInOutPort`, and write `dpt::X` for
  `dptids::X`. `dpttags`, `DptTraits`, `DptMainType`, `DptValue` and
  `encodeDptValue()` / `decodeDptValue()` are gone. `DptId` is two plain
  numbers. A group object of its own takes `dpt::X::descriptor` and is read and
  written with `get<dpt::X>()` and `set<dpt::X>(value)`. In object views, `dpt`
  is a descriptor too. `dpt::HvacMode` is 20.102, `dpt::TimeOfDay` 10.001,
  `dpt::Date` 11.001 and so on: the names that meant a main type with one
  sub-type now mean that sub-type, which ETS shows.
- The export JSON has `payloadBits` instead of `valueType`.
- **A received frame is passed up without a wrapper and without a second
  queue.** `network::NDataFrame` is gone: the network layer's interface uses
  `datalink::LDataFrame`, whose `hopCount` is the only one. The transport
  layer no longer queues frames, which only happened without a receive
  callback, that is never in a running stack: `popReceivedFrame()` and
  `KNX_TRANSPORT_RX_QUEUE` are gone, and with them up to 2 KB of RAM.
- **A save writes only what changed**: nothing when the state is as stored,
  and a single changed record in place, so that a parameter written at run
  time no longer rewrites the whole configuration in flash. The storage format
  is the same. A storage backend of the product's own has to implement
  `ObjectPersistence::matchesById()` to get this, and works as before without.
- **The optional interface objects are a feature of their own**,
  `KNX_ENABLE_REFERENCE_OBJECTS`: on by default, selected by KNXnet/IP and the
  coupler role, and off in the `tp1-small` and `tp1-standard` profiles, which
  saves about 4.5 KiB of flash. A TP1 product on one of those that calls
  `setReferenceInterfaceObjectTypes()` no longer compiles until its
  configuration sets `CONFIG_KNX_ENABLE_REFERENCE_OBJECTS=y`; the error says so.
- **One path for a property access.** `application::PropertyGateway` checks and
  routes for the classic and the extended services, over the interface
  `PropertyBackend`; the read, write, description and function property
  providers of the services and of `BusAccessStackPort` are gone, as are
  `registerPropertyObject()` and `DeviceObject::setInterfaceObjectList()`.
  `PropertyHandler` has two new members, so a table with positional initialisers
  has to be adapted.
- Configuration made before `init()` is the factory default.
- Group objects transmit on their first association only.
- Property reads are refused below the access level the profile requires.
- ESP32 parts with one timer per group drive it at register level (with an
  ESP-IDF that names the count, such as 6.1; the driver is used otherwise).
- **Datapoint types have the standard's names**, and there is one of each:
  `dpt::Temperature` is `dpt::ValueTemp`, `dpt::Percent` is `dpt::Scaling`,
  `dpt::Bool` is 1.002 and no longer DPT 1 in general (`dpt::Bit`). Their values
  are in namespace `value`: `Dpt251Value` is `value::ColourRGBW`, `Dpt20Mode` is
  `value::HVACMode`.
- Percentages, angles and other numbers that are scaled on the bus are types of
  their own (`value::Scaling::of(50)`), also inside colours and positions; modes
  are enumerations and status octets are structs of flags.
- Texts are `value::Text<N>`, stored in place, instead of `std::string`. One that
  is too long is cut.
- A `DptId` without a sub number has `kAnySub`, not 0: 14.000, 15.000 and 16.000
  are types, and were exported to ETS as "any DPT 14".
- A value of another size than the datapoint type's is always
  `ErrorCode::SizeMismatch`; a longer one was `InvalidParameter` and a shorter
  one `DecodeFailed`.
- `GroupObject::get<>()` and `set<>()` take the object's own datapoint type or
  its main type in general, and refuse another sub-type.

### Removed

- `percentToScaling()` and `scalingToPercent()`, the overloads of `encode()` and
  `decode()` that took a value's parts, and `constants::dpt`.
- `KNX_DPT_TIME`, `KNX_DPT_STRING`, `KNX_DPT_COLOUR` and `KNX_DPT_ACCESS`: a
  type that a product does not name costs nothing, so there was nothing to
  switch off. `KNX_DPT_FLOAT` stays.
- `DeviceObject::setDescription()` and `getDescription()`: no property read it.
- The old ESP32 TPUART backend. The new TP-UART2 backend has no ESP-IDF UART
  HAL.
- `ObjectPersistence::listKeys()`. A storage backend of the product's own drops
  it and implements `isEmpty()` instead, which the first start asks; without
  it, a store that holds no schema version is erased at that start.
- The previous parameter model; see the
  [product authoring guide](docs/reference/product_authoring_guide.md).

### Fixed

- **Telegrams damaged now and then in reception on ESP-IDF 6** (bit-bang
  backend). FreeRTOS runs from flash there, and so do its critical sections,
  which held the bit timing up for tens of microseconds; the backend now selects
  `FREERTOS_IN_IRAM` (`KNX_TP1_BITBANG_RTOS_IN_IRAM`, some 10 KiB of RAM). The
  AES peripheral's interrupt is allocated before the bus opens and no longer at
  the first secured telegram. What an application has to do about its own
  drivers is in the bring-up guide, Step 5.
- **ETS could not download again to some secured devices** ("Device is secured
  with a key not known within this project"). ETS synchronises the Data Secure
  sequence numbers twice within half a second, and the second request was
  dropped, as a device answers one per second at most. That went unnoticed until
  the number the device had stored was ahead of the one ETS uses, for example
  after a download by another tool. The answer now waits for the second to pass.
- **A telegram received while the device was sending is answered.** One that
  ended while a telegram of the device's own was on its way was handed up from
  inside that send, where its acknowledgement and its answer found the link busy
  and were dropped. A management request was then lost now and then, the more
  often the more the device sends, and the tool had to repeat it or gave up. Such
  a telegram now waits until the send is over. The IP interface bridge leaves the
  line a pass between two telegrams for the same reason.
- **The answer to a read now reaches the application.** A group value response
  accepted by an object with the update flag (U) changed the stored value, but
  no handler was called, so "read on init" had no effect on the device. It is
  now handed to the port's handlers like a write.
- **Cyclic sending of a state that never changes.** It only began after the first
  `publish()`, so a contact that stayed as it was after a restart was never
  sent. `setValue()` gives a port its value without sending it and begins the
  interval. A cyclic telegram now asks the state provider for the value, as a
  read does, instead of repeating the last one published.
- `dpt::Percent` (DPT 5.001) was described as 0 to 100. It is the octet on the
  bus, where 255 is 100 %; a product that published 100 showed 39 %. It is now
  `dpt::Scaling` with a value in per cent.
- **A small value of a one-octet type is sent in an octet of its own.** A value
  below 64 of DPT 5, 20, 21 and other 8-bit types went out in the short form
  that belongs to types of up to 6 bits, and receivers that check the length,
  ETS among them, did not take it. Raw sends with `sendGroupValue()` have no
  datapoint type: pass `GroupValueForm::WholeOctets` for such a type. The
  Selector flag of the group object diagnostics write is honoured.
- **Communication flags and priority set in ETS take effect.** They were
  accepted and read back, but the device kept its own. They apply at the end of
  the download and after every restart, and a change made through `PID_TABLE`
  is now stored too.
- Telegrams of a group object go out with the object's priority. All went out
  as low, also those of a port declared with `WithPriority`, whose priority is
  now in the product file as well.
- Read on initialisation asks on the address the project linked. It used the
  one the firmware had set, so after an ETS download it asked for nothing.
- In Security Mode a management write without the Tool Key was dropped in
  silence, so a tool took the device for dead. It is still not carried out, and
  now gets the negative answer of its service (*access denied*). A plain
  `A_Authorize_Request` is answered, as its access policy requires.
- `PID_ROUTING_COUNT` was stored and never used: every frame left with hop
  count 6. It is now the hop count of what the device sends, in the format the
  standard gives it (bits 6 to 4), and 7 (unlimited) can be sent. A value
  stored by an earlier version is not in that format and reads as the default.
- A persisted property of the Device Object written by itself, such as
  `PID_ROUTING_COUNT` or `PID_MAX_RETRY_COUNT`, was lost at the next restart
  unless something else in the same session caused a save.
- Data races between the receive task and `loop()`, among them a restart
  during a save that could write the same bank twice.
- A TP1 transmit handover race that could stop all sending.
- `FlashLog`: records of an older life behind the end of the log could become
  readable again and win over newer ones. The bank is now closed when what
  follows the log is not blank.
- Closing a tunnel could hang for a keepalive interval.
- Several DPT codecs encoded or decoded values wrongly.
- `A_MemoryExtended_Write` and `_Read` take as many octets as fill the reported
  maximum APDU length; one fewer was the limit, and BusForge's download to a
  55-octet device was refused with F4h. A response could in turn be built one
  octet too long, and was then not sent: it now gets the negative answer.
- After a restart the group address table and the group object table read as
  zeros from memory until the next download, so a tool that compares a device
  with its project saw a difference. Both now read as they were downloaded.
- A product file states the default content of the parameter segment (`<Data>`).
  A full download writes every octet of it, also those of parameters it does not
  show; BusForge refused one without. **Every ETS product changes: raise its
  application version.**
- A TP1 backend of the product's own that did not call the queue notify callback
  was looked at only every 10 seconds on a platform with a receive task.
  `Tp1MediumBackend::setQueueNotifyCallback()` now returns whether the backend
  notifies; an override has to return `true`.
- `find_package(KNstaX)` finds ZLIB by itself, and the target asks for C++23.
- An extended function property request with a property identifier above 255
  reached the property with the identifier modulo 256.
- The ETS product gave text and colour objects (DPT 16, 19, 232 and others)
  the size of one byte. The size is now that of the datapoint type.
- With a change threshold, a DPT 9 value that became "invalid data" was not sent.
- The stack did not compile with Clang or with ESP-IDF 5.3, both documented as
  supported.
- A received value of another size than the datapoint type's no longer replaces
  the group object's value: one octet for a two-octet type used to be stored and
  passed to the application. Unused bits of a type of less than an octet are
  dropped instead of being kept and sent on. Setting or sending a value of
  another size is an error too.

### Security

- A cEMI frame, for example in a KNXnet/IP routing telegram, could make the
  decoder read one octet past the end of the received data. The frame was then
  refused.
- Sending a value longer than an APDU, for example with `sendGroupValue()`,
  wrote past the end of a buffer and reported success. It is refused now.
- Importing a crafted `.knxprod` could read far past the end of the file (host
  tools only).
- `PID_BACKBONE_KEY` could be read in plain. Keys and password hashes are now
  never readable, and are written only with the Tool Key.

## [0.3.0-alpha] - 2026-08-20

The first public state of the repository; it was not tagged.

[Unreleased]: https://github.com/samakinen/KNstaX/commits/main
