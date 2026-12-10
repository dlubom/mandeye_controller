#!/usr/bin/env python3
"""Check the firmware mLAZ writer against saveLaz() on the same LidarPoint buffers.

Runs test_save_mlaz (writes NAME.laz, NAME.las and NAME.mlaz per case), decodes every .mlaz with the
mlaz tool and checks:
  1. decoded .mlaz == NAME.las (saveLaz, uncompressed) byte for byte, except generating_software
     (LAS header bytes 58..89), which must be "Mandeye mLAZ <version>";
  2. point records of NAME.laz decoded by laspy/lazrs (independent of LASzip) == records of the
     decoded .mlaz; header point count and bounds equal;
  3. the serial-number text stored in .mlaz comes back unchanged.
Cases small, empty, one and decimated take their decimation step from the chunk save's rule
(chunkDecimationStep), full, step2 and step6 pass an explicit step to both writers.
Optional --laz-ref DIR: NAME.laz files of the rule cases written by another build (e.g. the firmware
before the step became a parameter) must be byte-identical to the ones written here; every rule case
must have its reference file. Explicit-step cases have no reference and are reported as such.

  check_save_mlaz.py --test BUILD/test_save_mlaz --mlaz PATH/mlaz [--out DIR] [--laz-ref DIR]
"""
import argparse
import pathlib
import subprocess
import sys
import tempfile

RULE_CASES = ["small", "empty", "one", "decimated"]  # step from chunkDecimationStep, compared with --laz-ref
CASES = RULE_CASES + ["full", "step2", "step6"]
SN = b"0 47MDL9A0020061\n"
SOFTWARE = slice(58, 90)
HEADER = 227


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
        if a.laz_ref and name in RULE_CASES:
            ref = pathlib.Path(a.laz_ref) / f"{name}.laz"
            check(ref.is_file() and ref.read_bytes() == (out / f"{name}.laz").read_bytes(), f"{name}: .laz identical to {ref}")
        elif a.laz_ref:
            print(f"     {name}: no --laz-ref comparison (explicit step)")

    print("ALL OK" if not fails else f"{fails} FAILED")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
