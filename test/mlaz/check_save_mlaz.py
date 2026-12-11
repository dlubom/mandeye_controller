#!/usr/bin/env python3
"""Check the firmware mLAZ writer against saveLaz() on the same LidarPoint buffers.

Runs test_save_mlaz (writes NAME.laz, NAME.las and NAME.mlaz per case), decodes every .mlaz with the
mlaz tool and checks:
  1. decoded .mlaz == NAME.las (saveLaz, uncompressed) byte for byte, except generating_software
     (LAS header bytes 58..89), which must be "Mandeye mLAZ <version>";
  2. point records of NAME.laz decoded by laspy/lazrs (independent of LASzip) == records of the
     decoded .mlaz; header point count and bounds equal;
  3. the serial-number text stored in .mlaz comes back unchanged;
  4. byte 14 of the point records (return number bits 0-2, number of returns bits 3-5) of NAME.las,
     NAME.laz and the decoded .mlaz holds what the buffer set (test_save_mlaz mixes 1 of 1, 1 of 2,
     2 of 2 and 0 of 0 = not known), and the header's number of points by return (bytes 111..130)
     counts the records with return number 1..5.
Optional --laz-ref DIR: NAME.laz files written by another build (e.g. save_laz.cpp of the firmware
without mLAZ) must be byte-identical to the ones written here, except the return byte of the records
and the header's points by return: a save_laz.cpp from before this change writes a constant there.
One changed byte per record changes the compressed chunks, so the header and VLRs are compared as
bytes and the records after decoding.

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
BY_RETURN = slice(111, 131)  # number of points by return, 5 x uint32
HEADER = 227
RECORD = 28
RETURN_BYTE = 14  # return number (bits 0-2), number of returns (bits 3-5), scan direction, edge
# set by test_save_mlaz: 0 of 0 (not known), 1 of 1, 1 of 2, 2 of 2
RETURN_BYTES = {0x00, 0x09, 0x11, 0x12}


def without_by_return(header):
    h = bytearray(header)
    h[BY_RETURN] = bytes(BY_RETURN.stop - BY_RETURN.start)
    return bytes(h)


def return_bytes(records):
    """Byte 14 of every 28-byte point record."""
    return records[RETURN_BYTE::RECORD]


def without_return_byte(records):
    r = bytearray(records)
    r[RETURN_BYTE::RECORD] = bytes(len(r[RETURN_BYTE::RECORD]))
    return bytes(r)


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
            seen = set(return_bytes(stored))
            want_seen = RETURN_BYTES if n > 100 else seen  # small cases: whatever the first points are, checked by the set below
            counted = tuple(sum(1 for b in return_bytes(stored) if b & 0x07 == r) for r in range(1, 6))
            by_return = struct.unpack_from("<5I", header_bytes, BY_RETURN.start)
            check(len(stored) == n * RECORD and seen <= RETURN_BYTES and seen == want_seen and by_return == counted,
                  f"{name}: {label} return bytes {sorted(hex(b) for b in seen)}, points by return {list(by_return)}"
                  f" = records {list(counted)}")

        if a.laz_ref:
            ref = pathlib.Path(a.laz_ref) / f"{name}.laz"
            ref_raw = ref.read_bytes()
            same, how = ref_raw == lz_raw, "byte for byte"
            if not same:
                ref_recs = laspy.read(ref).points.array.tobytes()
                off = int.from_bytes(lz_raw[96:100], "little")  # header + VLRs
                same = (without_by_return(ref_raw[:off]) == without_by_return(lz_raw[:off])
                        and len(set(return_bytes(ref_recs))) <= 1
                        and without_return_byte(ref_recs) == without_return_byte(recs))
                how = "except the return byte (one constant in the reference) and the header's points by return"
            check(same, f"{name}: .laz identical to {ref} {how}")

    print("ALL OK" if not fails else f"{fails} FAILED")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
