#include "lidars/dummy/ButterLidar.h"

#include <charconv>
#include <cstdlib>
#include <iostream>
#include <string_view>
namespace mandeye
{

ButterLidar::~ButterLidar()
{
	isDone = true;
	if(m_watchThread.joinable())
	{
		m_watchThread.join();
	}
}

nlohmann::json ButterLidar::produceStatus()
{
	nlohmann::json data;
	data["ButterLidar"]["status"]["init_success"] = true; // Simulate successful initialization
	data["ButterLidar"]["status"]["is_done"] = isDone.load(); // Current status of the data thread
	data["ButterLidar"]["status"]["received_point_messages"] = m_recivedPointMessages.load(); // Number of received point messages

	return data;
}
bool ButterLidar::startListener(const std::string& interfaceIp)
{
	std::cout << "ButterLidar: startListener called with interfaceIp: " << interfaceIp << std::endl;
	if(const auto* rate = std::getenv("MANDEYE_BUTTER_POINTS_PER_SECOND"))
	{
		const std::string_view value(rate);
		int pointsPerSecond = 0;
		const auto end = value.data() + value.size();
		const auto parsed = std::from_chars(value.data(), end, pointsPerSecond);
		if(parsed.ec != std::errc{} || parsed.ptr != end || pointsPerSecond < 10 || pointsPerSecond > 400000 || pointsPerSecond % 10 != 0)
		{
			std::cerr << "MANDEYE_BUTTER_POINTS_PER_SECOND must be a multiple of 10 between 10 and 400000\n";
			return false;
		}
		m_pointsPerTick = pointsPerSecond / 10;
	}
	std::lock_guard<std::mutex> lock(m_bufferImuMutex);
	// Simulate starting the listener
	m_watchThread = std::thread(&ButterLidar::DataThreadFunction, this);
	return true; // Simulate success
}

void ButterLidar::startLog()
{
	std::cout << "ButterLidar: startLog called" << std::endl;
	// Initialize buffers
	std::lock_guard<std::mutex> lock(m_bufferImuMutex);
	m_bufferLidarPtr = std::make_shared<LidarPointsBuffer>();
	m_bufferIMUPtr = std::make_shared<LidarIMUBuffer>();
	// Simulate starting log
	std::cout << "ButterLidar: Logging started" << std::endl;
}

void ButterLidar::stopLog()
{
	std::lock_guard<std::mutex> lock(m_bufferImuMutex);
	// Stop the data thread
	m_bufferLidarPtr.reset();
	m_bufferIMUPtr.reset();
	std::cout << "ButterLidar: stopLog called" << std::endl;
}

std::pair<LidarPointsBufferPtr, LidarIMUBufferPtr> ButterLidar::retrieveData()
{
	std::cout << "ButterLidar: retrieveData called" << std::endl;
	// Return empty buffers for now

	std::lock_guard<std::mutex> lock(m_bufferImuMutex);

	LidarPointsBufferPtr returnPointerLidar{std::make_shared<LidarPointsBuffer>()};
	LidarIMUBufferPtr returnPointerImu{std::make_shared<LidarIMUBuffer>()};
	std::swap(m_bufferIMUPtr, returnPointerImu);
	std::swap(m_bufferLidarPtr, returnPointerLidar);
	return std::pair<LidarPointsBufferPtr, LidarIMUBufferPtr>(returnPointerLidar, returnPointerImu);
}

void ButterLidar::DataThreadFunction()
{
	std::cout << "ButterLidar: DataThreadFunction started" << std::endl;
	using namespace std::chrono;
	const bool loadTest = m_pointsPerTick > 1;
	const int imuPerTick = loadTest ? 20 : 1;
	auto nextTick = steady_clock::now();
	while(!isDone)
	{
		nextTick += milliseconds(100);
		std::this_thread::sleep_until(nextTick);
		const auto timestamp = loadTest ? duration_cast<nanoseconds>(system_clock::now().time_since_epoch()).count() : 1234567890;
		std::lock_guard<std::mutex> lock(m_bufferImuMutex);
		if(m_bufferLidarPtr)
		{
			for(int i = 0; i < m_pointsPerTick; ++i)
			{
				LidarPoint point;
				point.x = 1.0f + (i % 1024) * 0.001f;
				point.y = 2.0f + (i * 13 % 1024) * 0.001f;
				point.z = 3.0f + (i * 17 % 1024) * 0.001f;
				point.intensity = static_cast<float>(100 + i % 100);
				point.timestamp = timestamp;
				m_bufferLidarPtr->push_back(point);
			}
		}
		if(m_bufferIMUPtr)
		{
			LidarIMU imuData{};
			imuData.gyro_x = 0.01f; // Example data
			imuData.gyro_y = 0.02f;
			imuData.gyro_z = 0.03f;
			imuData.acc_x = 0.1f;
			imuData.acc_y = 0.2f;
			imuData.acc_z = 0.3f;
			imuData.timestamp = timestamp;
			imuData.epoch_time = imuData.timestamp;
			for(int i = 0; i < imuPerTick; ++i)
				m_bufferIMUPtr->push_back(imuData);
		}
		m_recivedPointMessages.fetch_add(1); // Increment the counter for received point messages
	}
	std::cout << "ButterLidar: DataThreadFunction ended" << std::endl;
}
} // namespace mandeye
