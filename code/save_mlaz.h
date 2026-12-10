#pragma once
#include "lidars/BaseLidarClient.h"
#include "save_laz.h"
#include <nlohmann/json.hpp>
#include <optional>
#include <string>

namespace mandeye
{
// Point-cloud file format chosen by "point_format" in mandeye_config.json on the USB drive.
enum class PointFormat
{
	Laz, // lidarNNNN.laz only (default, also when the key is missing)
	Mlaz, // lidarNNNN.mlaz only (lossless mLAZ, https://gitlab.com/GitMF/mlaz)
	Both, // lidarNNNN.laz and lidarNNNN.mlaz from the same buffer
};

struct PointFormatSetting
{
	PointFormat format{PointFormat::Laz};
	std::string configured; // value from the config ("" when the key is missing)
	std::string warning; // non-empty when the configured value was not honoured
};

const char* toString(PointFormat format);

// Reads "point_format" from mandeye_config.json. Never throws: a missing key gives LAZ; an unknown or
// non-string value, or mLAZ requested for a LiDAR SDK not cleared for mLAZ, gives LAZ and a warning.
PointFormatSetting resolvePointFormat(const nlohmann::json& config, const std::string& lidarSdk);

// "Mandeye mLAZ <codec version>", the generating_software of LAS headers stored in .mlaz files.
std::string mlazGeneratingSoftware();

// Saves the buffer as a lossless .mlaz file holding exactly the LAS 1.2 point format 1 file saveLaz()
// writes for the same buffer and the same decimationStep with a ".las" name (same decimation, bounds,
// quantization and header), except generating_software = mlazGeneratingSoftware(). decimationStep has no
// default on purpose: the caller passes the step it gives saveLaz(). sn (content of lidarNNNN.sn) is stored
// in the file. The file appears under its name only when complete (written as NAME.part, fsync, rename).
// Never throws; returns nullopt on error.
std::optional<LazStats> saveMlaz(const std::string& filename, LidarPointsBufferPtr buffer, const std::string& sn, int decimationStep);
} // namespace mandeye
