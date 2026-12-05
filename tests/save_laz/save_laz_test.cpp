#include "save_laz.h"
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <laszip/laszip_api.h>

namespace
{
bool containsTestPoint(const std::filesystem::path& path)
{
	laszip_POINTER reader;
	if(laszip_create(&reader))
		return false;

	laszip_BOOL compressed;
	bool valid = false;
	if(!laszip_open_reader(reader, path.c_str(), &compressed))
	{
		laszip_header* header;
		laszip_point* point;
		valid = compressed && !laszip_get_header_pointer(reader, &header) && header->number_of_point_records == 1 && !laszip_read_point(reader) &&
				!laszip_get_point_pointer(reader, &point) && point->intensity == 37;
		if(laszip_close_reader(reader))
			valid = false;
	}
	return !laszip_destroy(reader) && valid;
}
} // namespace

int main()
{
	char directory[] = "save-laz-XXXXXX";
	if(!mkdtemp(directory))
		return 1;

	const std::filesystem::path root(directory);
	const auto path = root / "scan.laz";
	const auto missingPath = root / "missing" / "scan.laz";
	auto points = std::make_shared<mandeye::LidarPointsBuffer>();
	points->emplace_back().intensity = 37;
	const auto stats = mandeye::saveLaz(path.string(), points);
	const bool saved = stats && stats->m_pointsCount == 1 && containsTestPoint(path);
	const bool rejected = !mandeye::saveLaz(missingPath.string(), points) && !std::filesystem::exists(missingPath);
	std::filesystem::remove_all(root);

	if(!saved)
		std::cerr << "Unexpected result for successful save\n";
	if(!rejected)
		std::cerr << "Unexpected result for failed open\n";
	return saved && rejected ? 0 : 1;
}
