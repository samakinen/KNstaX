# Design: the remaining conformance gaps and stack optimisations

> A design record: the status line is current, the body is the plan and, later, the history of the
> work. See [the index](README.md) for where the current reference is.

| | |
|---|---|
| Status | **In progress**, 24 December 2026: phase A, most of phases B and C, and the size work of §8 done (§7); KNXnet/IP Device Management v1 (plain and secured) and PHYS_IACK done too; its version 2, the cEMI Server object and some structural optimisations open. Saves write only what changed (O8). Bench checks of §5 not run (no bus) |
| Goal | KNstaX feature complete for the profiles it presents (System B 07B0 on TP1, KNX IP Device Class C, the TP1 coupler), as close to the specification as the hardware at hand allows, and leaner on the hot paths |
| Builds on | [knx_conformance_status.md](../reference/knx_conformance_status.md) "Known gaps", [tp1_bitbang_isr.md](../reference/tp1_bitbang_isr.md) §9, [cortex-m-tpuart2-support.md](cortex-m-tpuart2-support.md) §3.8, [memory-reductions.md](memory-reductions.md) |

## 1. Problem

The gaps are spread over three documents written at different times, and some of their entries are
already done. This record puts the remaining ones in one list, checked against the code at
`c88cead`. For each it says whether something real stands in the way or whether the gap was just
deferred, and orders the work.

Constraint for the first phases: **no KNX bus is available.** Every package below is therefore split
into what can be built and proven on the host now (unit tests, the virtual TP1 line, the `xknx`
interop harness, the size gate) and the bench check that follows when the bus is back.

### 1.1 Already done, though listed as open elsewhere

| Item | Where it was listed | State |
|---|---|---|
| A_Key_Write, access levels keyed by ETS | firmware review notes | Implemented (03_03_07 §3.5.8), persisted, reset by Master Reset |
| Flaky virtual-time tests | firmware review notes | `VirtualPlatform` runs tasks as fibres on virtual time; deterministic |
| Extended property services on a shadow store | firmware review notes | One property model; `PropertyStore` deleted |
| TP-UART backend | firmware review notes | Rewritten, validated with ETS6 and Data Secure on hardware |
| Filter table, memory-mapped (Type 3) load | firmware review notes | Implemented: load state machine, MCB, CRC, persistence, memory window writable only in Loading (`filter_table_load_control.cpp`) |
| KNXnet/IP tunnelling server | conformance status, "Not implemented" | **The status document is wrong**: `TunnelingServerEndpoint` (UDP, 03_08_04) and `Tp1IpInterfaceBridge` exist and are tested against `xknx`. No TCP, no secure server session. Fix the document (W0) |

## 2. The gaps: real reason or just deferred

**Verdict** says why the gap exists today: *deferred* means nothing technical stands in the way;
*information* means a specification question has to be settled first; *hardware* means it cannot be
verified without a bus, a chip or a measurement; *out of profile* means it should stay absent.

### 2.1 Application layer and interface objects

| # | Gap | Verdict | Evidence | Size |
|---|---|---|---|---|
| G1 | Property read/write levels are 0/0 for every property | **Deferred**, and it becomes a bug once keys exist: after any A_Key_Write every property write needs level 0, where Profiles §9.1.2.6.2 lets lower levels write some (PID_PROGMODE is 3/2) | `property_kernel.hpp:540`, checks at `property_services.cpp:214`, `property_ext_services.cpp:211` | S–M |
| G2 | `A_PropertyExtDescription_Response` reports DPT 0.0 | Deferred. Allowed by the standard ("if no DPT is available"), so it is quality, not conformance | `property_ext_services.cpp:337` | S–M |
| G3 | `A_PropertyExtValue_InfoReport` never sent | **Information**: Profiles lists it M for Data Secure, but no code says which properties report, when, or to whom (connectionless, to which address, secured how) | enum only, `apci_services.hpp:71` | M |
| G4 | `A_SystemNetworkParameter_Read` answers at once instead of after a random 0–1 s | Deferred. Matters when ETS scans and several devices are in programming mode | `management_server.cpp:1146` | S |
| G5 | `A_SystemNetworkParameter_Write` absent | Deferred. Nothing in a download needs it | no case in `management_server.cpp` dispatch | S |
| G6 | `A_Link_Read/_Write/_Response` absent | Deferred. Part of a complete coupler profile | absent | M |
| G7 | cEMI Server object (type 8) declared, not wired | Deferred. The interface bridge is already the cEMI server; it passes L_Data only and drops M_Prop* and M_Reset | `tp1_ip_interface_bridge.cpp:177` | M |
| G8 | Profile-foreign services (UserMemory, UserManufacturerInfo, DomainAddress Read/Write, GroupPropValue/LTE) | **Out of profile** for 07B0 on TP1/IP. Today they are forwarded to the product's receive callback, and 0x2C0–0x2C6 are masked into one group | `application_layer.cpp:208`, `apci_services.hpp:257` | S |
| G9 | Memory-mapped programming mode (0x0060) | **Out of profile**; the conformance document already records why | | — |

### 2.2 TP1 data link and physical layer

| # | Gap | Verdict | Evidence | Size |
|---|---|---|---|---|
| G10 | A frame with no ACK window (destination FFFFh) is confirmed by polling the medium state; abandoned after arbitration loss it is reported as sent. The stray "None" outcome still advances the MAC's outcome sequence, so it can be credited to the **next** frame | **Deferred**. The ISR already emits a terminal event for every outcome; the information is lost in the task-side pump and the MAC | `tp1_mac_physical.cpp:163,193`, `:443`, `bitbang_driver_timer_isr_espidf.cpp:452,499` | M |
| G11 | The ACK-window rule exists twice (ISR and MAC), and the codec carries the cEMI ack/confirm flags in TP1 control bits 1..0, which 03_02_02 fixes at 0, only because the MAC reads its decision from there | Deferred; goes with G10 | `bitbang_driver_timer_isr.hpp:654`, `frame_codec.cpp:85` "KNOWN DEVIATION" | (G10) |
| G12 | Two copies of the event pump (ESP-IDF driver, host virtual driver), already drifted (`DataByte` only on the host, `FramingError` only on target) | Deferred | `bitbang_driver_timer_isr_espidf.cpp:283-576`, `test/common/virtual_bitbang_tp1_driver.hpp:230-360` | M |
| G13 | No bus-access fairness (03_02_02 §2.3.4: random start within < 3 bit times) | Code: deferred. Verification: **hardware** (08_02_02 §10.1.2) | `bitbang_driver_timer_isr.cpp:195` | S |
| G14 | Reaction latency per board defaults to 0 | **Hardware**: a measurement, then one Kconfig value per board | `KNX_TP1_BITBANG_REACTION_LATENCY_US` | S |
| G15 | TP-UART2 §3.8 items 1–5 (interleaved `U_AckInformation`, its deadline, BUSY half of `U_MxRstCnt`, `L_Data.con` for FFFFh, BUSY over the chip's own ACK) | **Hardware**: each needs the chip on a bus | cortex-m-tpuart2-support.md §3.8 | S each |
| G16 | NCN5120 backend | **Hardware**: no board | `TpUartFamily` prepared | M |

### 2.3 Coupler

| # | Gap | Verdict | Evidence | Size |
|---|---|---|---|---|
| G17 | PHYS_IACK computed but not applied: the backends decide the individual acknowledge in the receive interrupt | Deferred. The point-to-point rule needs only the port, the role, the own subnetwork/area, PHYS_FRAME and PHYS_IACK, all known before the ACK slot, so it fits an ISR-readable filter like `GroupAckFilter` | `coupler_routing.cpp:400-427`, `two_port_coupler.cpp:156` | M |
| G18 | `PID_*_LCCONFIG` / `LCGRPCONFIG` reach the live policy only when the application calls `syncRouterRoutingConfig()` | Deferred. `GenericInterfaceObject::setWriteObserver` exists and is used for `PID_BACKBONE_KEY` | `device_management.cpp:615`, `:771` | S |
| G19 | `PID_L2_COUPLER_TYPE` (59) and `PID_HOP_COUNT` (61) not persisted, not read | **Information**: does ETS write them, and what does PID_HOP_COUNT govern (03_05_01 Router Object) | `interface_object_manager.cpp:150` | S |
| G20 | System broadcast cannot be told apart on TP1, so `ROUTE_LAST` is unreachable | **Information**: the TP1 frame carries no flag; the cEMI side classifies by APDU service (`netip::isSystemBroadcast`). Whether a TP1 coupler should do the same is a spec question | `coupler_routing.cpp:121` | S |

### 2.4 KNX IP

| # | Gap | Verdict | Evidence | Size |
|---|---|---|---|---|
| G21 | KNXnet/IP Device Management server (DEVICE_CONFIGURATION_REQUEST/ACK, connection type 03h), mandatory for Device Class C | **Deferred**, and the largest real gap: on a secured backbone it is the only way to give the device its backbone key. Client side exists; the tunnelling server refuses any CRI but 04h | `tunneling_server_endpoint.cpp:227` | M plain, L secure |
| G22 | Secure session **server** (SESSION_REQUEST/RESPONSE/AUTHENTICATE as server); `SecureSession` is client-only | Deferred; needed by G21 on a secured backbone and by a secure tunnelling server | `secure_session` takes `serverPublicKey` | L |
| G23 | KNXnet/IP over TCP (server) | Deferred; optional for Class C, required for secure tunnelling servers in practice | | M |

### 2.5 Found during this survey: group transmission on every associated address

`GroupRuntime::emitGroupValueForObject` (`group_runtime.cpp:363-400`) looks up **all** group
addresses associated with the object and sends one A_GroupValue_Write on each; responses
(`:471-503`) do the same. In KNX a group object transmits on one address, its sending address, and
the others are listen-only: 03_03_07 maps the object's ASAP to one TSAP when it sends. Products with
an object linked to two groups send twice per publish today, and write into a group they should only
listen to.

**Verdict: a correctness defect, G24, first in the order.** Before the fix, settle how the sending
address is recognised in a System B association table written by ETS6: by table order (the first
association of the ASAP, which is what other open implementations do) or otherwise. That can be done
without a bus: read back an ETS6-written association table from a device's persistence through the
programmer, from a project in which one object has two group addresses with a non-lowest one marked
as sending.

The send path also caps an object at 32 associations (`BufferTooSmall` above that), which the fix
removes because it needs only the first match.

## 3. Optimisations

Survey of `c88cead`, after the reductions in [memory-reductions.md](memory-reductions.md); nothing in
it repeats what that record did or rejected. APDU sizes 15 / 55 / 254 B for tp1-small / tp1-standard
/ full. None changes bytes on the wire.

| # | Finding | Profiles | Estimated gain | Size |
|---|---|---|---|---|
| O1 | Inbound group event queue slots sized by `MAX_APDU_LENGTH`, not by `MAX_GROUP_OBJECT_PAYLOAD_BYTES` (`group_runtime.cpp:47`); two more APDU-sized stack copies per telegram | ESP32/full, standard | ≈1.9 KB RAM on full (8 × 260 → 8 × 22), ≈300 B on standard, ≈1 KB memcpy per telegram on ESP32 | S |
| O2 | Deferred auto-responses use `std::vector` (`group_runtime.hpp:139`): an allocation per answered read, before the capacity check; a post-lock allocation under `init_only` | all, when Deferred is used | no run-time allocation; ≈80 B static | S |
| O3 | A received frame is copied ≈4 times on its way up (ring → `_rxFrame` → `NDataFrame` holding a whole `LDataFrame` → `TDataFrame` → `ADataFrame`) | all | ≈800 B RX-task stack on full, ≈90 B on small; three memcpys per frame | M |
| O4 | A transmitted frame is held in ≈5 places (`ASendPipeline`, `_connectedSendOperation.payload`, `ConnectionTable::pendingData`, `NetworkLayer::_txOperation`, the encoded frame) | all | ≈780 / 200 / 60 B RAM full / standard / small | M |
| O5 | The duplicate-frame cache copies every frame's TPDU, including frames then filtered out (`tp1_data_link_layer.cpp:523,740`) | all | APDU + 2 B RAM and a copy per bus frame; replaced by header + length + 32-bit hash | S |
| O6 | Group dispatch scans the association table up to four times per telegram (`group_runtime.cpp:779,788,823,832,892`) | all | 2–3 O(n) scans per telegram | S |
| O7 | `FlashLog::latest` CRCs every intact version of an id; `liveBytes` is O(n²); a bank erase does ≈23 full scans | bare metal | boot and save time; one pass with an id → offset index built at mount (≈120 B) | M |
| O8 | Every save rewrites the whole persisted state into the other bank (≈0.9 KB of log per save on the reference device; at least two per download; one per `setParameter` and per individual-address write); on NVS the bank swap defeats NVS's own skip of identical values | all | flash wear and save time several-fold lower; needs a commit record and a schema bump | L |
| O9 | Warning-level logs on normal per-telegram events (write to an object without W, queue drops: `group_object.cpp:402`, `group_runtime.cpp:692,730`); a UART log line blocks ≈9 ms at 115 200 Bd | ESP32 | latency on busy lines | S |
| O10 | `GenericInterfaceObject` stores values in `std::map<PID, std::vector>` and allocates 3–5 times per property write; bindings return `std::vector` | IP, coupler | no run-time allocation on IP builds | M |
| O11 | `std::function` left outside the product layer: `ConnectionState::EventHandler` (never set), `ConnectionTable::ClosedObserver`, `ApplicationProgramObject` | all | 16–32 B RAM, a few hundred B flash; follows the guidelines | S |
| O12 | Classic and extended property services duplicate the request handling and copy the value twice | standard, full (Data Secure selects both) | ≈1–1.5 KB flash | M |

## 4. Work packages and order

Each package lands on KNstaX `main` on its own with host tests, both firmwares built against it
(Habinari: every variant and its host tests; H8i8o: firmware and the size gate), and the conformance
document updated in the same commit. Packages that change bytes on the wire say so; every other
package treats a changed expected byte in an existing test as a regression.

### Phase A: correctness (host-provable now)

- **W0 Conformance document.** Correct the tunnelling-server row; add G24 until it is fixed; link
  this record.
- **W1 Sending address only (G24).** First settle the recognition rule (§2.5). Then
  `emitGroupValueForObject` and the response path use one association, found by a single scan
  that stops at its first match; the 32-entry buffer goes. **Changes the wire** (fewer telegrams).
  Tests: an object with two associations sends once, on the sending address; receive on both still
  updates it.
- **W2 Property access levels (G1).** One packed `uint8_t` (read << 4 | write, wire numbering)
  in `PropertyHandler` and `PropertyDeclaration`, about 177 declarations, values transcribed from
  Profiles §9.1.2.6.2 and 03_05_01 (≈180 B flash). `describeProperty` reports them; the write
  services already compare. Tests: a keyed device at level 3 may write PID_PROGMODE and nothing
  that needs a lower level; an unkeyed device still grants level 0 (no behaviour change for
  products that never write keys).
- **W3 One TX outcome per frame (G10, G11).** The pump turns every terminal ISR event into exactly
  one outcome event (`TxComplete` → new `Tp1AckClass::NoWindow`, `TxAckResponse` → its class,
  `TxArbitrationLost` → `None`); the MAC drops `_txAckRequested` and its copy of the rule and always
  waits for the outcome sequence to move. The codec stops writing control bits 1..0 (**changes the
  wire**: the two reserved bits become 0, as 03_02_02 requires). TP-UART: its `L_Data.con` is
  already an outcome; with FFFFh the absence of a confirmation (§3.8 item 4, unverified) would need
  a backend-side `NoWindow` after the frame's echo, so the TP-UART half keeps today's polling until
  the chip shows what it does. Tests first: arbitration loss to FFFFh reported as failed; a stray
  outcome not credited to the next frame (the race, reproduced on the virtual line).
- **W4 One event pump (G12).** `BitBangEventPump<Hooks>` in a shared header over
  `BitBangDriverTimerIsr::popMessage`, with hooks for logging, diagnostics and locking; both drivers
  use it. Do it together with W3, which changes both pumps anyway.

### Phase B: cheap optimisations

O1, O2, O5, O6 (largely done by W1), O9, O11, and the FlashLog index of O7. Each is small, local and
host-testable; the size gate records the RAM and flash for tp1-small, and Habinari's map for full.

### Phase C: compliance additions

- **W5 SystemNetworkParameter (G4, G5).** A deferred-answer slot in `ManagementServer` (one pending
  response, a due time from a seedable random source shared with W7), polled from the stack's
  `loop()`; the write for the parameters the read supports.
- **W6 Router Object write observer (G18).** Apply LCCONFIG/LCGRPCONFIG on write; since ETS writes
  them during a download, apply on load-state transition to Loaded rather than per write, so no
  half-written configuration goes live.
- **W7 Bus-access fairness (G13).** A jitter of 0 to < 3 bit times added to the idle wait in
  `send()` (task context), and a small xorshift seeded from the timer for ISR-side restarts;
  seedable so the virtual line stays deterministic. Bench: 08_02_02 §10.1.2.
- **W8 DPT in property descriptions (G2).** Two bytes per declaration next to W2's level byte,
  filled where 03_05_01 names a DPT.
- **W9 Individual acknowledge filter (G17).** `IndividualAckFilter` beside `GroupAckFilter`
  (role, own subnetwork/area, PHYS_FRAME, PHYS_IACK), refreshed by the coupler, read by both ISRs; NACK
  through `ACK_BYTE_NACK` / the TP-UART NACK bit.
- **W10 A_Link services (G6)** for the coupler profile, and, after settling G19 and G20, the two
  Router Object properties and system-broadcast classification on TP1.
- **W11 Profile-foreign services (G8).** Drop them in the application layer instead of forwarding
  them to the product, and decode 0x2C0–0x2C6 exactly so nothing is mistaken for another service.

### Phase D: KNX IP

- **W12 Device Management server, plain (G21).** Generalise the tunnelling server's connection
  handling (CONNECT, heartbeat, sequence, ACK) to accept connection type 03h; DEVICE_CONFIGURATION_
  REQUEST carrying M_PropRead/M_PropWrite/M_Reset to `InterfaceObjectManager`, with server-side
  decoders beside the existing client codecs. Tests against the existing `DeviceManagementClient`
  and `xknx`.
- **W13 Secure session server (G22)**, then secure Device Management over it, which closes the
  secured-backbone commissioning gap; TCP (G23) as the transport ETS uses for secure sessions.
- **W14 cEMI Server object (G7).** M_PropRead/Write/Reset on the interface bridge against a live
  type 8 object.
- **W15 InfoReport (G3).** Settle the trigger and destination in 03_03_07 and the Data Secure
  profile first; implement only what the text requires.

### Phase E: structural optimisations

O3 and O4 (frame views instead of copies, borrowed TX frames), O12 (one property service core with
two header codecs), O10 (fixed storage for generic objects) and O8 (incremental persistence with a
FlashLog commit record; the power-cut proof is redone before it lands).

### Not planned

RF, Powerline and NCN5120 until hardware exists (G16); BCU-specific services and memory-mapped
programming mode (G8, G9); LTE and A_GroupPropValue unless a product needs LTE addressing.

## 5. Bench checks once the bus is back

In addition to the lists in the reference documents:

1. W1: an object with two group addresses sends once, on the sending one (bus monitor in ETS6).
2. W2: a keyed device in ETS6: download still works; level-dependent writes behave as described.
3. W3: control bits 1..0 are 0 on the wire; ETS6 download unaffected; a frame to FFFFh with the line
   held busy is reported as failed.
4. W7: 08_02_02 §10.1.2 (50 and 53 bit times) with fairness on.
5. G14: reaction latency measured per board and set.
6. G15: TP-UART2 §3.8 items 1–5.
7. W9: a TP-UART coupler with PHYS_IACK = 3 NACKs a frame to its own address (the chip
   acknowledges that address by itself).
8. W12/W13: ETS6 adding a Habinari IP device to a secured backbone: the secure session over TCP
   (FDSK as Device Authentication Code), the backbone key and passwords written through it, then
   secured routing.

## 6. Open questions (answered 4 December 2026)

Settled from The KNX Standard v3.0.0:

- **G24.** 03/05/01, Association Table Realisation Type 6: "In case of
  transmission the first matching entry in the Association Table shall be
  used"; "No other sorting shall be required". 03/03/07 §2.2.2: the other
  ASAPs on that TSAP are updated locally.
- **G3.** 03/03/07 defines A_PropertyExtValue_InfoReport as an unconfirmed
  point-to-point report that the receiver "shall not respond" to, and names no
  sender, trigger, destination or property; the Data Security profile's test
  column reads "To be completed". Nothing to send; a received one is not
  answered. Confirmed 24 December 2026: the Data Security conformance tests
  (v1.11, §4.4) require exactly that, receiving without a reaction, and
  03/04/01 §4.3.1 makes the service optional. Their frames are a host test.
- **G19.** PID_L2_COUPLER_TYPE and PID_HOP_COUNT are set by the tool
  (DMP_InterfaceObject_Write_R); PID_HOP_COUNT is the hop count used towards
  media without one. Kept and persisted.
- **G20.** TP1 is a closed medium without the system broadcast mode (03/03/03:
  "KNX closed media ... only support the broadcast communication mode");
  ROUTE_LAST applies towards PL110 and RF only. No change.
- **G6.** A_Link is E-Mode device linking (Volume 6); Coupler Model 2.0 asks a
  coupler only for the Type 3 filter table. Out of profile.
- **G4.** 03/05/02 §2.17.1.4: "between 0 s and 1 s". A_SystemNetworkParameter_
  Write is defined only for the RF Medium Object.
- **G13.** 03/02/02 §2.3.4 gives no window beyond "< 3 bit times".
- **G1.** Volume 6 Annex A (07B0h, 57B0h, the coupler column) and the Data
  Security profile; transcribed into `property_access_levels.hpp`.

## 7. Progress (4 December 2026)

All on KNstaX `main`, local. Host tests 172/172 after every package.

| Package | Commit | Notes |
|---|---|---|
| W3, W4 | `TP1: one outcome event per frame...` | `BitBangEventPump` shared by the ESP-IDF and virtual drivers; `reportsEveryTxOutcome`; control bits 1..0 cleared in the ISR core |
| W1 (G24), O1, O2, O6, O9 | `Group objects transmit on their first association only` | **Changes the wire**: one telegram per publish instead of one per association |
| — (found on the way) | `Application Program object: private properties above 200` | The object used PIDs 14-25, general property identifiers |
| W2 (G1), W0, G3 | `Property access levels from the profile tables...` | Reads are level-checked too |
| W5 (G4, G5) | `NM_Read_SerialNumber_By_ProgrammingMode answers after a random wait` | |
| W6 (G18), G19, G20, G6 | `Coupler: configuration applied as written...` | |
| W7 (G13) | `TP1 bit-bang: bus accesses spread at random` | Kconfig `KNX_TP1_BITBANG_ACCESS_FAIRNESS`, default on |
| O11, §8 | `Smaller: unused private properties gone...` | |
| W12 (G21), plain | `KNXnet/IP Device Management server` | On the routing socket of a routing product; Device Management v1 (M_Prop*, M_FuncProp*, M_Reset). The secure session (W13) is still needed on a secured backbone |
| W9 (G17) | `Coupler: point-to-point frames acknowledged by PHYS_IACK` | The ISR form agrees with `ackPolicy()` over every role, port, PHYS_FRAME, PHYS_IACK, destination and hop count (test); no change on the H8i8o image |
| W8 (G2) | `Property descriptions carry the Datapoint Type...` | The 19 properties for which 03/05/01 names one; +112 B on the H8i8o standard image |
| W13 (G22, G23) | `KNXnet/IP Secure: the server side of a secure session` … `Secured Device Management: TCP and KNXnet/IP Secure sessions in IP routing products` | Session server, TCP endpoint (Linux and ESP32), Device Management over TCP and in sessions, PIDs 92/93 and the 008/008 key policy (PID_BACKBONE_KEY was readable in plain), IP Secure crypto through PSA on mbedTLS 4 |
| W14 (G7) | — | Set aside: no product composes the tunnelling server and interface bridge, so there is no device to carry a live cEMI Server object yet. When one does, its Device Management goes through the same server (shared channel numbers with the tunnelling connections) |
| O10 | `Generic interface objects: storage set aside at construction` | No allocation on reference-object reads and writes; the H8i8o images 972 B smaller |
| O3 (rest), O4 | [Open extension points](open-extension-points.md), section 2 (25 December 2026) | Received telegrams are handled in the buffer they were decoded into; the network and transport layers keep no copy of one being sent |
| O3 (part), O12 | [Open extension points](open-extension-points.md) (24 December 2026) | The wrapper frames and the unused transport queue are gone, and both property service families use one `PropertyGateway` |
| O7 | — | Not done, on purpose. FlashLog serves only bare-metal boards, whose flash is memory-mapped; no slow boot or save has been seen, and an index costs the H8i8o flash and RAM. It waits for a measurement that asks for it |
| O5 | — | Measured and dropped: a length and 32-bit hash in place of the TPDU copy cost 40 B of flash on the H8i8o standard image, where flash is the scarce resource, to save heap nobody is short of |
| O8 | `Save only what changed` (24 December 2026) | Smaller than planned here, and without a commit record or a schema bump. A save compares the state with the active bank: unchanged, it writes nothing; one changed record is written in place, which is atomic in every backend; two or more go into the other bank as before. So a `setParameter`, or a second save at the end of a download, no longer rewrites everything. A download that changes several records still does. +394 B of flash on `tp1-small` (Cortex-M3) |
| §8 | `Optional interface objects as a feature...` (24 December 2026) | `KNX_ENABLE_REFERENCE_OBJECTS`, selected by KNXnet/IP and the coupler, off in the `tp1-*` profiles; `ObjectPersistence::isEmpty()` in place of `listKeys()`. KNstaX flash on `tp1-small`: 85,149 to 80,183 B (Cortex-M3), 88,330 to 83,059 B (Cortex-M0+). The new `host-tp1` profile runs the host suite in that shape |

Not done: W10's LTE services, W11
(kept: profile-foreign services still reach the product, which the standard
allows), W12's cEMI Transport Layer (Device Management v2), W14 (cEMI Server
object, see above), the secure tunnelling server, O7, which
waits for a measurement that asks for it.

## 8. The H8i8o flash budget

The H8i8o standard variant (GD32F103, Data Secure, 120 KiB for the image) had
88 B free at `c88cead`. Phase A added about 1 KiB and overflowed it by 944 B.
Recovered: the Application Program object's eleven unused private properties
(handlers, persisted records, the string writer that allocated), the unused
`ConnectionStateMachine` event handler and two other `std::function`s, and a
packed, feature-gated access-level table. Result: 121,568 B, 1,312 B free.
Since then a save that writes only what changed (O8) and other fixes took it to
121,840 B; leaving out the optional interface objects and the key names brought
it to 117,044 B, 5,836 B free (24 December 2026).
Any further package that reaches `tp1-small` must be measured against this.

## 9. Open questions (as first written)

- **G24:** how ETS6 orders a System B association table, so the sending address can be recognised.
- **G3:** which properties send `A_PropertyExtValue_InfoReport`, when, and to whom.
- **G19, G20:** Router Object PIDs 59 and 61, and system broadcast on a TP1 coupler.
