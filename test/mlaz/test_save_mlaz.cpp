// Writes the same LidarPoint buffers with saveLaz (.laz and .las) and saveMlaz (.mlaz) into OUTDIR,
// for check_save_mlaz.py to compare. Also checks the "point_format" switch parsing.
//   test_save_mlaz OUTDIR
#include "save_laz.h"
#include "save_mlaz.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <string>

using mandeye::LidarPoint;
using mandeye::LidarPointsBuffer;
using mandeye::LidarPointsBufferPtr;

namespace
{
int failures = 0;

void expect(bool ok, const std::string& what)
{
	if(!ok)
	{
		std::cerr << "FAIL: " << what << std::endl;
		failures++;
	}
}

// Deterministic buffer covering values the LAS record has to cut down: tag bits 5-7, laser_id > 255,
// fractional and > 255 intensity, negative/zero/far coordinates, nanosecond timestamps near 2026,
// bound extremes off the decimation grid.
LidarPointsBufferPtr makeBuffer(size_t n)
{
	auto buffer = std::make_shared<LidarPointsBuffer>();
	uint64_t s = 0x9E3779B97F4A7C15ull;
	auto next = [&s]() {
		s ^= s << 13;
		s ^= s >> 7;
		s ^= s << 17;
		return s;
	};
	const uint64_t t0 = 1772284800000000000ull; // 2026-02-28 in ns
	for(size_t i = 0; i < n; i++)
	{
		LidarPoint p;
		const uint64_t r = next();
		p.x = float(int64_t(r % 400001) - 200000) / 1000.0f; // +-200 m
		p.y = float(int64_t((r >> 20) % 400001) - 200000) / 1000.0f;
		p.z = float(int64_t((r >> 40) % 60001) - 30000) / 1000.0f;
		if(i % 97 == 0)
			p.x = p.y = p.z = 0.0f;
		p.intensity = float(i % 300) + 0.37f;
		p.tag = uint8_t(i % 256);
		p.timestamp = t0 + i * 4167 + (r % 7);
		p.line_id = uint8_t(i % 4);
		p.laser_id = uint16_t(i % 300);
		buffer->push_back(p);
	}
	// Extremes of all six bounds off the decimation grid (indices 1, 2, 4, 5, n-3, n-2 are not multiples of
	// step 3 for n = 4500001) and off the 0.1 mm grid of the records: the header must give the bounds of the
	// stored records, not of the buffer and not the raw float values (check_save_mlaz.py).
	if(n >= 8)
	{
		(*buffer)[1].x = 250.00006f;
		(*buffer)[4].x = -250.00006f;
		(*buffer)[5].y = 250.00006f;
		(*buffer)[2].y = -250.00006f;
		(*buffer)[n - 2].z = 40.00006f;
		(*buffer)[n - 3].z = -40.00006f;
	}
	return buffer;
}

void writeCase(const std::filesystem::path& dir, const std::string& name, size_t n)
{
	auto buffer = makeBuffer(n);
	const std::string sn = "0 47MDL9A0020061\n";
	const auto laz = mandeye::saveLaz((dir / (name + ".laz")).string(), buffer);
	const auto las = mandeye::saveLaz((dir / (name + ".las")).string(), buffer);
	const auto mlaz = mandeye::saveMlaz((dir / (name + ".mlaz")).string(), buffer, sn);
	expect(laz && las && mlaz, name + ": all three files written");
	if(laz && mlaz)
	{
		expect(laz->m_pointsCount == mlaz->m_pointsCount, name + ": same point count in stats");
		expect(laz->m_decimationStep == mlaz->m_decimationStep, name + ": same decimation step in stats");
	}
	std::cout << name << ": " << n << " points in buffer, " << (mlaz ? mlaz->m_pointsCount : 0) << " written, step "
			  << (mlaz ? mlaz->m_decimationStep : 0) << std::endl;
}

// A failed mLAZ save (here: the file exists, the writer never replaces one) must return nullopt
// without throwing, so the controller can fall back to LAZ; no file is touched or left behind.
void checkFailedSave(const std::filesystem::path& dir)
{
	const auto path = dir / "exists.mlaz";
	{
		std::ofstream f(path, std::ios::binary | std::ios::trunc);
		f << "keep";
	}
	std::optional<mandeye::LazStats> stats;
	bool threw = false;
	try
	{
		stats = mandeye::saveMlaz(path.string(), makeBuffer(1000), "");
	}
	catch(...)
	{
		threw = true;
	}
	std::ifstream f(path, std::ios::binary);
	const std::string content((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
	expect(!threw && !stats, "failed save -> nullopt, no exception");
	expect(content == "keep", "failed save -> existing file untouched");
	expect(!std::filesystem::exists(path.string() + ".part"), "failed save -> no .part left");
	std::filesystem::remove(path);
}

void checkSwitch()
{
	using mandeye::PointFormat;
	using mandeye::resolvePointFormat;
	const std::string livox = "LIVOX_SDK2";
	auto fmt = [&](const char* json, const std::string& sdk) { return resolvePointFormat(nlohmann::json::parse(json), sdk); };

	auto s = fmt("{}", livox);
	expect(s.format == PointFormat::Laz && s.warning.empty(), "missing key -> LAZ, no warning");
	s = resolvePointFormat(nlohmann::json(), livox);
	expect(s.format == PointFormat::Laz && s.warning.empty(), "no config -> LAZ, no warning");
	s = fmt(R"({"point_format":"laz"})", livox);
	expect(s.format == PointFormat::Laz && s.warning.empty(), "laz -> LAZ");
	s = fmt(R"({"point_format":"mlaz"})", livox);
	expect(s.format == PointFormat::Mlaz && s.warning.empty(), "mlaz + Livox -> mLAZ");
	s = fmt(R"({"point_format":"both"})", livox);
	expect(s.format == PointFormat::Both && s.warning.empty(), "both + Livox -> both");
	s = fmt(R"({"point_format":"MLAZ"})", livox);
	expect(s.format == PointFormat::Laz && !s.warning.empty(), "unknown value -> LAZ + warning");
	s = fmt(R"({"point_format":1})", livox);
	expect(s.format == PointFormat::Laz && !s.warning.empty(), "non-string -> LAZ + warning");
	s = fmt(R"({"point_format":"mlaz"})", "OUSTER");
	expect(s.format == PointFormat::Laz && !s.warning.empty(), "mlaz + other LiDAR -> LAZ + warning");
	s = fmt(R"({"point_format":"both"})", "BUTTER_LIDAR");
	expect(s.format == PointFormat::Laz && !s.warning.empty(), "both + other LiDAR -> LAZ + warning");
	expect(mandeye::mlazGeneratingSoftware() == std::string("Mandeye mLAZ ") + MANDEYE_MLAZ_VERSION, "generating software");
}
} // namespace

int main(int argc, char** argv)
{
	if(argc != 2)
	{
		std::cerr << "usage: test_save_mlaz OUTDIR" << std::endl;
		return 2;
	}
	const std::filesystem::path dir = argv[1];
	std::filesystem::create_directories(dir);
	checkSwitch();
	checkFailedSave(dir);
	writeCase(dir, "small", 123457); // several mLAZ frames, last one partial
	writeCase(dir, "empty", 0);
	writeCase(dir, "one", 1);
	writeCase(dir, "decimated", 4500001); // > 4 mln -> step 3, buffer extremes not written
	std::cout << (failures ? "FAILED" : "OK") << std::endl;
	return failures ? 1 : 0;
}
