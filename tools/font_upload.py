#!/usr/bin/env python3

import os
import posixpath
import sys
import threading
import time
import meshtastic.serial_interface
from meshtastic.protobuf import mesh_pb2, xmodem_pb2
from pubsub import pub


def crc16_xmodem(data: bytes) -> int:
    crc = 0
    for byte in data:
        crc ^= byte << 8
        for _ in range(8):
            if crc & 0x8000:
                crc = ((crc << 1) ^ 0x1021) & 0xFFFF
            else:
                crc = (crc << 1) & 0xFFFF
    return crc


class XModemUploader:
    def __init__(self, port=None):
        self.ack_event = threading.Event()
        self.last_control = None
        self.iface = meshtastic.serial_interface.SerialInterface(devPath=port)
        pub.subscribe(self._on_xmodem, "meshtastic.xmodempacket")

    def _on_xmodem(self, packet, interface):
        if packet:
            self.last_control = packet.control
            self.ack_event.set()

    def _send_packet(self, control, seq=0, data=b"", timeout=5.0) -> bool:
        xm = xmodem_pb2.XModem()
        xm.control = control
        xm.seq = seq
        if data:
            xm.buffer = data
            xm.crc16 = crc16_xmodem(data)

        to_radio = mesh_pb2.ToRadio()
        to_radio.xmodemPacket.CopyFrom(xm)

        self.ack_event.clear()
        self.last_control = None
        self.iface._sendToRadio(to_radio)

        if not self.ack_event.wait(timeout):
            print(f"\nTimeout waiting for ACK on seq {seq}")
            return False
        return self.last_control == xmodem_pb2.XModem.Control.ACK

    def upload_file(self, local_path: str, remote_path: str):
        with open(local_path, "rb") as f:
            file_data = f.read()

        print(f"Uploading: {local_path} ({len(file_data)} bytes) -> {remote_path}")

        # 1. Send SOH (seq 0) with target path to open for WRITING on LittleFS
        if not self._send_packet(xmodem_pb2.XModem.Control.SOH, seq=0, data=remote_path.encode("utf-8")):
            raise RuntimeError(f"Node rejected initialization for {remote_path} (NAK or timeout).")

        # 2. Send file in 128-byte chunks (1-indexed 16-bit sequence numbers, no padding)
        chunk_size = 128
        total_chunks = (len(file_data) + chunk_size - 1) // chunk_size

        for i in range(total_chunks):
            seq = i + 1
            chunk = file_data[i * chunk_size : (i + 1) * chunk_size]

            retries = 3
            while retries > 0:
                if self._send_packet(xmodem_pb2.XModem.Control.SOH, seq=seq, data=chunk):
                    break
                retries -= 1
                print(f"\nRetrying block {i + 1}/{total_chunks}...")
            else:
                raise RuntimeError(f"Failed to transfer block {i + 1} of {remote_path} after 3 retries.")

            print(f"\r  Progress: {i + 1}/{total_chunks} blocks", end="", flush=True)

        # 3. Send EOT to close and flush the file to LittleFS
        if not self._send_packet(xmodem_pb2.XModem.Control.EOT):
            raise RuntimeError(f"Node did not ACK EOT for {remote_path}.")

        print(" -> Done!")

    def upload(self, local_target: str, remote_target: str):
        if os.path.isfile(local_target):
            # If user passed a trailing slash on remote_target (e.g. "/fonts/"), append filename
            if remote_target.endswith("/"):
                remote_target = posixpath.join(remote_target, os.path.basename(local_target))
            self.upload_file(local_target, remote_target)
            return

        if os.path.isdir(local_target):
            files_to_upload = []
            for root, _, files in os.walk(local_target):
                for fname in sorted(files):
                    if fname.startswith("."):
                        continue
                    full_local = os.path.join(root, fname)
                    rel_path = os.path.relpath(full_local, local_target)
                    # Convert OS path separators to POSIX forward slashes for LittleFS
                    posix_rel = rel_path.replace(os.sep, "/")
                    full_remote = posixpath.join(remote_target, posix_rel)
                    files_to_upload.append((full_local, full_remote))

            if not files_to_upload:
                print(f"No files found in {local_target}")
                return

            print(f"Found {len(files_to_upload)} file(s) to upload:\n")
            for idx, (src, dst) in enumerate(files_to_upload, 1):
                print(f"[{idx}/{len(files_to_upload)}] ", end="")
                self.upload_file(src, dst)
                time.sleep(0.1)  # Brief pause for LittleFS to settle between files

            print("\nAll files uploaded successfully!")
            return

        raise FileNotFoundError(f"Local path not found: {local_target}")

    def close(self):
        self.iface.close()


if __name__ == "__main__":
    if len(sys.argv) < 3:
        print("Usage:")
        print("  Single file : ./font_upload.py <local_file> <remote_path> [serial_port]")
        print("  Batch folder: ./font_upload.py <local_dir>  <remote_dir>  [serial_port]")
        sys.exit(1)

    local_arg = sys.argv[1]
    remote_arg = sys.argv[2]
    serial_port = sys.argv[3] if len(sys.argv) > 3 else None

    uploader = XModemUploader(port=serial_port)
    try:
        time.sleep(1)  # Allow initial node handshake to settle
        uploader.upload(local_arg, remote_arg)
    finally:
        uploader.close()
