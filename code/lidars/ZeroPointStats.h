#pragma once

#include <cstdint>
#include <map>
#include <nlohmann/json.hpp>
#include <string>
#include <utility>

namespace mandeye
{

inline bool dropZeroXyzFromConfig(const nlohmann::json& config)
{
	const auto setting = config.find("drop_zero_xyz");
	return setting == config.end() || !setting->is_boolean() || setting->get<bool>();
}

struct ZeroPointCounts
{
	uint64_t inputPoints{0};
	uint64_t zeroPoints{0};

	bool record(int32_t x, int32_t y, int32_t z, bool filterEnabled)
	{
		const bool zero = x == 0 && y == 0 && z == 0;
		++inputPoints;
		zeroPoints += zero;
		return zero && filterEnabled;
	}

	nlohmann::json produceStatus(bool filterEnabled) const
	{
		return {
			{"input_points", inputPoints},
			{"zero_points", zeroPoints},
			{"zero_percent", inputPoints ? nlohmann::json(100.0 * zeroPoints / inputPoints) : nlohmann::json(nullptr)},
			{"filtered_points", filterEnabled ? zeroPoints : 0},
		};
	}
};

struct ZeroPointStats
{
	struct Head : ZeroPointCounts
	{
		std::string serialNumber;
	};

	bool filterEnabled{true};
	std::map<uint32_t, Head> byHandle;

	nlohmann::json produceStatus() const
	{
		ZeroPointCounts total;
		auto heads = nlohmann::json::array();
		for(const auto& [handle, head] : byHandle)
		{
			total.inputPoints += head.inputPoints;
			total.zeroPoints += head.zeroPoints;
			auto entry = head.produceStatus(filterEnabled);
			entry["handle"] = handle;
			entry["serial_number"] = head.serialNumber.empty() ? nlohmann::json(nullptr) : nlohmann::json(head.serialNumber);
			heads.push_back(std::move(entry));
		}
		auto status = total.produceStatus(filterEnabled);
		status["filter_enabled"] = filterEnabled;
		status["by_head"] = std::move(heads);
		return status;
	}
};

} // namespace mandeye
