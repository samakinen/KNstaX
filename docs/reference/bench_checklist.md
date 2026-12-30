# Bench checklist

What host tests cannot show: run it on hardware before a release, or after a change to the
data link layer, persistence, the property services or the load procedure. Written
with the H8i8o (TP-UART2, bare metal) and Habinari (ESP32-C6, bit-bang TP1 or
KNXnet/IP) firmwares; any other product runs the lines that apply to it.

Note the firmware commit, the ETS version and the result of each line. For a failure keep the
device log and the ETS group or bus monitor recording from the same minute.

## 0. Prepare

- [ ] Keep a copy of the ETS project. Have a second KNX device on the line for group telegrams.
- [ ] H8i8o: build `standard`, program it with `tools/scripts/flash.sh`, open the log with
      `tools/scripts/rtt_console.sh`. Send `s` now and at the end, and keep both outputs.
- [ ] Habinari TP1: `tools/build_variants.sh knx`, then `idf.py -B build_knx flash monitor`.
- [ ] Habinari IP: `tools/build_variants.sh knxip`, then `idf.py -B build_knxip flash monitor`.
- [ ] Import the product files of the release into ETS. If the application version has changed,
      change the application program of the devices in the project.
- [ ] First start on a device that is already commissioned: address, parameters and links are
      still there, unless the changelog says that the release needs a new download.

## 1. Download and persistence

| | Do | Expect |
|---|---|---|
| 1.1 | Factory reset (hold the button 10 s, release) | Address 15.15.255, default parameters |
| 1.2 | ETS: individual address, then the application, in full | No error or retry; the device restarts by itself |
| 1.3 | Cut the power 10 s after the download, reconnect | Address, parameters and links as downloaded |
| 1.4 | Change one parameter, partial download, cut the power | The new value, everything else unchanged |
| 1.5 | Change one group address, partial download, cut the power | The new link works, the old one does not |
| 1.6 | Cut the power in the middle of a download, reconnect, download again | The device starts; the second download completes |
| 1.7 | Write one Device Object property alone (PID_ROUTING_COUNT, 51), restart | The value is still there |
| 1.8 | Routing count at 3, send a group telegram | The bus monitor shows hop count 3 |

## 2. Group objects

| | Do | Expect |
|---|---|---|
| 2.1 | Link a sending object to two addresses, trigger it | One telegram, on the first (sending) address |
| 2.2 | Write to either address of an object that receives | The object takes both |
| 2.3 | Read from the group monitor an object with the R flag | One answer |
| 2.4 | Bus voltage return with objects that send or read at start | Each once, spread out, no burst of repeats |
| 2.5 | A product that publishes DPT 9 "invalid data" on a sensor fault: cause the fault | 7FFFh is sent, not held back by the change threshold |
| 2.6 | Clear T on a sending object in ETS, partial download, trigger it; cut the power, trigger it again | Nothing is sent, before and after |
| 2.7 | Clear W on a receiving object, partial download, write to it | The object does not react |
| 2.8 | Set the priority of a sending object to High, partial download, trigger it | The bus monitor shows the priority |
| 2.9 | Do 2.6 with the object numbered 1 | As 2.6 |
| 2.10 | Set I (and U) on a receiving object linked to an address another device answers, download | After the restart one read on that address, and the device acts on the answer |
| 2.11 | Give an object cyclic sending and restart; do not change its value | It is sent at the interval from the start, with the present value |

## 3. Data Secure

| | Do | Expect |
|---|---|---|
| 3.1 | Secure commissioning from the device certificate, full download | Completes; H8i8o `k`: `data secure on, tool key from ETS` |
| 3.2 | Secured group telegrams in both directions | Accepted; a plain telegram on that address is not |
| 3.3 | Cut the power, repeat 3.2 | Works at once: the sending number did not go back |
| 3.4 | Parameter download while secured | Completes |
| 3.5 | Secured device, plain write of a property (BusForge, or a project without the key) | Refused at once with an answer, not after a timeout; nothing changed |
| 3.6 | Secured device, plain read of its device descriptor and serial number | FFFFh, and an answer without data; ETS with the key reads both |
| 3.7 | After 3.5 and 3.6, read `PID_SECURITY_FAILURES_LOG` with the Tool Key; cut the bus power and read it again | The refusals are counted under access errors, the latest one names the sender; the same after the power cut |
| 3.8 | Factory reset, commission again with the same certificate | Completes |

## 4. TP1 line

| | Do | Expect |
|---|---|---|
| 4.1 | Bus monitor during 1.2 and 2.x | Every telegram acknowledged, none repeated without a reason |
| 4.2 | H8i8o with `CONFIG_H8I8O_BUS_TEST`: `b<address>,200,100;` to the Habinari | 200 confirmed, 200 answered |
| 4.3 | The same with a gap of 0 | None lost; repeats only from collisions |
| 4.4 | Send to an address nobody has | Repeats, then a failed transmission; the device goes on |
| 4.5 | Disconnect the bus for 5 s with the device on another supply (Habinari) | Link down, then up; group telegrams work again |
| 4.6 | Requests back to back on one connection for a minute, while the device sends an object every 2 s | None lost |
| 4.7 | Bit-bang: keep the line about 90 % busy for 5 minutes with telegrams to the device, with the rest of the product running as usual | No damaged telegram in the receive statistics |

## 5. Habinari on KNXnet/IP

| | Do | Expect |
|---|---|---|
| 5.1 | ETS connection "KNXnet/IP Routing": address, full download | Completes, across the Wi-Fi reconnect |
| 5.2 | Group telegrams in both directions | Work; no drops in the routing link log |
| 5.3 | Secured backbone: ETS adds the device and writes the backbone key | Completes. Not validated yet: note every step |
| 5.4 | Group telegrams on the secured backbone, then after a restart | Work both times |

## 6. Endurance

- [ ] At least 24 hours with cyclic sending and group traffic from another device.
- [ ] H8i8o `s`: heap high-water mark as at the start, stack reserve above zero, error counters
      not growing steadily. Habinari: no allocation after "heap locked" in the log.
- [ ] A last ETS download and a power cut (1.4) at the end.

## Using BusForge

[BusForge](https://github.com/busforge/busforge) can run the TP1 device parts of
sections 1 to 3 through a KNXnet/IP or USB interface, from its page or its HTTP API. It is a
second, independent tool. It does not replace ETS, whose own download is what lines 1.2, 3.1 and
5.x check. After each write it restarts the device and compares it with the project octet by
octet. `knstax_device_peer` is a simulated KNstaX device for trying a session without hardware.

It covers address assignment through programming mode, full and partial downloads, read-back,
lines 2.1 to 2.3 and 2.6 to 2.11, and with Data Secure lines 3.1 to 3.7. It does not read the
security failures log (3.7), which needs a script. It does not support KNX IP Secure.

What to know when using it:

- Reset a device that ETS left in Security Mode first: BusForge does not have its Tool Key. After a
  factory reset, a tool's sequence numbers still have to be newer than the last ones used.
- KNXnet/IP Secure is not supported: switch secure tunnelling off in the interface.
- Changed flags and priorities are written by a full download only, not by the partial download of
  group addresses. "Revert" discards an edit that is not downloaded yet, no more.
- An object cannot have secured and plain addresses at once, and an address can be secured only when
  every device linked to it has its certificate in the project.
- BusForge sends to a secured address only from a tunnel address listed as a sender of it, and needs
  the address's datapoint type in the form `1.001`.
