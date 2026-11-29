#!/usr/bin/env python3
# /// script
# requires-python = ">=3.9"
# dependencies = ["pyserial>=3.5"]
# ///
"""Write Wi-Fi and MQTT broker settings to a larva device over serial.

The firmware must use MqttMidiSettings (see examples/client). Settings are
stored in the device's flash and the device restarts after saving.

    uv run extras/configure.py --ssid studio-wifi --host 192.168.1.10 --prefix remote

Passwords are prompted for if not given, so they stay out of shell history.
"""

from __future__ import annotations

import argparse
import getpass
import sys
import time

try:
    import serial
    from serial.tools import list_ports
except ImportError:
    sys.exit("pyserial missing: run with `uv run extras/configure.py ...` or `pip install pyserial`")

# Must match field sizes in src/MqttMidiSettings.h (buffer size - 1).
LIMITS = {"ssid": 32, "pass": 64, "host": 64, "prefix": 64, "id": 32, "user": 64, "mqttpass": 64}
# Firmware line buffer is 96 bytes including terminator.
MAX_LINE = 95
REPLY_PREFIXES = ("ok", "error", "unknown command", "saved", "cleared")


def find_port() -> str:
    candidates = [
        p.device
        for p in list_ports.comports()
        if p.vid is not None  # USB devices only; skips Bluetooth/debug ports
    ]
    if len(candidates) == 1:
        return candidates[0]
    if not candidates:
        sys.exit("no USB serial device found; pass --port")
    sys.exit("several serial devices found, pass --port:\n  " + "\n  ".join(candidates))


def open_port(port: str, baud: int) -> serial.Serial:
    conn = serial.Serial()
    conn.port = port
    conn.baudrate = baud
    conn.timeout = 0.1
    # Keep DTR/RTS low so opening the port does not reset an ESP32 into the bootloader.
    conn.dtr = False
    conn.rts = False
    conn.open()
    return conn


def read_reply(conn: serial.Serial, timeout: float, verbose: bool) -> str:
    """Return the first line that looks like a command reply, skipping log output."""
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        raw = conn.readline()
        if not raw:
            continue
        line = raw.decode(errors="replace").strip()
        if verbose and line:
            print(f"  < {line}")
        if line.startswith(REPLY_PREFIXES):
            return line
    raise TimeoutError("no reply from device (is the firmware using MqttMidiSettings?)")


def send(conn: serial.Serial, command: str, value: str | None, verbose: bool, timeout: float = 3.0) -> str:
    line = command if value is None else f"{command} {value}"
    if verbose:
        shown = f"{command} ****" if command in ("pass", "mqttpass") and value else line
        print(f"  > {shown}")
    conn.write((line + "\n").encode())
    conn.flush()
    return read_reply(conn, timeout, verbose)


def validate(settings: dict[str, str]) -> None:
    for key, value in settings.items():
        if "\n" in value or "\r" in value:
            sys.exit(f"{key}: value must not contain newlines")
        if value != value.lstrip(" "):
            sys.exit(f"{key}: value must not start with a space")
        limit = LIMITS.get(key)
        if limit is not None and len(value.encode()) > limit:
            sys.exit(f"{key}: at most {limit} bytes")
        if len(f"{key} {value}".encode()) > MAX_LINE:
            sys.exit(f"{key}: command line exceeds {MAX_LINE} bytes")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--port", help="serial port (auto-detected if only one USB device)")
    parser.add_argument("--baud", type=int, default=115200)
    parser.add_argument("--ssid", help="Wi-Fi network name")
    parser.add_argument("--password", help="Wi-Fi password (prompted if --ssid is set and this is omitted)")
    parser.add_argument("--host", help="MQTT broker host")
    parser.add_argument("--broker-port", type=int, help="MQTT broker port (default on device: 1883)")
    parser.add_argument("--prefix", help="MQTT topic prefix")
    parser.add_argument("--client-id", help="MQTT client id")
    parser.add_argument("--user", help="MQTT username ('' to clear)")
    parser.add_argument("--mqtt-password", help="MQTT password (prompted if --user is set and this is omitted)")
    parser.add_argument("--clear", action="store_true", help="erase stored settings first")
    parser.add_argument("--no-save", action="store_true", help="apply without saving/restarting (for testing)")
    parser.add_argument("-v", "--verbose", action="store_true", help="show serial traffic")
    args = parser.parse_args()

    if args.broker_port is not None and not 1 <= args.broker_port <= 65535:
        parser.error("--broker-port must be 1-65535")
    if args.ssid and args.password is None:
        args.password = getpass.getpass(f"Wi-Fi password for '{args.ssid}' (empty for open network): ")
    if args.user and args.mqtt_password is None:
        args.mqtt_password = getpass.getpass(f"MQTT password for '{args.user}': ")

    settings: dict[str, str] = {}
    for key, value in (
        ("ssid", args.ssid),
        ("pass", args.password),
        ("host", args.host),
        ("port", None if args.broker_port is None else str(args.broker_port)),
        ("prefix", args.prefix),
        ("id", args.client_id),
        ("user", args.user),
        ("mqttpass", args.mqtt_password),
    ):
        if value is not None:
            settings[key] = value
    if not settings and not args.clear:
        parser.error("nothing to set")
    validate(settings)

    port = args.port or find_port()
    print(f"connecting to {port} at {args.baud} baud")
    with open_port(port, args.baud) as conn:
        time.sleep(0.5)
        conn.reset_input_buffer()

        if args.clear:
            # Firmware restarts after clear; wait for it to come back.
            print(send(conn, "clear", None, args.verbose))
            time.sleep(3)
            conn.reset_input_buffer()

        for key, value in settings.items():
            reply = send(conn, key, value, args.verbose)
            if not reply.startswith("ok"):
                print(f"{key}: {reply}", file=sys.stderr)
                return 1
            print(f"set {key}")

        if args.no_save:
            print("applied without saving")
            return 0

        reply = send(conn, "save", None, args.verbose)
        print(reply)
        return 0 if reply.startswith("saved") else 1


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (serial.SerialException, TimeoutError) as error:
        sys.exit(f"error: {error}")
    except KeyboardInterrupt:
        sys.exit(130)
