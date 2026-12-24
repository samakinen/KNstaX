# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2025-2026 Sami Mäkinen

"""xknx management through a KNstaX interface to a KNstaX device.

knstax_device_peer puts the commissioned-product runtime behind the
tunnelling server, for commissioning tools to download over a tunnel. This
checks the part every download starts with: a transport connection through
the interface, the device descriptor and a property read answered by the
device, in the order ETS opens a download (test_ets_connected_session.cpp).
"""

from __future__ import annotations

import asyncio
import os
import subprocess
from pathlib import Path

from tests.process_helpers import wait_for_line


def _device_peer_path() -> Path:
    v = os.environ.get("KNSTAX_DEVICE_PEER_BIN")
    if not v:
        routing = os.environ.get("KNSTAX_ROUTING_PEER_BIN")
        if not routing:
            raise RuntimeError("KNSTAX_DEVICE_PEER_BIN (or KNSTAX_ROUTING_PEER_BIN) must be set")
        v = str(Path(routing).with_name("knstax_device_peer"))
    p = Path(v)
    if not p.exists():
        raise RuntimeError(f"knstax_device_peer not found: {v}")
    return p


def test_device_answers_management_through_the_interface() -> None:
    from xknx import XKNX
    from xknx.io import ConnectionConfig, ConnectionType
    from xknx.management.procedures import dmp_connect_r_co, dmp_interface_object_read_r
    from xknx.telegram import IndividualAddress

    port = 30000 + ((os.getpid() + 71) % 5000)
    proc = subprocess.Popen(
        [str(_device_peer_path()), "--port", str(port), "--device", "1.1.20", "--timeout-ms", "8000"],
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
    )

    async def run() -> tuple[int, bytes]:
        await wait_for_line(proc, b"READY", timeout_s=3.0)
        xknx = XKNX(connection_config=ConnectionConfig(
            connection_type=ConnectionType.TUNNELING, gateway_ip="127.0.0.1", gateway_port=port,
            local_ip="127.0.0.1"))
        await xknx.start()
        try:
            async with xknx.management.connection(IndividualAddress("1.1.20")) as conn:
                mask = await dmp_connect_r_co(conn)
                # PID_MAX_APDU_LENGTH (56) of the device object
                max_apdu = await dmp_interface_object_read_r(conn, 0, 56)
                return mask, max_apdu
        finally:
            await xknx.stop()

    try:
        mask, max_apdu = asyncio.run(run())
    finally:
        proc.terminate()
        proc.wait(timeout=5)

    assert mask == 0x07B0
    assert int.from_bytes(max_apdu, "big") == 55
