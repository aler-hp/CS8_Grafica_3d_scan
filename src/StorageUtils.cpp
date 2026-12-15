#include "StorageUtils.hpp"

#include <algorithm>
#include <cctype>
#include <ctime>
#include <exception>
#include <fstream>
#include <limits>
#include <system_error>

namespace storage_utils {

std::string utcTimestamp(std::chrono::system_clock::time_point timePoint)
{
    const std::time_t rawTime = std::chrono::system_clock::to_time_t(timePoint);
    std::tm utc{};
#ifdef _WIN32
    gmtime_s(&utc, &rawTime);
#else
    gmtime_r(&rawTime, &utc);
#endif

    char buffer[32] = {};
    std::strftime(buffer, sizeof(buffer), "%Y-%m-%dT%H:%M:%SZ", &utc);
    return std::string(buffer);
}

void removeFileQuietly(const std::filesystem::path& path)
{
    std::error_code error;
    std::filesystem::remove(path, error);
}

bool writeBytes(const std::filesystem::path& path, const std::vector<unsigned char>& bytes)
{
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (!output) {
        return false;
    }

    output.write(
        reinterpret_cast<const char*>(bytes.data()),
        static_cast<std::streamsize>(bytes.size()));
    output.close();
    return static_cast<bool>(output);
}

bool numericStem(const std::filesystem::path& path, std::uint32_t& id)
{
    const std::string stem = path.stem().string();
    if (stem.empty() ||
        !std::all_of(stem.begin(), stem.end(), [](unsigned char c) { return std::isdigit(c) != 0; })) {
        return false;
    }
    try {
        const unsigned long value = std::stoul(stem);
        if (value > std::numeric_limits<std::uint32_t>::max()) {
            return false;
        }
        id = static_cast<std::uint32_t>(value);
        return true;
    } catch (const std::exception&) {
        return false;
    }
}

void readCameraIdentity(const cv::FileNode& node, CameraIdentity& identity)
{
    if (node.empty() || !node.isMap()) {
        return;
    }
    if (!node["device_id"].empty()) {
        node["device_id"] >> identity.deviceId;
    }
    if (!node["name"].empty()) {
        node["name"] >> identity.name;
    }
    if (!node["short_id"].empty()) {
        node["short_id"] >> identity.shortId;
    }
    if (!node["device_index"].empty()) {
        node["device_index"] >> identity.deviceIndex;
    }
    if (!node["backend"].empty()) {
        node["backend"] >> identity.backend;
    }
}

void writeCameraIdentity(cv::FileStorage& storage, const char* name, const CameraIdentity& identity)
{
    storage << name << "{";
    storage << "device_id" << identity.deviceId;
    storage << "name" << identity.name;
    storage << "short_id" << identity.shortId;
    storage << "device_index" << identity.deviceIndex;
    storage << "backend" << identity.backend;
    storage << "}";
}

void readCaptureConfiguration(const cv::FileNode& node, CaptureConfiguration& capture)
{
    if (node.empty() || !node.isMap()) {
        return;
    }
    if (!node["width"].empty()) {
        node["width"] >> capture.width;
    }
    if (!node["height"].empty()) {
        node["height"] >> capture.height;
    }
    if (!node["fps"].empty()) {
        node["fps"] >> capture.fps;
    }
    if (!node["fourcc"].empty()) {
        node["fourcc"] >> capture.fourcc;
    }
    if (!node["backend"].empty()) {
        node["backend"] >> capture.backend;
    }
}

void writeCaptureConfiguration(cv::FileStorage& storage, const char* name, const CaptureConfiguration& capture)
{
    storage << name << "{";
    storage << "width" << capture.width;
    storage << "height" << capture.height;
    storage << "fps" << capture.fps;
    storage << "fourcc" << capture.fourcc;
    storage << "backend" << capture.backend;
    storage << "}";
}

} // namespace storage_utils
