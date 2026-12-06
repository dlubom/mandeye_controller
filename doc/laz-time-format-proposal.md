# Mandeye LAZ time format proposal

## Observed behavior

The recorder sets bit 0 of LAS 1.2 Global Encoding and writes `p.timestamp * 1e-9` to `gps_time`. The conversion changes units from nanoseconds to seconds and preserves the Livox clock origin. The LAS flag declares Adjusted Standard GPS Time, which uses the GPS epoch and a subtraction of one billion seconds. An LAS reader that follows the flag can derive the wrong acquisition date.

I verified the mismatch in two independent raw recordings. All 960 LAS headers in one recording and all 955 in the older recording declared the same time type. LiDAR samples from the start, middle and end of both recordings occupied the same time scale as the first `timestamp` column in the corresponding IMU CSV after converting that column to seconds. The newer recording reported controller `0.7-dev` at `fb06691`. The older firmware revision is unknown.

- [Recorder at fb06691](https://github.com/dlubom/mandeye_controller/blob/fb0669182f0c22c2a48ff24ebce7bcad9f1efbe0/code/save_laz.cpp#L82-L134)
- [LAS 1.2 specification](https://www.asprs.org/a/society/committees/standards/asprs_las_format_v12.pdf#page=4)
- [HDMapping raw point-time reader](https://github.com/dlubom/HDMapping/blob/0636a725/apps/lidar_odometry_step_1/lidar_odometry_utils.cpp#L663)

## Proposed change

1. Introduce a separate interoperable LAZ export. Where the relation from sensor time to absolute UTC has been verified, convert to standard GPS seconds using the GPS–UTC offset applicable at acquisition, then subtract `1e9` and set bit 0. Where absolute time is unknown, use a point format without the standard GPS-time field for this export. The source recording retains the sensor clock and its units.
2. Keep the existing raw recording contract during this rollout. HDMapping Step 1 currently pairs numeric raw LAZ time with the primary sensor timestamp in IMU CSV. Before any future change to that raw contract, define explicit versioned clock metadata and make HDMapping read both historical and new recordings on a common LiDAR/IMU timeline.

Clearing bit 0 declares GPS Week Time. A stable offset between the sensor and host clocks can also exist independently of the LAS encoding, so an epoch-looking number or the header flag alone is insufficient to establish UTC.

## Acceptance checks

- Write a synthetic point at a known UTC instant and verify the decoded date and point intervals with an independent LAS reader. For example, 2024-01-01 00:00:00 UTC maps to adjusted GPS time `388102418` seconds.
- Verify that a sensor-only recording uses an export format without standard GPS timestamps unless a valid UTC mapping is available.
- On both paths, compare point counts, XYZ, intensity and head IDs before and after export. Replay a historical Mandeye recording through HDMapping and verify that the LiDAR–IMU time association is preserved.
