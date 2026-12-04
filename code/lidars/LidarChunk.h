#pragma once

#include "lidars/BaseLidarClient.h"
#include "lidars/ZeroPointStats.h"
#include <optional>
#include <utility>

namespace mandeye
{

struct LidarChunk
{
	LidarPointsBufferPtr points;
	LidarIMUBufferPtr imu;
	std::optional<ZeroPointStats> zeroPoints;
};

// Keep chunk diagnostics optional so previously built LiDAR plugins retain their BaseLidarClient ABI.
class ChunkedLidarClient : public BaseLidarClient
{
public:
	virtual LidarChunk retrieveChunk() = 0;
};

inline LidarChunk retrieveChunk(BaseLidarClient& client)
{
	if(auto* chunked = dynamic_cast<ChunkedLidarClient*>(&client))
	{
		return chunked->retrieveChunk();
	}
	auto [points, imu] = client.retrieveData();
	return {std::move(points), std::move(imu), std::nullopt};
}

} // namespace mandeye
