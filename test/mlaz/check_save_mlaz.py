#!/usr/bin/env python3
"""Check the firmware mLAZ writer against saveLaz() on the same LidarPoint buffers.

Runs test_save_mlaz (writes NAME.laz, NAME.las and NAME.mlaz per case), decodes every .mlaz with the
mlaz tool and checks:
  1. decoded .mlaz == NAME.las (saveLaz, uncompressed) byte for byte, except generating_software
     (LAS header bytes 58..89), which must be "Mandeye mLAZ <version>";
  2. point records of NAME.laz decoded by laspy/lazrs (independent of LASzip) == records of the
     decoded .mlaz; header point count and bounds equal;
  3. the serial-number text stored in .mlaz comes back unchanged;
  4. header bounds (bytes 179..226) of NAME.las, NAME.laz and the decoded .mlaz == the extents of their
     stored records, scale * X + offset bit for bit (LAS 1.2; 0.0 for an empty file).
Optional --laz-ref DIR: NAME.laz files written by another build (e.g. save_laz.cpp of the firmware
without mLAZ) must be byte-identical to the ones written here, except the bounds (bytes 179..226):
a save_laz.cpp from before the bounds fix takes them from the raw coordinates of the whole buffer.

  check_save_mlaz.py --test BUILD/test_save_mlaz --mlaz PATH/mlaz [--out DIR] [--laz-ref DIR]
"""
import argparse
import pathlib
import struct
import subprocess
import sys
import tempfile

CASES = ["small", "empty", "one", "decimated"]
SN = b"0 47MDL9A0020061\n"
SOFTWARE = slice(58, 90)
BOUNDS = slice(179, 227)  # max_x, min_x, max_y, min_y, max_z, min_z (8-byte doubles)
HEADER = 227


def bounds_of_records(header_bytes, records):
    """(header bounds, scale * X + offset of the extreme records) for a LAS 1.2 header and its 28-byte records."""
    import numpy as np

    scale = struct.unpack_from("<3d", header_bytes, 131)
    offset = struct.unpack_from("<3d", header_bytes, 155)
    header = struct.unpack_from("<6d", header_bytes, BOUNDS.start)
    xyz = np.frombuffer(records, dtype=np.dtype([("xyz", "<i4", 3), ("rest", "V16")]))["xyz"]
    if not len(xyz):
        return header, (0.0,) * 6
    hi, lo = xyz.max(axis=0), xyz.min(axis=0)
    want = []
    for k in range(3):
        want += [scale[k] * int(hi[k]) + offset[k], scale[k] * int(lo[k]) + offset[k]]
    return header, tuple(want)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--test", required=True)
    ap.add_argument("--mlaz", required=True)
    ap.add_argument("--out")
    ap.add_argument("--laz-ref")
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

    for name in CASES:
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
        check(len(recs) == n * 28 and recs == m[HEADER:], f"{name}: {n} LAZ records (laspy) == .mlaz records")
        hm = laspy.LasHeader.read_from(open(dec, "rb"))
        check(hm.point_count == n and list(hm.mins) == list(lz.header.mins) and list(hm.maxs) == list(lz.header.maxs),
              f"{name}: point count and bounds equal")

        lz_raw = (out / f"{name}.laz").read_bytes()
        for label, header_bytes, stored in ((".las", las, las[HEADER:]), (".laz", lz_raw, recs), (".mlaz", m, m[HEADER:])):
            got, want = bounds_of_records(header_bytes, stored)
            check(got == want, f"{name}: {label} header bounds == extents of its records {want}"
                  + ("" if got == want else f", header {got}"))

        if a.laz_ref:
            ref = pathlib.Path(a.laz_ref) / f"{name}.laz"
            r = ref.read_bytes()
            same = len(r) == len(lz_raw) and r[:BOUNDS.start] == lz_raw[:BOUNDS.start] and r[BOUNDS.stop:] == lz_raw[BOUNDS.stop:]
            check(same, f"{name}: .laz identical to {ref} except the bounds"
                  + (" (bounds equal too)" if r[BOUNDS] == lz_raw[BOUNDS] else " (bounds differ)"))

    print("ALL OK" if not fails else f"{fails} FAILED")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
