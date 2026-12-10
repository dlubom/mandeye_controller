#pragma once
#include "lidars/BaseLidarClient.h"
#include "save_laz.h"
#include <cmath>
#include <cstddef>
#include <deque>
#include <optional>
#include <string>
#include <unordered_map>

namespace mandeye
{
// Decimation step of a chunk with the given number of points: above 4 million points every
// ceil(points / 2 million)-th point is written, otherwise every point. The chunk save computes it once
// and passes the same step to every writer (savePointcloudData, savePointcloudMlaz), so the .laz and
// the .mlaz of one chunk always hold the same points.
inline int chunkDecimationStep(size_t points)
{
	int step = 1;
	if(points > 4000000)
	{
		step = ceil((double)points / 2000000.0);
	}
	if(step < 1)
	{
		step = 1;
	}
	return step;
}

std::pair<std::string, std::optional<LazStats>>
savePointcloudData(LidarPointsBufferPtr buffer, const std::string& directory, int chunk, int decimationStep);
// lidarNNNN.mlaz (lossless mLAZ); lidarList = lidarListText() of the chunk, stored in the file
std::pair<std::string, std::optional<LazStats>>
savePointcloudMlaz(LidarPointsBufferPtr buffer, const std::string& directory, int chunk, const std::string& lidarList, int decimationStep);
void saveLidarList(const std::unordered_map<uint32_t, std::string>& lidars, const std::string& directory, int chunk);
// content of lidarNNNN.sn: "<lidar id> <serial number>\n" per LiDAR
std::string lidarListText(const std::unordered_map<uint32_t, std::string>& lidars);
void saveImuData(LidarIMUBufferPtr buffer, const std::string& directory, int chunk);
void saveGnssData(std::deque<std::string>& buffer, const std::string& directory, int chunk);
void saveGnssRawData(std::deque<std::string>& buffer, const std::string& directory, int chunk);
} // namespace mandeye