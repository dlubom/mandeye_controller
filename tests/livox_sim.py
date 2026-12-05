"""Send valid MID-360 control, point and IMU packets on CI loopback.

Packet formats: https://livox-wiki-en.readthedocs.io/en/latest/tutorials/new_product/mid360/livox_eth_protocol_mid360.html
"""

import argparse
import binascii
import random
import select
import signal
import socket
import struct
import time


HOST = "127.0.0.1"
LIDAR = "127.0.0.2"
SERIAL = b"CI-MID360"
DISCOVERY_PORT = 56000
COMMAND_PORT = 56100
POINT_PORT = 56300
IMU_PORT = 56400
DISCOVER = 0x0000
CONFIGURE = 0x0100
QUERY_INFO = 0x0101
WORK_MODE = 0x001A
NORMAL = b"\x01"
COMMAND_HEADER = struct.Struct("<BBHIHBB6xHI")
DATA_HEADER = struct.Struct("<BHHHHBBB12xI")
IMU = struct.pack("<6f", 0.01, 0.02, 0.03, 0.1, 0.2, 0.3)


def command_packet(sequence, command, payload):
    preamble = COMMAND_HEADER.pack(
        0xAA, 0, COMMAND_HEADER.size + len(payload), sequence, command, 1, 1, 0, 0
    )[:-6]
    return preamble + struct.pack(
        "<HI", binascii.crc_hqx(preamble, 0xFFFF), binascii.crc32(payload)
    ) + payload


def data_packet(kind, count, interval, packet, frame, timestamp, payload):
    data = struct.pack("<Q", timestamp) + payload
    return DATA_HEADER.pack(
        0, DATA_HEADER.size + len(data), interval, count, packet, frame, kind, 1,
        binascii.crc32(data),
    ) + data


def bound_socket(port):
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.bind((LIDAR, port))
    return sock


def serve_command(sock, mode):
    packet, source = sock.recvfrom(1024)
    if source != (HOST, COMMAND_PORT + 1):
        return mode
    sof, version, length, seq, command, kind, sender, checksum, crc = (
        COMMAND_HEADER.unpack_from(packet)
    )
    payload = packet[COMMAND_HEADER.size:]
    if (
        (sof, version, kind, sender) != (0xAA, 0, 0, 0)
        or length != len(packet)
        or checksum != binascii.crc_hqx(packet[:18], 0xFFFF)
        or crc != binascii.crc32(payload)
    ):
        raise ValueError("Invalid Livox command")

    count = struct.unpack_from("<H", payload)[0]
    if command == QUERY_INFO:
        keys = struct.unpack(f"<{count}H", payload[4:])
        values = {
            0x0006: struct.pack("<4sHH", socket.inet_aton(HOST), POINT_PORT + 1, POINT_PORT),
            0x0007: struct.pack("<4sHH", socket.inet_aton(HOST), IMU_PORT + 1, IMU_PORT),
            WORK_MODE: mode,
            0x800C: b"\x01",  # PTP synchronization.
            0x8010: b"\x01",  # Application firmware.
        }
        returned = [(key, values[key]) for key in keys if key in values]
        reply = struct.pack("<BH", 0, len(returned)) + b"".join(
            struct.pack("<HH", key, len(value)) + value for key, value in returned
        )
    elif command == CONFIGURE:
        offset = 4
        for _ in range(count):
            key, size = struct.unpack_from("<HH", payload, offset)
            offset += 4
            if key == WORK_MODE:
                mode = payload[offset:offset + size]
            offset += size
        if offset != len(payload):
            raise ValueError("Invalid Livox configuration")
        reply = b"\x00\x00\x00"
    else:
        raise ValueError(f"Unexpected Livox command {command:#06x}")
    sock.sendto(command_packet(seq, command, reply), source)
    return mode


def simulate(points_per_second):
    # 96 Cartesian points fit in one UDP datagram without fragmentation.
    points = min(96, max(1, points_per_second // 100))
    period = points / points_per_second
    interval = (points - 1) * 10_000_000 // points_per_second
    packets_per_frame = max(1, points_per_second // (10 * points))
    rng = random.Random(360)
    clouds = [
        b"".join(
            struct.pack("<iiiBB", rng.randint(1000, 1999), rng.randint(-3000, -2001),
                        rng.randint(4000, 4999), 37, 0)
            for _ in range(points)
        )
        for _ in range(64)
    ]
    discovery = command_packet(
        0, DISCOVER, struct.pack("<BB16s4sH", 0, 9, SERIAL, socket.inet_aton(LIDAR), COMMAND_PORT)
    )
    running = True

    def stop(_signum, _frame):
        nonlocal running
        running = False

    signal.signal(signal.SIGTERM, stop)
    with (
        bound_socket(DISCOVERY_PORT) as announce,
        bound_socket(COMMAND_PORT) as control,
        bound_socket(POINT_PORT) as lidar,
        bound_socket(IMU_PORT) as imu,
    ):
        next_discovery = next_point = next_imu = time.monotonic()
        mode = b"\x03"
        point_index = imu_index = 0
        while running:
            now = time.monotonic()
            deadline = min(next_point, next_imu) if mode == NORMAL else next_discovery
            if select.select([control], [], [], max(0, deadline - now))[0]:
                previous = mode
                mode = serve_command(control, mode)
                if mode == NORMAL and previous != NORMAL:
                    next_point = next_imu = time.monotonic() + 0.05
                    print(f"CI-MID360 streaming at {points_per_second} points/s", flush=True)

            now = time.monotonic()
            if mode != NORMAL:
                if now >= next_discovery:
                    # The SDK accepts this unicast discovery reply on its discovery socket.
                    announce.sendto(discovery, (HOST, DISCOVERY_PORT))
                    next_discovery = now + 0.5
                continue
            if now >= next_point:
                frame, packet = divmod(point_index, packets_per_frame)
                data = data_packet(1, points, interval, packet, frame % 256,
                                   time.time_ns(), clouds[point_index % len(clouds)])
                lidar.sendto(data, (HOST, POINT_PORT + 1))
                point_index += 1
                next_point = max(next_point + period, now)
            if now >= next_imu:
                imu.sendto(data_packet(0, 1, 0, imu_index % 65536, 0, time.time_ns(), IMU),
                           (HOST, IMU_PORT + 1))
                imu_index += 1
                next_imu = max(next_imu + 0.005, now)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--points-per-second", type=int, required=True)
    args = parser.parse_args()
    if not 1 <= args.points_per_second <= 200_000:
        parser.error("--points-per-second must be between 1 and 200000")
    simulate(args.points_per_second)
