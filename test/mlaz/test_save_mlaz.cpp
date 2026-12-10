// Writes the same LidarPoint buffers with saveLaz (.laz and .las) and saveMlaz (.mlaz) into OUTDIR,
// for check_save_mlaz.py to compare. Also checks the "point_format" switch parsing.
//   test_save_mlaz OUTDIR
#include "save_data.h"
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
// fractional and > 255 intensity, negative/zero/far coordinates, nanosecond timestamps near 2026.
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
	return buffer;
}

// step: the decimation step the chunk save passes to both writers
void writeCase(const std::filesystem::path& dir, const std::string& name, size_t n, int step)
{
	auto buffer = makeBuffer(n);
	const std::string sn = "0 47MDL9A0020061\n";
	const auto laz = mandeye::saveLaz((dir / (name + ".laz")).string(), buffer, step);
	const auto las = mandeye::saveLaz((dir / (name + ".las")).string(), buffer, step);
	const auto mlaz = mandeye::saveMlaz((dir / (name + ".mlaz")).string(), buffer, sn, step);
	expect(laz && las && mlaz, name + ": all three files written");
	if(laz && mlaz)
	{
		expect(laz->m_pointsCount == mlaz->m_pointsCount, name + ": same point count in stats");
		expect(laz->m_decimationStep == step && mlaz->m_decimationStep == step, name + ": decimation step in stats = step passed");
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
		stats = mandeye::saveMlaz(path.string(), makeBuffer(1000), "", 1);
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

// The chunk save's step rule (the 4 million rule saveLaz used to apply inside)
void checkDecimationRule()
{
	using mandeye::chunkDecimationStep;
	expect(chunkDecimationStep(0) == 1, "step for 0 points = 1");
	expect(chunkDecimationStep(1) == 1, "step for 1 point = 1");
	expect(chunkDecimationStep(4000000) == 1, "step for 4000000 points = 1");
	expect(chunkDecimationStep(4000001) == 3, "step for 4000001 points = 3");
	expect(chunkDecimationStep(4500001) == 3, "step for 4500001 points = 3");
	expect(chunkDecimationStep(6000000) == 3, "step for 6000000 points = 3");
	expect(chunkDecimationStep(6000001) == 4, "step for 6000001 points = 4");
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
	checkDecimationRule();
	checkFailedSave(dir);
	// step from the chunk save's rule, as the controller passes it (same files as before the step became a parameter)
	writeCase(dir, "small", 123457, mandeye::chunkDecimationStep(123457)); // several mLAZ frames, last one partial
	writeCase(dir, "empty", 0, mandeye::chunkDecimationStep(0));
	writeCase(dir, "one", 1, mandeye::chunkDecimationStep(1));
	writeCase(dir, "decimated", 4500001, mandeye::chunkDecimationStep(4500001)); // > 4 mln -> step 3, bounds from the whole buffer
	// explicit steps: both writers follow the step they are given, with no thinning of their own
	writeCase(dir, "full", 4500001, 1); // > 4 mln and step 1
	writeCase(dir, "step2", 123457, 2);
	writeCase(dir, "step6", 123457, 6);
	std::cout << (failures ? "FAILED" : "OK") << std::endl;
	return failures ? 1 : 0;
}
