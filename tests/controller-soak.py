"""Run the controller on Linux with synthetic sensor input and read back its output."""

import argparse
import csv
import json
import os
from pathlib import Path
import socket
import statistics
import subprocess
import sys
import tempfile
import time
from urllib.error import URLError
from urllib.request import ProxyHandler, build_opener

import laspy


DEVICE = Path("/etc/mandeye/device.json")
EXAMPLE = Path(__file__).resolve().parents[1] / "packing/examples/pro-cm4-bookworm.json"
PANEL = "127.0.0.1"
PORT = 8003
OPENER = build_opener(ProxyHandler({}))
CSV_FIELDS = ("seconds", "state", "chunks", "anon_kib", "swap_kib", "fds", "threads")
MAX_MEMORY_GROWTH_KIB = 128 * 1024


def request(path):
    with OPENER.open(f"http://{PANEL}:{PORT}{path}", timeout=3) as response:
        return response.read()


def status_of(controller):
    assert controller.poll() is None, f"controller exited with {controller.returncode}"
    status = json.loads(request("/json/status"))
    assert not status["lastSaveError"], status["lastSaveError"]
    assert status["state"] not in ("USB_IO_ERROR", "LIDAR_ERROR"), status
    return status


def wait_for_state(controller, peer, wanted):
    deadline = time.monotonic() + 90
    last = None
    while time.monotonic() < deadline:
        assert peer is None or peer.poll() is None, "Livox peer exited early"
        try:
            last = status_of(controller)
        except URLError:
            time.sleep(0.2)
            continue
        if last["state"] == wanted:
            return last
        time.sleep(0.2)
    raise RuntimeError(f"waiting for {wanted}, last status {last}")


def sample(pid, output, started, state, chunks):
    proc = Path(f"/proc/{pid}")
    memory = dict(line.split(":", 1) for line in (proc / "smaps_rollup").read_text().splitlines() if ":" in line)
    counters = {
        "anon_kib": int(memory["Pss_Anon"].split()[0]),
        "swap_kib": int(memory["SwapPss"].split()[0]),
        "fds": len(list((proc / "fd").iterdir())),
        "threads": len(list((proc / "task").iterdir())),
    }
    output.writerow(dict(seconds=round(time.monotonic() - started, 2), state=state, chunks=chunks, **counters))
    return counters


def settled_sample(pid, output, started, chunks):
    # Wait for the status connection and the last save to leave the measured process.
    samples = []
    for _ in range(5):
        time.sleep(0.2)
        samples.append(sample(pid, output, started, "IDLE", chunks))
    return {
        "memory_kib": int(statistics.median(item["anon_kib"] + item["swap_kib"] for item in samples)),
        "fds": min(item["fds"] for item in samples),
        "threads": min(item["threads"] for item in samples),
    }


def verify_chunk(path, report, points_per_second, mode):
    bounds = ((10_000, 19_990), (-30_000, -20_010), (40_000, 49_990)) if mode == "livox" else (
        (10_000, 20_230), (20_000, 30_230), (30_000, 40_230)
    )
    with laspy.open(path) as cloud:
        assert cloud.header.are_points_compressed, path
        low, high, count = None, None, 0
        first_time, last_time = float("inf"), float("-inf")
        for points in cloud.chunk_iterator(100_000):
            lo, hi = int(points.X.min()), int(points.X.max())
            low = lo if low is None else min(low, lo)
            high = hi if high is None else max(high, hi)
            count += len(points)
            first_time = min(first_time, float(points.gps_time.min()))
            last_time = max(last_time, float(points.gps_time.max()))
            for axis, (lower, upper) in zip("XYZ", bounds):
                values = points[axis]
                assert values.min() >= lower and values.max() <= upper, f"unexpected {mode} {axis} in {path}"
            assert (points.user_data == 0).all(), f"unexpected lidar ID in {path}"
            if mode == "livox":
                assert (points.intensity == 37).all(), f"unexpected Livox reflectivity in {path}"
        assert count == cloud.header.point_count == report["lastLazStatus"]["points_count"] > 0, path
        assert low != high, f"constant X in {path}"
        assert 0 < first_time <= last_time <= time.time() + 1, f"invalid GPS time in {path}"

    periodic = report["state"] == "SCANNING"
    span = last_time - first_time
    if periodic:
        # Compare with source time so a longer chunk cannot hide a slow producer.
        received = count * report["lastLazStatus"]["decimation_step"]
        assert span >= 4, f"only {span:.2f} seconds of input in {path}"
        assert received / span >= points_per_second * 0.8, f"only {received / span:.0f} input points/s in {path}"

    index = path.stem.removeprefix("lidar")
    imu = path.with_name(f"imu{index}.csv")
    with imu.open() as rows:
        assert next(rows).split()[:4] == ["timestamp", "gyroX", "gyroY", "gyroZ"], imu
        imu_count = 0
        for imu_count, row in enumerate(rows, start=1):
            timestamp, *axes, sensor, epoch = row.split()
            assert int(timestamp) > 0 and int(epoch) > 0 and sensor == "0", imu
            assert list(map(float, axes)) == [.01, .02, .03, .1, .2, .3], imu
        assert imu_count > 0, imu
        if periodic:
            assert imu_count >= 100 * span, f"only {imu_count / span:.0f} IMU rows/s in {imu}"

    lidar_serials = path.with_suffix(".sn")
    if mode == "livox":
        assert "CI-MID360" in lidar_serials.read_text(), lidar_serials
        counters = report["lidar"]["counters"]
        assert counters["lidar"] > 0 and counters["imu"] > 0, counters
    print(f"{path.name}: {count} points, {imu_count} IMU rows, {report['state']}", flush=True)

    # These are disposable test files. Retire only complete, decoded chunks to bound disk use.
    path.unlink()
    imu.unlink()
    lidar_serials.unlink()
    return last_time


def verify_new_chunks(repo, status, next_chunk, args):
    filename = status["lastLazStatus"]["filename"]
    if not filename:
        return next_chunk, None, None
    latest = Path(filename)
    assert latest.parent.parent == repo and latest.parent.match("continousScanning_[0-9][0-9][0-9][0-9]"), latest
    last_index = int(latest.stem.removeprefix("lidar"))
    assert last_index + 1 >= next_chunk, f"chunk index went backwards: {latest}"
    saved_state = last_time = None
    for number in range(next_chunk, last_index + 1):
        path = latest.with_name(f"lidar{number:04d}.laz")
        report_path = path.with_name(f"status{number:04d}.json")
        report = json.loads(report_path.read_text())
        assert Path(report["lastLazStatus"]["filename"]) == path, report
        saved_state = report["state"]
        assert saved_state in ("SCANNING", "STOPPING"), report
        last_time = verify_chunk(path, report, args.points_per_second, args.mode)
        report_path.unlink()
    return last_index + 1, saved_state, last_time


def exercise(controller, peer, repo, output, args, sdk):
    started = time.monotonic()
    ready = wait_for_state(controller, peer, "IDLE")
    assert ready["lidar_sdk"] == sdk, ready
    if expected_hash := os.environ.get("GITHUB_SHA"):
        assert ready["hash"] == expected_hash, ready["hash"]
    if peer:
        assert ready["lidar"]["LivoxLidarInfo"]["sn"] == "CI-MID360", ready["lidar"]
    sample(controller.pid, output, started, "IDLE", 0)

    short = min(45, args.seconds // 6)
    next_chunk = 0
    idle = []
    continuous = []
    for cycle, duration in enumerate((short, args.seconds - 3 * short, short, short)):
        request("/trig/start_bag")
        wait_for_state(controller, peer, "SCANNING")
        last_chunk = time.monotonic()
        deadline = last_chunk + duration
        while True:
            time.sleep(1)
            assert peer is None or peer.poll() is None, "Livox peer exited early"
            status = status_of(controller)
            assert status["state"] == "SCANNING", status["state"]
            sample(controller.pid, output, started, "SCANNING", next_chunk)
            next_chunk, saved_state, last_time = verify_new_chunks(repo, status, next_chunk, args)
            now = time.monotonic()
            if saved_state == "SCANNING":
                last_chunk = now
                if cycle == 1:
                    usage = sample(controller.pid, output, started, "AFTER_PERIODIC", next_chunk)
                    continuous.append(usage)
                # Stop just after a completed periodic save so no other periodic write is in flight.
                if now >= deadline and time.time() - last_time < 3:
                    break
            assert now - last_chunk < 20, "no periodic chunk written in 20 seconds"

        # Give the next buffer data even when the last periodic chunk completed at the deadline.
        time.sleep(0.5)
        request("/trig/stop_bag")
        status = wait_for_state(controller, peer, "IDLE")
        after_stop, saved_state, _ = verify_new_chunks(repo, status, next_chunk, args)
        assert after_stop == next_chunk + 1 and saved_state == "STOPPING", "expected one final chunk"
        next_chunk = after_stop
        idle.append(settled_sample(controller.pid, output, started, next_chunk))
        print(f"After Stop Record: {idle[-1]}", flush=True)

    controller.communicate(input=b"q\n", timeout=25)
    assert controller.returncode == 0, f"controller teardown exited with {controller.returncode}"

    before, after = idle[0], idle[-1]
    memory_growth = after["memory_kib"] - before["memory_kib"]
    window = min(5, len(continuous) // 2)
    assert window >= 2, f"too few periodic measurements for a trend: {continuous}"
    memory = [usage["anon_kib"] + usage["swap_kib"] for usage in continuous]
    continuous_growth = statistics.median(memory[-window:]) - statistics.median(memory[:window])
    print(f"Validated {next_chunk} chunks. Memory growth: {continuous_growth} KiB continuously, {memory_growth} KiB after stopping.", flush=True)
    assert continuous_growth <= MAX_MEMORY_GROWTH_KIB, f"memory grew by {continuous_growth} KiB during continuous recording"
    assert memory_growth <= MAX_MEMORY_GROWTH_KIB, f"settled memory grew by {memory_growth} KiB: {idle}"
    for field in ("fds", "threads"):
        assert max(usage[field] for usage in idle) <= before[field] + 1, f"settled {field} grew: {idle}"
        counts = [usage[field] for usage in continuous]
        assert statistics.median(counts[-window:]) <= statistics.median(counts[:window]) + 2, f"recording {field} grew: {counts}"


def stop_process(process):
    if process is not None and process.poll() is None:
        process.terminate()
        try:
            process.wait(timeout=5)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--program", required=True, type=Path)
    parser.add_argument("--mode", required=True, choices=("butter", "livox"))
    parser.add_argument("--seconds", required=True, type=int)
    parser.add_argument("--points-per-second", required=True, type=int)
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()
    if args.seconds < 60 or args.points_per_second < 100:
        parser.error("use at least 60 recording seconds and 100 points per second")
    if not __debug__:
        parser.error("Python assertions must be enabled")

    # Refuse to send commands to a service already using the fixed controller port.
    with socket.socket() as test_socket:
        test_socket.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        test_socket.bind((PANEL, PORT))
    program = args.program.resolve(strict=True)
    args.output.mkdir(parents=True, exist_ok=True)
    config = json.loads(EXAMPLE.read_text())
    config["gnss"] = None
    sdk = "LIVOX_SDK2" if args.mode == "livox" else "BUTTER_LIDAR"
    DEVICE.parent.mkdir(parents=True, exist_ok=True)

    with tempfile.TemporaryDirectory(prefix="mandeye-soak-") as work, DEVICE.open("x") as active:
        try:
            json.dump(config, active)
            active.flush()
            env = dict(os.environ, MANDEYE_REPO=work, MANDEYE_GPIO_SIM="1", MANDEYE_LIDAR_SDK=sdk,
                       MANDEYE_DISABLE_BUZZER="1", MANDEYE_LIVOX_LISTEN_IP=PANEL,
                       MANDEYE_BUTTER_POINTS_PER_SECOND=str(args.points_per_second))
            with (args.output / "resources.csv").open("w", newline="", buffering=1) as metrics, \
                 (args.output / "controller.log").open("w") as log, \
                 (args.output / "livox.log").open("w") as peer_log:
                output = csv.DictWriter(metrics, fieldnames=CSV_FIELDS)
                output.writeheader()
                peer = controller = None
                try:
                    if args.mode == "livox":
                        fixture = Path(__file__).resolve().with_name("livox_sim.py")
                        peer = subprocess.Popen(
                            [sys.executable, fixture, "--points-per-second", str(args.points_per_second)],
                            stdout=peer_log, stderr=subprocess.STDOUT, cwd=work,
                        )
                    controller = subprocess.Popen(
                        [program], cwd=work, env=env, stdin=subprocess.PIPE, stdout=log, stderr=subprocess.STDOUT
                    )
                    exercise(controller, peer, Path(work), output, args, sdk)
                finally:
                    stop_process(controller)
                    stop_process(peer)
        finally:
            DEVICE.unlink()


if __name__ == "__main__":
    main()
