# KNX Data Secure

How the stack implements KNX Data Secure, what a product has to supply, and what
the options cost. Which clauses of the standard are covered, and what has been
validated against ETS6, is in the
[conformance status](knx_conformance_status.md#knx-secure).

Data Secure is built in with `KNX_ENABLE_SECURITY`. ETS commissions it: it opens
a secure session with the device's factory key, replaces that key with its own,
downloads the key tables and switches Security Mode on.

## What a product supplies

1. **A Factory Default Setup Key (FDSK)**, unique to the device, as
   `SecureCommissioningOptions::factoryToolKey`. It is not in the firmware image,
   which is the same for every device.
2. **The device certificate** for the installer: the serial number, the FDSK and
   a check code in Base32, made by `security::formatDeviceCertificate()`. ETS
   asks for it when the device is added to a secure project.
3. **Random numbers.** ESP-IDF has a hardware generator. On a part without one,
   `security::SeededRandom` runs AES-CTR from whatever noise the board collects,
   and `CooperativeHooks::randomBytes` hands it to the stack.
4. **Persistent storage.** Keys and sequence numbers have to survive a restart.

A product that makes its FDSK at the first start keeps it in the product key
range of the persistence layer. Neither a factory reset nor a change of the
storage schema erases that range, so the certificate on the label stays valid.
After a factory reset the FDSK is in force again.

`CONFIG_KNX_MAX_APDU_LENGTH` must be at least 55 on TP1. A secured APDU is 13
octets longer than the plain one, and a key table entry does not fit in 15. 55 is
also the largest APDU a TP-UART2 can carry.

`KNX_ENABLE_SECURITY` selects the extended property services, the extended memory
services, the function properties and the group object diagnostics. ETS needs the
first three to load a secure device, and the last to write a secured group
address from its Group Monitor through an interface that cannot secure telegrams.

## Key tables

The tables of the Security Interface Object are fixed arrays in the format ETS
writes, so a secure download allocates nothing. Their RAM is taken whether ETS
fills them or not. A write past the end gets a negative response.

| Option | Default | Octets each | Holds |
|---|---:|---:|---|
| `KNX_SECURITY_GROUP_KEYS` | 256 | 18 | Keys of secured group addresses |
| `KNX_SECURITY_P2P_KEYS` | 32 | 20 | Point-to-point keys of partners; ETS itself uses the Tool Key |
| `KNX_SECURITY_IA_ENTRIES` | 128 | 8 | Senders ETS lists, each with its last valid sequence number |
| `KNX_SECURITY_ZONE_KEYS` | 16 | 19 | Stored for ETS, not used by the stack |
| `KNX_SECURITY_FIRMWARE_KEYS` | 16 | 20 | Keys the firmware sets with `setGroupKey()` / `setDeviceKey()`; 0 for a device ETS commissions |
| `KNX_SECURITY_UNLISTED_SENDERS` | 16 | 8 | Sequence numbers of senders without an entry in the sender table |

The sizes a product declares in its `SecurityPolicy` are what the product file
promises ETS. They must not exceed these capacities; a `constexpr` product that
declares more does not compile.

**Senders without an entry** are partners of a device running on firmware keys,
and the partners of the previous download while ETS writes the table again. When
all slots are taken, one more such sender is refused with `InvalidSender`.
Nothing is evicted, because forgetting a sender's number would let its old
telegrams be replayed. For the same reason a download never moves a partner's
number back.

## AES

`KNX_AES_BACKEND` chooses who encrypts a block. CCM is the stack's own on every
backend.

| Backend | Where | Notes |
|---|---|---|
| `SOFTWARE` | Every target; the default on bare metal | Encrypt-only AES-128, about 0.8 KiB of flash, a context of 16 octets, about 1,500 instructions a block on a Cortex-M3. A telegram takes 3 to 8 blocks, well under a millisecond at 48 MHz |
| `MBEDTLS` | mbedTLS 2 and 3 | The library's block API; mbedTLS 4 (ESP-IDF 6) does not have it |
| `ESP_HW` | ESP32 parts with an AES block | ESP-IDF's driver |

The software backend looks its S-box up with secret data. That takes constant
time on a part without a data cache, such as a Cortex-M0+, M3 or M4, but not on a
cached CPU.

Decrypting and answering a secured telegram needs about 1.6 KiB of stack on the
task that calls `loop()`. Plan about 5 KiB in all on bare metal.

## Sequence numbers

A sequence number must never be sent twice under the same key, and a number a
partner has used must not be accepted again. Both have to hold across restarts
without a flash write for every telegram.

### Sending: a stored ceiling

The device stores a *ceiling*, not the counter. Numbers up to the ceiling may be
used without another write.

- A number above the ceiling is used only after a new ceiling,
  `KNX_SECURE_SEQ_RESERVE` numbers further on, is stored. If that write fails, the
  telegram is not sent.
- `loop()` stores a new ceiling in the background once half of the window is
  used. A failed write is tried again after 5 seconds.
- At start-up the counter continues from the ceiling. Nothing is written until the
  first secured telegram, so a device that keeps restarting does not wear its
  flash.

An unexpected reset skips at most one window of a 48-bit counter. This does not
depend on a power-fail signal.

### Receiving: a checkpoint

The last valid number of each partner, and the one for Tool Access, are written
only when they changed, and at most once per `KNX_SECURE_REPLAY_CHECKPOINT_S`.
They are also written before a planned restart and when bus power fails.

After a crash, or a power loss the board cannot signal, the telegrams accepted
since the last checkpoint could be replayed once. That ends with the partner's
next telegram or synchronisation.

### Power failure

On TP1 the stack saves the replay state by itself when the link goes down: with
the STKNX `KNX_OK` output or the TP-UART `SAVE` output. A board with an earlier
warning calls `requestPowerFailSave()`, which is safe from an interrupt; the next
`loop()` does the save, and only that one. Whether the save completes within the
board's hold-up time has to be measured on the board.

## Security failures log

`PID_SECURITY_FAILURES_LOG` counts refused telegrams by type and keeps the latest
`KNX_SECURITY_FAILURE_LOG_ENTRIES` of them. Anyone on the bus can cause a failure
without a key, so a failure never causes a write by itself:

- The log is stored when bus power fails and before a planned restart.
- For a crash there is a timer: one minute after the first failure, then twice as
  long after every save, up to `KNX_SECURITY_FAILURE_LOG_SAVE_MAX_S`. A day
  without a failure starts it over.

A crash can lose the failures counted since the last save.

## Options and write budget

| Option | Default | Range | Effect |
|---|---:|---|---|
| `KNX_SECURE_SEQ_RESERVE` | 8192 | 64 to 16777216 | One write per half window of secured telegrams sent |
| `KNX_SECURE_REPLAY_CHECKPOINT_S` | 900 | 10 to 86400 | At most one write per interval while secured telegrams arrive |
| `KNX_SECURITY_FAILURE_LOG_ENTRIES` | 4 | 1 to 8 | 16 octets of RAM and 9 octets of the record each |
| `KNX_SECURITY_FAILURE_LOG_SAVE_MAX_S` | 86400 | 60 to 604800 | Failures that never stop cost one write per this time |

A device that sends and receives a secured telegram every second, all day, writes
with the defaults:

| Record | Writes a day |
|---|---:|
| Sending ceiling | 21 |
| Partner numbers | 96 |
| Tool Access number | 0 outside commissioning |
| Failures log, with failures all the time | 1 (10 on the first day) |

On a small flash log the partner numbers dominate: ten partners at 96 writes a day
are about 9 KB. A product with a power-fail signal can set a longer interval.

## Storage records

| Key | Content |
|---|---|
| `0x11F0` | Sequence number for Tool Access |
| `0x11F1` | Sending ceiling |
| `0x11F2` | Security failures log and report flag |

At start-up the stack restores the properties, keeps the higher of the restored
and the factory sending number, takes the partners' numbers from the restored
table, and then raises the sending number to the ceiling. A Master Reset leaves
the ceiling alone, as the standard requires, and so does a change of the storage
schema.
