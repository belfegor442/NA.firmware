#!/usr/bin/env python3
"""Exercise automatic NA startup, live POST, and recovery on disposable QEMU media."""

import argparse
import json
import pathlib
import re
import shutil
import socket
import subprocess
import sys
import tempfile
import time


def read_text(path):
    try:
        return path.read_text(encoding="utf-8", errors="replace")
    except FileNotFoundError:
        return ""


def wait_for_text(path, text, timeout, minimum_count=1):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if read_text(path).count(text) >= minimum_count:
            return True
        time.sleep(0.1)
    return read_text(path).count(text) >= minimum_count


def wait_for_any_text(path, texts, timeout, minimum_count=1):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        content = read_text(path)
        if any(content.count(text) >= minimum_count for text in texts):
            return True
        time.sleep(0.1)
    content = read_text(path)
    return any(content.count(text) >= minimum_count for text in texts)


def read_qmp_response(reader):
    while True:
        response = reader.readline()
        if not response:
            raise RuntimeError("QEMU QMP connection closed unexpectedly")
        if b'"return":' in response or b'"error":' in response:
            if b'"error":' in response:
                raise RuntimeError("QEMU QMP error: " + response.decode(errors="replace"))
            return response


class QmpClient:
    def __init__(self, connection):
        self.connection = connection
        self.reader = connection.makefile("rb")
        self.writer = connection.makefile("wb")
        self.reader.readline()
        self.execute({"execute": "qmp_capabilities"})

    def execute(self, request):
        self.writer.write(json.dumps(request).encode("ascii") + b"\r\n")
        self.writer.flush()
        return read_qmp_response(self.reader)

    def key(self, name):
        self.execute(
            {
                "execute": "send-key",
                "arguments": {
                    "keys": [{"type": "qcode", "data": name}],
                    "hold-time": 100,
                },
            }
        )
        time.sleep(0.2)

    def close(self):
        self.reader.close()
        self.writer.close()
        self.connection.close()


def run_test(args):
    code = pathlib.Path(args.code).resolve()
    vars_source = pathlib.Path(args.vars).resolve()
    app = pathlib.Path(args.app).resolve()
    qemu = pathlib.Path(args.qemu).resolve()
    for required in (code, vars_source, app, qemu):
        if not required.is_file():
            raise RuntimeError("Required input does not exist: {}".format(required))

    with tempfile.TemporaryDirectory(prefix="na-auto-start-qemu-") as temporary:
        work = pathlib.Path(temporary)
        media = work / "media"
        app_path = media / "EFI" / "BOOT" / "BOOTX64.EFI"
        app_path.parent.mkdir(parents=True)
        shutil.copy2(str(app), str(app_path))
        diagnostic_directory = media / "EFI" / "NorthAssembly"
        diagnostic_directory.mkdir(parents=True)
        diagnostic_log = diagnostic_directory / "boot-diagnostic.log"
        vars_copy = work / "vars.fd"
        shutil.copy2(str(vars_source), str(vars_copy))
        serial_log = work / "serial.log"
        debug_log = work / "debug.log"

        with socket.socket() as port_socket:
            port_socket.bind(("127.0.0.1", 0))
            port = port_socket.getsockname()[1]

        command = [
            str(qemu),
            "-drive",
            "if=pflash,format=raw,readonly=on,file={}".format(code),
            "-drive",
            "if=pflash,format=raw,file={}".format(vars_copy),
            "-drive",
            "format=raw,file=fat:rw:{},if=virtio".format(media),
            "-machine",
            "q35",
            "-m",
            "512",
            "-cpu",
            "qemu64",
            "-vga",
            "std",
            "-display",
            "none",
            "-serial",
            "file:{}".format(serial_log),
            "-debugcon",
            "file:{}".format(debug_log),
            "-global",
            "isa-debugcon.iobase=0x402",
            "-qmp",
            "tcp:127.0.0.1:{},server=on,wait=off".format(port),
            "-monitor",
            "none",
            "-no-reboot",
        ]
        process = subprocess.Popen(
            command, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE
        )
        client = None
        try:
            deadline = time.monotonic() + 25
            while time.monotonic() < deadline and process.poll() is None:
                try:
                    connection = socket.create_connection(
                        ("127.0.0.1", port), timeout=1
                    )
                    client = QmpClient(connection)
                    break
                except OSError:
                    time.sleep(0.2)
            if client is None:
                raise RuntimeError("QEMU QMP did not become available")

            if not wait_for_text(debug_log, "[NA] POST complete:", 40):
                raise RuntimeError("Initial OVMF POST did not complete")
            client.key("esc")

            if not wait_for_text(serial_log, "Please select boot device", 10):
                raise RuntimeError("OVMF boot picker did not appear after POST")
            client.key("down")
            client.key("ret")

            if not wait_for_text(debug_log, "[NA] Automatic NA startup sequence started", 10):
                raise RuntimeError("Automatic NA startup did not start from virtual FAT media")
            if not wait_for_text(diagnostic_log, "NA_DIAG: APP_ENTRY", 5):
                raise RuntimeError("NA did not write its start marker beside the EFI image")
            if not wait_for_text(
                debug_log, "[NA] Initial screen scanline animation completed", 10
            ):
                raise RuntimeError("NA did not show the Initial Screen before POST")
            initial_animation = re.search(
                r"Initial screen scanline animation completed in (\d+) us",
                read_text(debug_log),
            )
            if not initial_animation or int(initial_animation.group(1)) < 750000:
                raise RuntimeError(
                    "Initial-screen scanline animation finished too quickly to be visible"
                )
            if not wait_for_text(debug_log, "[NA] POST dashboard rendered", 10):
                raise RuntimeError("Live POST dashboard was not rendered")
            if not wait_for_text(debug_log, "[NA] RAM scratch test starting: 64 MiB, 8 patterns", 30):
                raise RuntimeError("Diagnostic POST did not run the extended RAM test")
            if not wait_for_text(debug_log, "[NA] RAM scratch test passed", 45):
                raise RuntimeError("Extended RAM test did not complete")
            if not wait_for_text(
                debug_log, "Memory stress: Pattern 1/8: VERIFY 100%", 30
            ):
                raise RuntimeError("RAM validation did not show live percentage progress")
            if not wait_for_text(debug_log, "[NA] POST complete:", 60, 2):
                raise RuntimeError("Automatic POST did not complete all stages")
            if not wait_for_text(
                debug_log,
                "[NA] Automatic POST complete; attempting Windows Boot Manager",
                30,
            ):
                raise RuntimeError("Automatic POST did not attempt the Windows handoff")
            post_log = read_text(debug_log)
            numeric_animations = [
                (int(frames), int(elapsed))
                for frames, elapsed in re.findall(
                    r"POST numeric animation: .* frames=(\d+) elapsed=(\d+) us",
                    post_log,
                )
            ]
            if not any(frames >= 8 and elapsed >= 250000 for frames, elapsed in numeric_animations):
                raise RuntimeError(
                    "Numeric POST values did not remain visible through a multi-frame count-up"
                )
            screen_position = post_log.index(
                "[NA] Initial screen scanline animation completed"
            )
            dashboard_position = post_log.index("[NA] POST dashboard rendered", screen_position)
            memory_start_position = post_log.index(
                "[NA] RAM scratch test starting: 64 MiB, 8 patterns", dashboard_position
            )
            memory_complete_position = post_log.index(
                "[NA] RAM scratch test passed", memory_start_position
            )
            post_complete_position = post_log.rindex("[NA] POST complete:")
            windows_position = post_log.index(
                "[NA] Automatic POST complete; attempting Windows Boot Manager",
                post_complete_position,
            )
            if not (
                screen_position < dashboard_position < memory_start_position
                < memory_complete_position < post_complete_position < windows_position
            ):
                raise RuntimeError("Initial Screen, live POST, and Windows handoff order was incorrect")
            startup_log = post_log[post_log.rindex("[NA] Automatic NA startup sequence started") :]
            serial_output = read_text(serial_log)
            if "[POST" not in serial_output or "event=POST_STARTED" not in serial_output:
                raise RuntimeError("POST events were not written to the serial log")
            if not re.search(
                r"\[POST [0-9A-Fa-f]{2} [A-Z]+\] "
                r"t=\d+ us event=POST_STARTED stage=POST ENTRY "
                r"result=NOT PERFORMED detail=POST sequence started",
                serial_output,
            ):
                raise RuntimeError(
                    "POST serial log omitted structured start-event fields"
                )
            if not re.search(
                r"\[POST [0-9A-Fa-f]{2} [A-Z]+\] "
                r"t=\d+ us event=POST_COMPLETED stage=POST COMPLETE "
                r"result=(?!-)[A-Z ]+ detail=POST sequence completed",
                serial_output,
            ):
                raise RuntimeError(
                    "POST serial log omitted structured completion-event fields"
                )
            if "detail=" not in post_log:
                raise RuntimeError("POST debug event log omitted event details")
            event_times = [
                int(value)
                for value in re.findall(
                    r"\[NA\] POST event clock: .* \+(\d+) us", startup_log
                )
            ]
            if len(event_times) < 2 or event_times != sorted(event_times):
                raise RuntimeError("POST event log timestamps were missing or not monotonic")
            structured_event_sequences = []
            structured_event_times = []
            for line in serial_output.splitlines():
                match = re.search(
                    r"\[POST [^\]]+\] t=(\d+) us event=([A-Z_]+)",
                    line,
                )
                if not match:
                    continue
                if match.group(2) == "MODE_CHANGED":
                    if structured_event_times:
                        structured_event_sequences.append(structured_event_times)
                    structured_event_times = []
                structured_event_times.append(int(match.group(1)))
            if structured_event_times:
                structured_event_sequences.append(structured_event_times)
            if (
                not structured_event_sequences
                or any(
                    sequence != sorted(sequence) or sequence[0] > 1_000_000
                    for sequence in structured_event_sequences
                )
            ):
                raise RuntimeError(
                    "Structured POST timestamps were not relative to the POST start "
                    "(sequences: {})".format(
                        [
                            (len(sequence), sequence[0], sequence[-1])
                            for sequence in structured_event_sequences
                        ]
                    )
                )
            map_progress = re.findall(
                r"t=(\d+) us memory map descriptor=(\d+)/(\d+) "
                r"type=(\d+) base=0x([0-9A-Fa-f]{16}) pages=(\d+)",
                startup_log,
            )
            if not map_progress:
                raise RuntimeError("Live POST memory map descriptor progress was not logged")
            progress_indices = [int(entry[1]) for entry in map_progress]
            expected_descriptors = int(map_progress[0][2])
            if (
                len(map_progress) != expected_descriptors
                or progress_indices != list(range(1, expected_descriptors + 1))
                or any(int(entry[2]) != expected_descriptors for entry in map_progress)
                or [int(entry[0]) for entry in map_progress]
                != sorted(int(entry[0]) for entry in map_progress)
            ):
                raise RuntimeError(
                    "Live POST memory map progress was incomplete or out of order"
                )
            ram_progress = re.findall(
                r"detail=Memory stress: Pattern (\d+)/8: (WRITE|VERIFY) (\d{3})%",
                startup_log,
            )
            expected_ram_progress = [
                (str(pattern), operation, "{:03d}".format(percent))
                for pattern in range(1, 9)
                for operation in ("WRITE", "VERIFY")
                for percent in (0, 25, 50, 75, 100)
            ]
            if ram_progress != expected_ram_progress:
                raise RuntimeError(
                    "RAM write/verify progress was incomplete or out of sequence"
                )
            ram_animation = re.search(
                r"POST RAM progress animation completed: phases=(\d+) delay=(\d+) us",
                post_log,
            )
            if (
                not ram_animation
                or int(ram_animation.group(1)) != 16
                or int(ram_animation.group(2)) < 600000
            ):
                raise RuntimeError(
                    "RAM progress bars did not animate visibly across all test phases"
                )
            stage_bar_animations = re.findall(
                r"POST stage timing animation: stage=([^ ]+) cells=(\d+) delay=(\d+) us",
                startup_log,
            )
            if (
                len(stage_bar_animations) < 10
                or any(
                    int(delay) < int(cells) * 1000
                    for _, cells, delay in stage_bar_animations
                )
            ):
                raise RuntimeError(
                    "Completed POST stages did not animate their timing bars"
                )
            retained_logs = re.findall(
                r"POST dashboard events: retained=(\d+) total=(\d+)",
                startup_log,
            )
            if not retained_logs:
                raise RuntimeError("POST event-log retention status was not recorded")
            retained, total = (int(value) for value in retained_logs[-1])
            if total < 250 or retained != total:
                raise RuntimeError(
                    "POST event log dropped or omitted detailed stage output"
                )
            if "[NA] POST memory map MiB:" not in startup_log:
                raise RuntimeError("POST memory map type totals were not logged")
            map_match = re.search(
                r"\[NA\] POST physical map: address=0x([0-9A-Fa-f]{16})-"
                r"0x([0-9A-Fa-f]{16}) descriptors=(\d+) plotted-cells=(\d+) "
                r"scale=([a-z0-9-]+)",
                startup_log,
            )
            if not map_match:
                raise RuntimeError("POST physical address map range was not logged")
            map_start, map_end, descriptor_count, plotted_cells = (
                int(value, 16) if index < 2 else int(value)
                for index, value in enumerate(map_match.groups()[:4])
            )
            map_scale = map_match.group(5)
            if (
                map_end < map_start
                or descriptor_count == 0
                or not 4 <= plotted_cells <= 48
                or map_scale != "segmented-32-16"
            ):
                raise RuntimeError(
                    "POST physical address map was compressed or scaled incorrectly"
                )
            lane_match = re.search(
                r"\[NA\] POST physical map lanes: conventional=(\d+) boot=(\d+) "
                r"loader=(\d+) runtime=(\d+) acpi=(\d+) mmio=(\d+) "
                r"persistent=(\d+) other=(\d+)",
                startup_log,
            )
            if not lane_match:
                raise RuntimeError("POST physical map lane occupancy was not reported")
            lane_cells = tuple(int(value) for value in lane_match.groups())
            if lane_cells[0] == 0 or lane_cells[5] == 0:
                raise RuntimeError(
                    "POST physical map did not plot conventional memory and MMIO separately"
                )
            if diagnostic_log.stat().st_size > 4096:
                raise RuntimeError("Boot diagnostic log exceeded its 4 KiB limit")
            if not wait_for_any_text(
                debug_log,
                (
                    "[NA] Windows boot option not found: BootOrder is empty",
                    "[NA] Windows boot option not found in BootOrder",
                ),
                10,
            ):
                raise RuntimeError("Missing Windows option was not reported")

            client.key("esc")
            if not wait_for_text(
                debug_log, "[NA] Recovery requested return to firmware boot manager", 5
            ):
                raise RuntimeError("Recovery did not return to the firmware boot manager")

        except Exception:
            print("QEMU debug output tail:\n{}".format(read_text(debug_log)[-4000:]), file=sys.stderr)
            print("QEMU serial output tail:\n{}".format(read_text(serial_log)[-2000:]), file=sys.stderr)
            raise
        finally:
            if client is not None:
                client.close()
            if process.poll() is None:
                process.terminate()
                try:
                    process.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait()
            if process.returncode not in (0, -15, 1):
                stderr = process.stderr.read().decode(errors="replace") if process.stderr else ""
                if stderr:
                    print(stderr[-2000:], file=sys.stderr)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--qemu", required=True)
    parser.add_argument("--code", required=True)
    parser.add_argument("--vars", required=True)
    parser.add_argument("--app", required=True)
    args = parser.parse_args()

    try:
        run_test(args)
    except Exception as error:
        print("Automatic NA startup QEMU test failed: {}".format(error), file=sys.stderr)
        return 1

    print("Automatic NA startup QEMU test passed: Initial Screen, live POST, RAM test, Windows handoff, and recovery")
    return 0


if __name__ == "__main__":
    sys.exit(main())
