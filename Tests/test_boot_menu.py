#!/usr/bin/env python3
"""Exercise the standalone UEFI menu on a disposable QEMU FAT volume."""

import argparse
import json
import pathlib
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

    with tempfile.TemporaryDirectory(prefix="na-boot-menu-qemu-") as temporary:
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

            if not wait_for_text(debug_log, "[NA] POST complete:", 30):
                raise RuntimeError("Initial OVMF POST did not complete")
            client.key("esc")

            if not wait_for_text(serial_log, "Please select boot device", 10):
                raise RuntimeError("OVMF boot picker did not appear after POST")
            client.key("down")
            client.key("ret")

            if not wait_for_text(debug_log, "[NA] UEFI boot menu started", 10):
                raise RuntimeError("UEFI boot menu did not start from virtual FAT media")
            if not wait_for_any_text(
                debug_log,
                (
                    "[NA] UEFI boot menu rendered through firmware text console without clearing the screen",
                ),
                5,
            ):
                raise RuntimeError("Boot menu did not render through the non-clearing UEFI text path")
            if not wait_for_text(diagnostic_log, "NA_DIAG: APP_ENTRY", 5):
                raise RuntimeError("Boot menu did not write its start marker beside the EFI image")
            if not wait_for_text(diagnostic_log, "NA_DIAG: MENU_RENDER", 5):
                raise RuntimeError("Boot menu did not log its render result")
            client.key("w")
            if not wait_for_text(diagnostic_log, "NA_DIAG: KEY", 5):
                raise RuntimeError("Boot menu did not log keyboard input")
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

            client.key("x")
            if not wait_for_text(
                debug_log, "[NA] UEFI boot menu action returned", 5
            ):
                raise RuntimeError("Boot menu did not recover from missing Windows entry")
            client.key("d")
            if not wait_for_text(debug_log, "[NA] POST complete:", 30, 2):
                raise RuntimeError("Menu diagnostics did not execute all POST stages")
            client.key("esc")
            if not wait_for_text(debug_log, "[NA] POST handoff to BDS", 5, 2):
                raise RuntimeError("Diagnostics did not return to the boot flow")
            client.key("esc")
            if not wait_for_text(debug_log, "[NA] UEFI boot menu returned to BDS", 5):
                raise RuntimeError("Boot menu did not return to the firmware boot manager")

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


def run_idle_fallback_test(args):
    code = pathlib.Path(args.code).resolve()
    vars_source = pathlib.Path(args.vars).resolve()
    app = pathlib.Path(args.app).resolve()
    qemu = pathlib.Path(args.qemu).resolve()
    for required in (code, vars_source, app, qemu):
        if not required.is_file():
            raise RuntimeError("Required input does not exist: {}".format(required))

    with tempfile.TemporaryDirectory(prefix="na-boot-timeout-qemu-") as temporary:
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
                raise RuntimeError("QEMU QMP did not become available for timeout test")

            if not wait_for_text(debug_log, "[NA] POST complete:", 30):
                raise RuntimeError("Timeout-test OVMF POST did not complete")
            client.key("esc")
            if not wait_for_text(serial_log, "Please select boot device", 10):
                raise RuntimeError("Timeout-test boot picker did not appear")
            client.key("down")
            client.key("ret")
            if not wait_for_text(debug_log, "[NA] UEFI boot menu started", 10):
                raise RuntimeError("Timeout-test UEFI menu did not start")
            if not wait_for_text(
                debug_log,
                "[NA] Boot menu inactivity timeout; returning to firmware boot manager",
                30,
            ):
                raise RuntimeError("Idle menu did not return to the firmware boot manager")
            if not wait_for_text(
                diagnostic_log,
                "NA_DIAG: INPUT_TIMEOUT_RETURN_BDS",
                5,
            ):
                raise RuntimeError("Timeout-return marker was not persisted to the diagnostic log")
            if diagnostic_log.stat().st_size > 4096:
                raise RuntimeError("Timeout boot diagnostic log exceeded its 4 KiB limit")
            if not wait_for_text(serial_log, "Please select boot device", 10, 2):
                raise RuntimeError("Firmware boot picker did not resume after menu timeout")
        except Exception:
            print("Timeout-test debug output tail:\n{}".format(read_text(debug_log)[-3000:]), file=sys.stderr)
            print("Timeout-test serial output tail:\n{}".format(read_text(serial_log)[-2000:]), file=sys.stderr)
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


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--qemu", required=True)
    parser.add_argument("--code", required=True)
    parser.add_argument("--vars", required=True)
    parser.add_argument("--app", required=True)
    args = parser.parse_args()

    try:
        run_test(args)
        run_idle_fallback_test(args)
    except Exception as error:
        print("UEFI boot menu QEMU test failed: {}".format(error), file=sys.stderr)
        return 1

    print("UEFI boot menu QEMU test passed: menu, missing Windows entry, diagnostics, and BDS return")
    return 0


if __name__ == "__main__":
    sys.exit(main())
