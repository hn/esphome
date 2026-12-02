"""Integration tests for the wired M-Bus transport with a simulated meter on the mock UART.

test_uart_mock_mbus_wired_readout:
  A readout by primary address sends SND_NKE and one REQ_UD2 with the FCB set, takes the
  acknowledge and the RSP_UD that arrives in pieces, and publishes the records the sensors match.
"""

from __future__ import annotations

import re

from aioesphomeapi import SensorInfo, SensorState
import pytest

from .log_utils import LineWaiter
from .state_utils import InitialStateHelper, StateWaiter, press_and_wait, require_entity
from .types import APIClientConnectedFactory, RunCompiledFunction

# Datagrams as the uart mock logs them
SND_NKE = "10:40:FE:3E:16"
REQ_UD2 = "10:7B:FE:79:16"
TX_LINE = re.compile(r"TX \d+ bytes: ([0-9A-F:]+)")


@pytest.mark.asyncio
async def test_uart_mock_mbus_wired_readout(
    yaml_config: str,
    run_compiled: RunCompiledFunction,
    api_client_connected: APIClientConnectedFactory,
) -> None:
    """A plain readout sends SND_NKE and REQ_UD2 once each and publishes both volumes."""
    log = LineWaiter()
    async with (
        run_compiled(yaml_config, line_callback=log.callback),
        api_client_connected() as client,
    ):
        entities, _ = await client.list_entities_services()
        volume = require_entity(entities, "volume", SensorInfo, exact=True)
        stored = require_entity(entities, "volume_storage_1", SensorInfo, exact=True)
        helper = InitialStateHelper(entities)
        waiter = StateWaiter()
        client.subscribe_states(helper.on_state_wrapper(waiter.on_state))
        await helper.wait_for_initial_states()

        stored_state = waiter.next_state(
            key=stored.key, state_type=SensorState, timeout=5.0
        )
        volume_state = await press_and_wait(
            client, entities, waiter, "read", SensorState, key=volume.key
        )
        assert volume_state.state == 18766
        assert (await stored_state).state == 99

        sent = [m.group(1) for line in log.lines if (m := TX_LINE.search(line))]
        assert sent == [SND_NKE, REQ_UD2]
        assert not any("retrying" in line for line in log.lines)
        assert not any("Wired UART: failed" in line for line in log.lines)
