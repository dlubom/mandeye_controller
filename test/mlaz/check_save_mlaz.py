#!/usr/bin/env python3
"""Check the firmware mLAZ writer against saveLaz() on the same LidarPoint buffers.

Runs test_save_mlaz (writes NAME.laz, NAME.las and NAME.mlaz per case), decodes every .mlaz with the
mlaz tool and checks:
  1. decoded .mlaz == NAME.las (saveLaz, uncompressed) byte for byte, except generating_software
     (LAS header bytes 58..89), which must be "Mandeye mLAZ <version>";
  2. point records of NAME.laz decoded by laspy/lazrs (independent of LASzip) == records of the
     decoded .mlaz; header point count and bounds equal;
  3. the serial-number text stored in .mlaz comes back unchanged;
  4. the full LiDAR tag byte is kept: point_source_ID == tag and the whole classification byte ==
     tag & 0x1F, record by record (test buffers have tag = buffer index % 256), all 256 values present.
Optional --laz-base DIR: NAME.las and NAME.laz written by test_save_mlaz built with the save_laz.cpp of
the firmware before the full tag (point_source_ID 0) must differ from the ones written here only in the
point_source_ID bytes: header and VLRs byte-identical, records identical with bytes 18..19 masked.

  check_save_mlaz.py --test BUILD/test_save_mlaz --mlaz PATH/mlaz [--out DIR] [--laz-base DIR]
"""
import argparse
import math
import pathlib
import subprocess
import sys
import tempfile

import numpy as np

# name -> points in the LidarPoint buffer (test_save_mlaz.cpp)
CASES = {"small": 123457, "empty": 0, "one": 1, "decimated": 4500001}
SN = b"0 47MDL9A0020061\n"
SOFTWARE = slice(58, 90)
HEADER = 227
RECORD = 28
CLASSIFICATION = 15
POINT_SOURCE_ID = slice(18, 20)


def decimation_step(n):
    """saveLaz(): every point up to 4 mln, otherwise every ceil(n / 2 mln)-th."""
    return math.ceil(n / 2000000.0) if n > 4000000 else 1


def records(raw):
    return np.frombuffer(raw, dtype=np.uint8).reshape(-1, RECORD)


def without_source_id(recs):
    r = recs.copy()
    r[:, POINT_SOURCE_ID] = 0
    return r


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--test", required=True)
    ap.add_argument("--mlaz", required=True)
    ap.add_argument("--out")
    ap.add_argument("--laz-base")
    a = ap.parse_args()
    import laspy  # with the lazrs backend

    tmp = None if a.out else tempfile.TemporaryDirectory()
    out = pathlib.Path(a.out or tmp.name)
    subprocess.run([a.test, str(out)], check=True)
    version = subprocess.run([a.mlaz, "--version"], capture_output=True, text=True).stdout.split()[1]  # "mlaz 1.0.2 format=..."
    fails = 0

    def check(ok, what):
        nonlocal fails
        print(("ok   " if ok else "FAIL ") + what)
        fails += not ok

    for name, size in CASES.items():
        las = (out / f"{name}.las").read_bytes()
        dec, sn = out / f"{name}.dec.las", out / f"{name}.dec.sn"
        subprocess.run([a.mlaz, "decompress", str(out / f"{name}.mlaz"), str(dec), "--sn", str(sn)], check=True)
        m = dec.read_bytes()
        same_rest = len(m) == len(las) and m[:SOFTWARE.start] == las[:SOFTWARE.start] and m[SOFTWARE.stop:] == las[SOFTWARE.stop:]
        check(same_rest, f"{name}: decoded .mlaz == saveLaz .las except generating_software ({len(m)} B)")
        want = f"Mandeye mLAZ {version}".encode().ljust(32, b"\0")
        check(m[SOFTWARE] == want, f"{name}: generating_software = {m[SOFTWARE].rstrip(bytes(1))!r}")
        check(sn.read_bytes() == SN, f"{name}: serial numbers stored in .mlaz")

        lz = laspy.read(out / f"{name}.laz")
        recs = lz.points.array.tobytes()
        n = int(lz.header.point_count)
        check(len(recs) == n * RECORD and recs == m[HEADER:], f"{name}: {n} LAZ records (laspy) == .mlaz records")
        hm = laspy.LasHeader.read_from(open(dec, "rb"))
        check(hm.point_count == n and list(hm.mins) == list(lz.header.mins) and list(hm.maxs) == list(lz.header.maxs),
              f"{name}: point count and bounds equal")

        step = decimation_step(size)
        tags = (np.arange(n, dtype=np.int64) * step % 256).astype(np.uint16)
        r = records(recs)
        source_id = r[:, POINT_SOURCE_ID].copy().view("<u2").ravel()
        check(n == len(range(0, size, step)) and np.array_equal(source_id, tags),
              f"{name}: point_source_ID == tag for all {n} LAZ records (step {step})")
        check(np.array_equal(r[:, CLASSIFICATION], (tags & 0x1F).astype(np.uint8)),
              f"{name}: classification byte == tag & 0x1F (no flag bits set)")
        if size >= 256:
            check(len(np.unique(source_id)) == 256, f"{name}: all 256 tag values in point_source_ID")

        if a.laz_base:
            base = pathlib.Path(a.laz_base)
            bl = (base / f"{name}.las").read_bytes()
            off = int.from_bytes(las[96:100], "little")
            ok = len(bl) == len(las) and bl[:off] == las[:off]
            if ok:
                br, nr = records(bl[off:]), records(las[off:])
                ok = not br[:, POINT_SOURCE_ID].any() and np.array_equal(without_source_id(br), without_source_id(nr))
            check(ok, f"{name}: .las vs base: header equal, records differ only in point_source_ID (0 in base)")

            blz_raw, lz_raw = (base / f"{name}.laz").read_bytes(), (out / f"{name}.laz").read_bytes()
            off = int.from_bytes(lz_raw[96:100], "little")
            blz = laspy.read(base / f"{name}.laz")
            br, nr = records(blz.points.array.tobytes()), r
            ok = (blz_raw[:off] == lz_raw[:off] and br.shape == nr.shape and not br[:, POINT_SOURCE_ID].any()
                  and np.array_equal(without_source_id(br), without_source_id(nr)))
            check(ok, f"{name}: .laz vs base: header and VLRs equal, records (laspy) differ only in point_source_ID")

    print("ALL OK" if not fails else f"{fails} FAILED")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
