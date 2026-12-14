#include "FileSystemClient.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace
{
int failures = 0;

void expect(bool ok, const std::string& what)
{
	std::cout << (ok ? "ok   " : "FAIL ") << what << std::endl;
	if(!ok)
		failures++;
}

const char* const ManifestName = "mandala_manifest.txt";
const char* const ChunkFiles[]{"lidar0000.laz", "lidar0000.mlaz", "lidar0000.sn", "imu0000.csv", "status0000.json"};

std::string sessionDir(const char* prefix, int id)
{
	char name[64];
	snprintf(name, sizeof(name), "%s_%04d", prefix, id);
	return name;
}

void writeFile(const fs::path& path, const std::string& content)
{
	std::ofstream out(path, std::ios::binary | std::ios::trunc);
	out << content;
}

std::string readFile(const fs::path& path)
{
	std::ifstream in(path, std::ios::binary);
	return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

void writeSession(const fs::path& dir, const std::string& tag)
{
	fs::create_directories(dir);
	for(const char* file : ChunkFiles)
		writeFile(dir / file, tag + " " + dir.filename().string() + "/" + file);
}

std::map<std::string, std::string> recordings(const fs::path& root)
{
	std::map<std::string, std::string> files;
	for(const auto& entry : fs::recursive_directory_iterator(root))
	{
		const auto name = entry.path().filename().string();
		if(entry.is_regular_file() && name != ManifestName && name != "version.txt")
			files[fs::relative(entry.path(), root).string()] = readFile(entry.path());
	}
	return files;
}

std::set<std::string> directories(const fs::path& root)
{
	std::set<std::string> dirs;
	for(const auto& entry : fs::directory_iterator(root))
		if(entry.is_directory())
			dirs.insert(entry.path().filename().string());
	return dirs;
}

struct Start
{
	bool stopOk{false};
	bool continuousOk{false};
	int id{-1};
	std::string stopDir;
	std::string continuousDir;
};

Start startController(const fs::path& root)
{
	Start s;
	mandeye::FileSystemClient files(root.string());
	s.stopOk = files.CreateDirectoryForStopScans(s.stopDir, s.id);
	s.continuousOk = files.CreateDirectoryForContinousScanning(s.continuousDir, s.id);
	if(s.stopOk)
		writeSession(s.stopDir, "new");
	if(s.continuousOk)
		writeSession(s.continuousDir, "new");
	return s;
}

fs::path freshRoot(const fs::path& work, const std::string& name)
{
	const fs::path root = work / name;
	fs::remove_all(root);
	fs::create_directories(root);
	return root;
}

void checkStart(const std::string& name, const fs::path& root, int expectedId)
{
	const auto before = recordings(root);
	const auto dirsBefore = directories(root);
	const Start s = startController(root);
	expect(s.stopOk && s.continuousOk, name + ": start creates both session directories");
	expect(s.id == expectedId, name + ": session number " + std::to_string(s.id) + ", expected " + std::to_string(expectedId));
	expect(!dirsBefore.count(fs::path(s.stopDir).filename().string()) && !dirsBefore.count(fs::path(s.continuousDir).filename().string()),
		   name + ": session directories did not exist before the start");
	const auto after = recordings(root);
	bool kept = true;
	for(const auto& [path, content] : before)
	{
		const auto it = after.find(path);
		if(it == after.end() || it->second != content)
		{
			kept = false;
			std::cout << "     changed: " << path << std::endl;
		}
	}
	expect(kept, name + ": all " + std::to_string(before.size()) + " recorded files unchanged");
}

void checkScenario(const fs::path& work,
				   const std::string& name,
				   const std::vector<int>& stopIds,
				   const std::vector<int>& continuousIds,
				   const std::optional<std::string>& manifest,
				   int expectedId)
{
	const fs::path root = freshRoot(work, name);
	for(int id : stopIds)
		writeSession(root / sessionDir("stopScans", id), "old");
	for(int id : continuousIds)
		writeSession(root / sessionDir("continousScanning", id), "old");
	if(manifest)
		writeFile(root / ManifestName, *manifest);
	checkStart(name, root, expectedId);
}

void checkNormalStarts(const fs::path& work)
{
	const fs::path root = freshRoot(work, "empty_card");
	checkStart("empty_card first start", root, 0);
	checkStart("empty_card second start", root, 1);
	checkStart("empty_card third start", root, 2);
}

void checkOccupiedDirectory(const fs::path& work)
{
	const fs::path root = freshRoot(work, "occupied");
	writeSession(root / sessionDir("continousScanning", 7), "old");
	const auto before = recordings(root);
	mandeye::FileSystemClient files(root.string());
	std::string dir;
	const bool created = files.CreateDirectoryForContinousScanning(dir, 7);
	expect(!created, "occupied: an existing session directory is refused");
	expect(recordings(root) == before, "occupied: recorded files unchanged");
}
} // namespace

int main(int argc, char** argv)
{
	if(argc != 2)
	{
		std::cerr << "usage: test_session_dirs WORKDIR" << std::endl;
		return 2;
	}
	const fs::path work = fs::absolute(argv[1]);
	fs::create_directories(work);

	checkNormalStarts(work);
	checkScenario(work, "consistent_manifest", {0, 1, 2}, {0, 1, 2}, std::string("3\n"), 3);
	checkScenario(work, "missing_manifest", {0, 1, 2}, {0, 1, 2}, std::nullopt, 3);
	checkScenario(work, "empty_manifest", {0, 1, 2}, {0, 1, 2}, std::string(""), 3);
	checkScenario(work, "garbage_manifest", {0, 1, 2}, {0, 1, 2}, std::string("x7\n"), 3);
	checkScenario(work, "negative_manifest", {0, 1, 2}, {0, 1, 2}, std::string("-5\n"), 3);
	checkScenario(work, "huge_manifest", {0, 1, 2}, {0, 1, 2}, std::string("99999999999\n"), 3);
	checkScenario(work, "stale_manifest", {0, 1, 2}, {0, 1, 2}, std::string("1\n"), 3);
	checkScenario(work, "manifest_ahead", {0, 1, 2}, {0, 1, 2}, std::string("10\n"), 10);
	checkScenario(work, "deleted_sessions", {0, 1, 4}, {0, 1, 4}, std::nullopt, 5);
	checkScenario(work, "continuous_only", {}, {5}, std::string("2\n"), 6);
	checkScenario(work, "stop_only", {6}, {}, std::nullopt, 7);
	checkOccupiedDirectory(work);

	std::cout << (failures ? "FAILED" : "OK") << std::endl;
	return failures ? 1 : 0;
}
