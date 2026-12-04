#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <nlohmann/json.hpp>
#include <string>
#include <utility>

namespace mandeye
{

// Histogram of the Livox point tag byte (Mid-360 protocol 1.2.1.3.4: bits 0-1 adjacent-object
// confidence, 2-3 rain/fog/dust, 4-5 other, 6-7 reserved). The LAS classification keeps only bits 0-4,
// so bits_5_7_points counts the points whose tag the classification alone does not show.
struct LivoxTagCounts
{
	std::array<uint64_t, 256> counts{};

	void record(uint8_t tag)
	{
		++counts[tag];
	}

	nlohmann::json produceStatus() const
	{
		uint64_t points = 0;
		uint64_t bits57 = 0;
		auto histogram = nlohmann::json::object(); // "tag value" -> points, tags without points left out
		for(size_t tag = 0; tag < counts.size(); tag++)
		{
			if(!counts[tag])
				continue;
			points += counts[tag];
			if(tag & 0xE0)
				bits57 += counts[tag];
			histogram[std::to_string(tag)] = counts[tag];
		}
		return {{"points", points}, {"bits_5_7_points", bits57}, {"histogram", std::move(histogram)}};
	}
};

struct LivoxTagStats
{
	struct Head : LivoxTagCounts
	{
		std::string serialNumber;
	};

	std::map<uint32_t, Head> byHandle;

	nlohmann::json produceStatus() const
	{
		LivoxTagCounts total;
		auto heads = nlohmann::json::array();
		for(const auto& [handle, head] : byHandle)
		{
			for(size_t tag = 0; tag < head.counts.size(); tag++)
				total.counts[tag] += head.counts[tag];
			auto entry = head.produceStatus();
			entry["handle"] = handle;
			entry["serial_number"] = head.serialNumber.empty() ? nlohmann::json(nullptr) : nlohmann::json(head.serialNumber);
			heads.push_back(std::move(entry));
		}
		auto status = total.produceStatus();
		status["by_head"] = std::move(heads);
		return status;
	}
};

} // namespace mandeye
