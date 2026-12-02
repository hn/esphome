"""Tests for the mbus schema, its final validation against the UART, and its code generation."""

from collections.abc import Callable
from pathlib import Path
from typing import Any

import pytest

from esphome import config, yaml_util
from esphome.components.mbus import CONFIG_SCHEMA, validate_record_matcher
import esphome.config_validation as cv
from esphome.const import PlatformFramework
from esphome.core import CORE
from tests.component_tests.types import SetCoreConfigCallable


@pytest.mark.parametrize(
    ("source", "message"),
    [
        ({}, "Must contain exactly one of"),
        (
            {"radio_cc1101_id": "radio", "wired_uart_id": "bus", "primary_address": 1},
            "Cannot specify more than one of",
        ),
        (
            {"radio_cc1101_id": "radio", "radio_sx127x_id": "other"},
            "Cannot specify more than one of",
        ),
        ({"wired_uart_id": "bus"}, "requires exactly one of primary_address"),
        (
            {"wired_uart_id": "bus", "primary_address": 1, "secondary_address": 1},
            "requires exactly one of primary_address",
        ),
        ({"wired_uart_id": "bus", "primary_address": 253}, "use secondary_address"),
        (
            {"wired_uart_id": "bus", "primary_address": 1, "meter_id": 1},
            "meter_id is only valid with a radio",
        ),
        (
            {"radio_cc1101_id": "radio", "primary_address": 1},
            "primary_address is only valid with wired_uart_id",
        ),
        (
            {"radio_cc1101_id": "radio", "update_interval": "60s"},
            "update_interval is only valid with wired_uart_id",
        ),
        (
            {"radio_cc1101_id": "radio", "compact_frames": True},
            "compact_frames requires meter_id",
        ),
        (
            {"wired_uart_id": "bus", "primary_address": 1, "wakeup_after_idle": "1s"},
            "wakeup_after_idle requires update_interval",
        ),
    ],
)
def test_source_options_invalid(
    source: dict[str, Any], message: str, set_core_config: SetCoreConfigCallable
) -> None:
    """One source per instance, and only the options that belong to it."""
    set_core_config(PlatformFramework.ESP32_IDF)
    with pytest.raises(cv.Invalid, match=message):
        CONFIG_SCHEMA({"id": "meter", **source})


def test_wired_gets_an_update_interval(set_core_config: SetCoreConfigCallable) -> None:
    """A wired instance polls every 60 s unless told otherwise; a radio has no interval."""
    set_core_config(PlatformFramework.ESP32_IDF)
    wired = CONFIG_SCHEMA({"id": "meter", "wired_uart_id": "bus", "primary_address": 1})
    assert wired["update_interval"].total_milliseconds == 60000
    radio = CONFIG_SCHEMA({"id": "meter", "radio_sx126x_id": "radio"})
    assert "update_interval" not in radio


def test_wakeup_needs_a_uart_that_changes_parity(
    set_core_config: SetCoreConfigCallable,
) -> None:
    set_core_config(PlatformFramework.RP2040_ARDUINO)
    with pytest.raises(cv.Invalid, match="only supported on ESP32 and ESP8266"):
        CONFIG_SCHEMA(
            {
                "id": "meter",
                "wired_uart_id": "bus",
                "primary_address": 1,
                "update_interval": "60s",
                "wakeup_after_idle": "1s",
            }
        )


@pytest.mark.parametrize(
    ("matcher", "message"),
    [
        ({"dif": 0x04, "vif": 0x13, "function": "maximum"}, "contradicts function"),
        ({"dif": 0x04, "vif": 0x13, "storage": 1}, "contradicts storage 1"),
        ({"dif": 0x44, "vif": 0x13, "storage": 2}, "contradicts storage 2"),
    ],
)
def test_record_matcher_contradicting_its_dif(
    matcher: dict[str, Any], message: str
) -> None:
    with pytest.raises(cv.Invalid, match=message):
        validate_record_matcher(matcher)


WIRED_CONFIG = """
esphome:
  name: mbus-final-validate
esp32:
  board: esp32dev
{bus}
mbus:
  wired_uart_id: meter_uart
  primary_address: 1
"""

SERIAL_BUS = """
uart:
  - id: meter_uart
    tx_pin: GPIO17
    rx_pin: GPIO16
    baud_rate: 2400
    parity: {parity}
"""

TCP_BUS = """
wifi:
  ssid: test
  password: test1234
tcp_uart:
  - id: meter_uart
    role: client
    host: 192.0.2.1
    port: 8000
"""


@pytest.mark.parametrize(
    ("bus", "error"),
    [
        (SERIAL_BUS.format(parity="EVEN"), None),
        (SERIAL_BUS.format(parity="NONE"), "requires parity EVEN"),
        # No character format to check: the far end of the connection sets it
        (TCP_BUS, None),
    ],
)
def test_character_format_of_the_uart(
    bus: str, error: str | None, tmp_path: Path
) -> None:
    """8E1 is required of a serial UART and not asked of a tcp_uart."""
    path = tmp_path / "mbus.yaml"
    path.write_text(WIRED_CONFIG.format(bus=bus), encoding="utf-8")
    CORE.config_path = path
    result = config.validate_config(yaml_util.load_yaml(path), {})
    errors = [str(err) for err in result.errors]
    if error is None:
        assert errors == []
    else:
        assert any(error in err for err in errors), errors


def test_wired_codegen(
    generate_main: Callable[[str | Path], str],
    component_config_path: Callable[[str], Path],
) -> None:
    """A wired instance builds the wired transport only and hands its options to C++."""
    main_cpp = generate_main(component_config_path("wired.yaml"))

    assert "meter->set_wired_uart(meter_uart);" in main_cpp
    assert "meter->set_secondary_address(0x232602FFFA12FFFF" in main_cpp
    assert "meter->set_max_datagrams(3);" in main_cpp
    assert "set_primary_address" not in main_cpp
    assert "set_vife({0x3C});" in main_cpp
    assert "meter->register_record_listener(" in main_cpp
    defines = {define.name for define in CORE.defines}
    assert "USE_MBUS_WIRED_UART" in defines
    assert "USE_MBUS_RADIO" not in defines
