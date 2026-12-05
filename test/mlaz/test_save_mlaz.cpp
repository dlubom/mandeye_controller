// Writes the same LidarPoint buffers with saveLaz (.laz and .las) and saveMlaz (.mlaz) into OUTDIR,
// for check_save_mlaz.py to compare. Also checks the "point_format" switch parsing.
//   test_save_mlaz OUTDIR
#include "lidars/livoxsdk2/LivoxTagStats.h"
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

// Deterministic buffer covering values the LAS record has to cut down or keep: tag = i % 256 (all bits;
// classification keeps bits 0-4, point_source_ID the whole byte - check_save_mlaz.py relies on it), laser_id > 255,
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

// Livox tag histogram reported in statusNNNN.json (lidar.last_chunk_livox_tag).
void checkTagStats()
{
	mandeye::LivoxTagStats empty;
	auto j = empty.produceStatus();
	expect(j["points"] == 0 && j["bits_5_7_points"] == 0 && j["histogram"].empty() && j["by_head"].empty(), "tag stats: no heads -> zero counts");

	mandeye::LivoxTagStats stats;
	auto& a = stats.byHandle[7];
	a.serialNumber = "47MDL9A0020061";
	for(int tag = 0; tag < 256; tag++)
		for(int k = 0; k <= tag % 3; k++) // tag t counted t%3+1 times
			a.record(uint8_t(tag));
	auto& b = stats.byHandle[9]; // head without serial number
	b.record(0x20);
	b.record(0x20);
	b.record(0x01);
	stats.byHandle[11]; // discovered head that sent no points

	uint64_t pointsA = 0, bitsA = 0;
	for(int tag = 0; tag < 256; tag++)
	{
		pointsA += tag % 3 + 1;
		bitsA += (tag & 0xE0) ? tag % 3 + 1 : 0;
	}
	j = stats.produceStatus();
	const auto& heads = j["by_head"];
	expect(heads.size() == 3, "tag stats: one entry per head");
	const auto& ja = heads[0];
	bool histogramOk = ja["histogram"].size() == 256;
	for(int tag = 0; tag < 256 && histogramOk; tag++)
		histogramOk = ja["histogram"].value(std::to_string(tag), uint64_t(0)) == uint64_t(tag % 3 + 1);
	expect(ja["handle"] == 7 && ja["serial_number"] == "47MDL9A0020061", "tag stats: handle and serial number");
	expect(histogramOk, "tag stats: all 256 tag values counted");
	expect(ja["points"] == pointsA && ja["bits_5_7_points"] == bitsA, "tag stats: head points and bits 5-7 points");
	const auto& jb = heads[1];
	expect(jb["serial_number"].is_null() && jb["points"] == 3 && jb["bits_5_7_points"] == 2 &&
			   jb["histogram"] == nlohmann::json({{"1", 1}, {"32", 2}}),
		   "tag stats: sparse histogram, null serial number");
	const auto& jc = heads[2];
	expect(jc["points"] == 0 && jc["histogram"].empty(), "tag stats: head without points");
	expect(j["points"] == pointsA + 3 && j["bits_5_7_points"] == bitsA + 2 && j["histogram"]["32"] == 3 + 2,
		   "tag stats: totals over heads"); // tag 32: 32%3+1 = 3 from head 7, 2 from head 9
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
	checkTagStats();
	checkFailedSave(dir);
	writeCase(dir, "small", 123457); // several mLAZ frames, last one partial
	writeCase(dir, "empty", 0);
	writeCase(dir, "one", 1);
	writeCase(dir, "decimated", 4500001); // > 4 mln -> step 3, bounds from the whole buffer
	std::cout << (failures ? "FAILED" : "OK") << std::endl;
	return failures ? 1 : 0;
}
