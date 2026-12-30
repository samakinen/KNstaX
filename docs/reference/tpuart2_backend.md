# TP-UART2 backend

`TpUartMediumBackend` connects the TP1 stack to a Siemens TP-UART2 over a UART.
This page describes the protocol as the backend uses it, its timing rules, and
what a board has to provide. [The GD32F1 port](../../ports/gd32f1/README.md) is a
complete example.

The values are from the Siemens technical manual (A6V11933793, June 2024). What
has been seen on a chip is listed under [Observed on a chip](#observed-on-a-chip).

## Division of work

| The chip | The backend |
|---|---|
| Bit timing, bus access, collisions | Frame assembly and checksum |
| Sending the acknowledge | Deciding whether a group telegram is acknowledged |
| Repeating a telegram that was not acknowledged | One attempt per telegram; the chip's confirmation is the result |
| Acknowledging its own individual address | Answering BUSY when no receive buffer is free |

The backend reports `Tp1CapabilityProfile::transceiverRepeats`, so the data link
layer does not repeat on top of the chip. A negative confirmation does not say
whether the receiver answered NACK, BUSY or nothing. For a group telegram it counts
as sent with nobody listening, for an individually addressed one as a failure.

## Protocol

The host link runs at 19200 baud, 8 data bits, even parity.

| Service | Octets |
|---|---|
| `U_Reset.req` / `.ind` | `01` / `03` |
| `U_State.req` / `.ind` | `02` / `xxxxx111`; bits 7 to 3: slave collision, receive error, transmit error, protocol error, temperature warning |
| `U_SetAddress` | `28`, address high, address low |
| `U_AckInformation` | `10`, plus `04` NACK, `02` BUSY, `01` addressed |
| `U_ActivateBusyMode` / `U_ResetBusyMode` | `21` / `22`; ends by itself after 700 ms |
| `U_MxRstCnt` | `24` and one octet: BUSY repetitions in bits 7 to 5, NACK repetitions in bits 2 to 0; 3 and 3 after a reset |
| `U_Busmon` | `05`; only a reset ends it |
| `U_L_Data` start, continue / end | `80` + index / `40` + length, each followed by one octet of the frame |
| `L_Data.con` | `8B` positive, `0B` negative |
| Frame start | `(octet & D3) == 90` standard, `== 10` extended |

More than 2 ms without an octet ends a frame. A partial frame is dropped.

The longest frame is 64 octets, which is an APDU of 55.

**NCN5120.** The family differs in a few requests: `U_SetAddress` is `F1` with a
dummy octet, and the repetition count is `F2` with three octets. `TpUartFamily` is
the place for them. Only the TP-UART2 is implemented.

## Acknowledge deadline

The chip takes `U_AckInformation` until **1.7 ms after the address-type octet**,
the sixth octet of a standard frame. The decision is therefore made in the UART
receive interrupt, as soon as that octet is in.

- Keep the UART interrupt above everything but the tick. It must not wait for a
  critical section elsewhere for longer than a fraction of that time.
- The interrupt reads the group address table in place. If the table changes at
  that moment the telegram is not acknowledged and its sender repeats it.
- While a frame waits for its decision, the main context writes nothing to the
  UART, so the acknowledge does not queue behind other octets. If the frame is cut
  off, the hold ends after 10 ms.

Once the chip has its address it acknowledges every group telegram on the line by
its own address evaluation, not only those the device listens to.

## Own telegrams

The chip passes the device's own telegram back while it is on the bus. The backend
recognises it by the source address, does not acknowledge it and does not deliver
it (`TpUartStatistics::echoesDropped`).

A telegram without a confirmation within 1 s counts as failed, and the chip is
reset.

## Link state

| Condition | Result |
|---|---|
| Two `U_State.req` in a row without an answer, or a failed reset | Link down |
| `SAVE` active for 20 ms | Link down; the stack saves the Data Secure state |
| `SAVE` inactive for 200 ms | Link up |
| Temperature warning | Degraded |
| Collision, receive, transmit and protocol error flags | Counted in the statistics |

`U_State` is polled every second while the line is idle. The board's `SAVE`
interrupt can pass on an early warning ahead of the debounce; see
[Data Secure](data_secure.md#power-failure).

## Flash erases

On a small MCU no code runs from flash while a page is erased (37 to 39 ms on a
GD32F103). There are two ways to live with that:

- **Busy mode** (`KNX_ISR_IN_RAM=n`, the `tp1-small` profile). The board masks
  interrupts during the erase, and the product passes the medium to
  `FlashLog::setEraseGuard()`. The backend puts the chip into busy mode first, so
  telegrams are answered BUSY and repeated. The erase is postponed while a telegram
  is under way. After it the backend waits for a silent line before it receives
  again.
- **The receive path in RAM** (`KNX_ISR_IN_RAM=y`). Costs about 0.8 KiB of RAM plus
  a copy of the vector table. Every handler that can run during an erase has to be
  in RAM too.

Busy mode answers for all receivers on the line, so every device sees the
repetition. Erases follow compactions of the log, which are rare outside
commissioning.

> The code that starts the erase and waits for it must itself run from RAM. On the
> GD32F103 a fetch from flash during an erase can lock the CPU up.

## Board interface

The board implements `knx_uart_hal_t` (`include/knx/physical/uart_hal.h`): open
and close, a write that does not block, the free space in the transmit buffer, and
a callback from the receive interrupt with the octet, its error flags and a time
stamp in microseconds. The reset and `SAVE` pins are optional.
`read_save()` returns true while `SAVE` signals a power failure.

There is no implementation for ESP-IDF.

## Simulator

`VirtualTpUartChip` runs the backend's tests on the host (`ctest -L tpuart`). It
models the host protocol, the acknowledge deadline, repetitions, partners on the
line and faults: lost or damaged octets, missing confirmations, late acknowledges
and resets. It does not model bit timing and collisions, telegram priorities,
`L_PollData`, the CRC option or the `SAVE` output.

## Observed on a chip

On a GD32F103 with a TP-UART2, on a live line:

| | |
|---|---|
| `U_Reset.ind` | 6.9 ms after the request, preceded by a damaged `00` at 1.4 ms. The time-out is 50 ms |
| `U_State.ind` | One answer, 1.4 ms after the request |
| `U_ProductID` (`20`) | Answered with `41` |
| Received octets | Passed on as they arrive, 1.352 to 1.355 ms apart |
| `L_Data.con` | 2.7 ms after the end of the telegram |
| Telegram to an absent device | Sent four times, 17.3 ms apart, then confirmed negatively |
| `U_MxRstCnt` | The NACK count is in bits 2 to 0 |
| `U_SetAddress` | The chip then acknowledges its individual address |

Taken from the manual and not seen on a chip:

- `U_AckInformation` between the octets of a telegram that is being handed over,
  and the exact deadline.
- The BUSY count of `U_MxRstCnt`.
- BUSY or NACK in place of the chip's own acknowledge of its address.
- The confirmation of a telegram to the individual address FFFFh.
- The answers to other devices in busy mode.
