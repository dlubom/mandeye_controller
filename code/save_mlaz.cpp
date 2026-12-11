#include "save_mlaz.h"
#include <mlaz_writer.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <limits>
#include <vector>

namespace mandeye
{
namespace
{
// LiDAR SDKs whose recordings were measured with mLAZ (lossless, never larger than LAZ).
const std::array<const char*, 1> MlazLidarSdks{"LIVOX_SDK2"};

constexpr size_t LasHeaderSize = 227; // LAS 1.2 public header block, no VLRs
constexpr size_t LasRecordSize = 28; // point data format 1

void put16(uint8_t* p, uint16_t v)
{
	p[0] = uint8_t(v);
	p[1] = uint8_t(v >> 8);
}
void put32(uint8_t* p, uint32_t v)
{
	for(int i = 0; i < 4; i++)
		p[i] = uint8_t(v >> (8 * i));
}
void putI32(uint8_t* p, int32_t v)
{
	put32(p, uint32_t(v));
}
void putF64(uint8_t* p, double v)
{
	uint64_t u;
	std::memcpy(&u, &v, 8);
	for(int i = 0; i < 8; i++)
		p[i] = uint8_t(u >> (8 * i));
}
// Same rounding as LASzip's I32_QUANTIZE (laszip_set_coordinates).
int32_t quantize(double n)
{
	return (n >= 0) ? int32_t(n + 0.5) : int32_t(n - 0.5);
}
} // namespace

const char* toString(PointFormat format)
{
	switch(format)
	{
	case PointFormat::Mlaz:
		return "mlaz";
	case PointFormat::Both:
		return "both";
	default:
		return "laz";
	}
}

PointFormatSetting resolvePointFormat(const nlohmann::json& config, const std::string& lidarSdk)
{
	PointFormatSetting s;
	if(!config.is_object() || !config.contains("point_format"))
		return s;
	const auto& value = config["point_format"];
	if(!value.is_string())
	{
		s.configured = value.dump();
		s.warning = "point_format must be \"laz\", \"mlaz\" or \"both\" (got " + s.configured + "); saving LAZ";
		return s;
	}
	s.configured = value.get<std::string>();
	PointFormat requested;
	if(s.configured == "laz")
		return s;
	else if(s.configured == "mlaz")
		requested = PointFormat::Mlaz;
	else if(s.configured == "both")
		requested = PointFormat::Both;
	else
	{
		s.warning = "unknown point_format \"" + s.configured + "\" (use \"laz\", \"mlaz\" or \"both\"); saving LAZ";
		return s;
	}
	if(std::find(MlazLidarSdks.begin(), MlazLidarSdks.end(), lidarSdk) == MlazLidarSdks.end())
	{
		s.warning = "mLAZ is not cleared for lidar_sdk \"" + lidarSdk + "\"; saving LAZ";
		return s;
	}
	s.format = requested;
	return s;
}

std::string mlazGeneratingSoftware()
{
	return std::string("Mandeye mLAZ ") + MANDEYE_MLAZ_VERSION;
}

std::optional<LazStats> saveMlaz(const std::string& filename, LidarPointsBufferPtr buffer, const std::string& sn)
try
{
	// Everything up to the records must match saveLaz() (save_laz.cpp) for the same buffer;
	// test/mlaz/test_save_mlaz.cpp checks it byte for byte.
	LazStats stats;
	stats.m_filename = filename;
	constexpr float scale = 0.0001f; // one tenth of milimeter, as in saveLaz()
	const double scale_d = scale; // LASzip stores and divides by the float widened to double

	double max_x{std::numeric_limits<double>::lowest()};
	double max_y{std::numeric_limits<double>::lowest()};
	double max_z{std::numeric_limits<double>::lowest()};
	double min_x{std::numeric_limits<double>::max()};
	double min_y{std::numeric_limits<double>::max()};
	double min_z{std::numeric_limits<double>::max()};
	for(const auto& p : *buffer)
	{
		max_x = std::max(max_x, double(p.x));
		max_y = std::max(max_y, double(p.y));
		max_z = std::max(max_z, double(p.z));
		min_x = std::min(min_x, double(p.x));
		min_y = std::min(min_y, double(p.y));
		min_z = std::min(min_z, double(p.z));
	}
	if(buffer->empty())
	{
		min_x = min_y = min_z = max_x = max_y = max_z = 0.0;
	}

	// same decimation as saveLaz()
	int step = 1;
	if(buffer->size() > 4000000)
	{
		step = ceil((double)buffer->size() / 2000000.0);
	}
	if(step < 1)
	{
		step = 1;
	}
	uint32_t num_points = 0;
	// as saveLaz: points by return count the records written; return number 0 (not known) is not counted
	uint32_t points_by_return[5] = {0, 0, 0, 0, 0};
	for(size_t i = 0; i < buffer->size(); i += step)
	{
		num_points++;
		const uint8_t r = buffer->at(i).return_number;
		if(r >= 1 && r <= 5)
		{
			points_by_return[r - 1]++;
		}
	}
	stats.m_decimationStep = step;

	// LAS 1.2 header as LASzip writes it for an uncompressed .las (laszip_clean defaults + saveLaz fields)
	std::array<uint8_t, LasHeaderSize> h{};
	std::memcpy(&h[0], "LASF", 4);
	put16(&h[4], 4711); // file_source_ID
	put16(&h[6], 1); // global_encoding: GPS time is adjusted standard GPS time
	h[24] = 1; // version_major
	h[25] = 2; // version_minor
	const std::string software = mlazGeneratingSoftware();
	std::memcpy(&h[58], software.data(), std::min<size_t>(software.size(), 31));
	put16(&h[94], LasHeaderSize); // header_size
	put32(&h[96], LasHeaderSize); // offset_to_point_data
	h[104] = 1; // point_data_format
	put16(&h[105], LasRecordSize);
	put32(&h[107], num_points); // number_of_point_records
	for(int r = 0; r < 5; r++)
	{
		put32(&h[111 + 4 * r], points_by_return[r]); // number_of_points_by_return[r]
	}
	putF64(&h[131], scale_d);
	putF64(&h[139], scale_d);
	putF64(&h[147], scale_d);
	// offsets 155..178 stay 0
	putF64(&h[179], max_x);
	putF64(&h[187], min_x);
	putF64(&h[195], max_y);
	putF64(&h[203], min_y);
	putF64(&h[211], max_z);
	putF64(&h[219], min_z);

	std::cout << "processing: " << filename << " points " << buffer->size() << std::endl;
	const auto start = std::chrono::high_resolution_clock::now();

	mlaz::WriterOptions options;
	mlaz::Writer writer(filename, h.data(), h.size(), sn.data(), sn.size(), options);

	// records in frame-sized batches, so the RAM cost is one frame, not the whole chunk
	std::vector<uint8_t> batch(size_t(options.block) * LasRecordSize);
	size_t inBatch = 0;
	for(size_t i = 0; i < buffer->size(); i += step)
	{
		const auto& p = buffer->at(i);
		uint8_t* r = &batch[inBatch * LasRecordSize];
		putI32(r + 0, quantize((p.x - 0.0) / scale_d));
		putI32(r + 4, quantize((p.y - 0.0) / scale_d));
		putI32(r + 8, quantize((p.z - 0.0) / scale_d));
		put16(r + 12, static_cast<uint16_t>(p.intensity));
		// return number (bits 0-2) and number of returns (bits 3-5) as LASzip's 3-bit fields; scan direction and edge 0
		r[14] = static_cast<uint8_t>((p.return_number & 0x07) | ((p.number_of_returns & 0x07) << 3));
		r[15] = p.tag & 0x1F; // LAS 1.2 classification has 5 bits (as LASzip's bit field)
		r[16] = 0; // scan_angle_rank
		r[17] = static_cast<uint8_t>(p.laser_id); // user_data
		put16(r + 18, 0); // point_source_ID
		putF64(r + 20, p.timestamp * 1e-9); // gps_time
		if(++inBatch == options.block)
		{
			writer.append(batch.data(), inBatch);
			inBatch = 0;
		}
	}
	if(inBatch)
	{
		writer.append(batch.data(), inBatch);
	}
	writer.close();
	stats.m_pointsCount = writer.points();

	const auto end = std::chrono::high_resolution_clock::now();
	const std::chrono::duration<float> elapsed_seconds = end - start;
	stats.m_saveDurationSec1 = elapsed_seconds.count();
	stats.m_sizeMb = static_cast<float>(writer.bytes()) / (1024 * 1024);
	std::cout << "exportMlaz DONE " << stats.m_pointsCount << " points" << std::endl;
	return stats;
}
catch(const std::exception& e)
{
	std::cerr << "mLAZ ERROR: saving '" << filename << "': " << e.what() << std::endl;
	return std::nullopt;
}
catch(...)
{
	std::cerr << "mLAZ ERROR: saving '" << filename << "': unknown error" << std::endl;
	return std::nullopt;
}
} // namespace mandeye
