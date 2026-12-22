#pragma once
#include "lidars/BaseLidarClient.h"
#include "save_laz.h"
#include <deque>
#include <optional>
#include <string>
#include <unordered_map>

namespace mandeye
{
std::pair<std::string, std::optional<LazStats>> savePointcloudData(LidarPointsBufferPtr buffer, const std::string& directory, int chunk);
// lidarNNNN.mlaz (lossless mLAZ); lidarList = lidarListText() of the chunk, stored in the file
std::pair<std::string, std::optional<LazStats>>
savePointcloudMlaz(LidarPointsBufferPtr buffer, const std::string& directory, int chunk, const std::string& lidarList);
void saveLidarList(const std::unordered_map<uint32_t, std::string>& lidars, const std::string& directory, int chunk);
// content of lidarNNNN.sn: "<lidar id> <serial number>\n" per LiDAR
std::string lidarListText(const std::unordered_map<uint32_t, std::string>& lidars);
void saveImuData(LidarIMUBufferPtr buffer, const std::string& directory, int chunk);
void saveGnssData(std::deque<std::string>& buffer, const std::string& directory, int chunk);
void saveGnssRawData(std::deque<std::string>& buffer, const std::string& directory, int chunk);
} // namespace mandeye