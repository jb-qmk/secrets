import argparse
import getpass
import sys

import hid


SLOT_COUNT = 4
MAX_SECRET_LENGTH = 16
REPORT_SIZE = 32
USAGE_PAGE = 0xFF60
USAGE = 0x61
UPLOAD_MAGIC = b"SEC1"
ACK_MAGIC = b"ACK1"
TIMEOUT_MS = 3000


def find_device(vid, pid, interface=None):
    devices = [
        d for d in hid.enumerate(vid or 0, pid or 0)
        if (
            d["interface_number"] == interface
            if interface is not None
            else d["usage_page"] == USAGE_PAGE
                 and d["usage"] == USAGE
        )
    ]

    if len(devices) != 1:
        raise RuntimeError(
            f"Expected one Raw HID interface, found {len(devices)}; "
            "check --vid, --pid and --interface."
        )

    return devices[0]


def upload(device, slot, value):
    if not 0 <= slot < SLOT_COUNT:
        raise ValueError("Invalid slot.")

    if len(value) > MAX_SECRET_LENGTH:
        raise ValueError(
            f"Secret exceeds {MAX_SECRET_LENGTH} bytes."
        )

    report = bytearray(REPORT_SIZE)
    report[0:4] = UPLOAD_MAGIC
    report[4] = slot
    report[5] = len(value)
    report[6:6 + len(value)] = value

    connection = hid.device()

    try:
        connection.open_path(device["path"])

        packet = b"\x00" + report
        written = connection.write(packet)

        if written != len(packet):
            raise RuntimeError(
                f"Incomplete HID write: {written}/{len(packet)} bytes."
            )

        response = bytes(
            connection.read(REPORT_SIZE, TIMEOUT_MS)
        )

        if not response:
            raise RuntimeError("ACK timeout.")

        if (
                len(response) != REPORT_SIZE
                or response[0:4] != ACK_MAGIC
                or response[4] != slot
        ):
            raise RuntimeError("Invalid ACK.")

    finally:
        connection.close()


def main():
    parser = argparse.ArgumentParser()

    parser.add_argument("--vid", type=lambda x: int(x, 0))
    parser.add_argument("--pid", type=lambda x: int(x, 0))
    parser.add_argument("--interface", type=int)
    parser.add_argument(
        "--slot",
        type=int,
        choices=range(1, SLOT_COUNT + 1),
        required=True
    )
    parser.add_argument("--erase", action="store_true")

    args = parser.parse_args()

    try:
        device = find_device(
            args.vid,
            args.pid,
            args.interface
        )

        value = (
            b"" if args.erase
            else getpass.getpass("Secret: ").encode("ascii")
        )

        if not value and not args.erase:
            raise ValueError(
                "Empty secret; use --erase to clear a slot."
            )

        upload(device, args.slot - 1, value)

    except UnicodeEncodeError:
        print("Secret must be ASCII.", file=sys.stderr)
        return 1

    except (OSError, ValueError, RuntimeError) as error:
        print(str(error), file=sys.stderr)
        return 1

    print("OK")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())