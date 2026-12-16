#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include <opencv2/core.hpp>

#include "CalibrationStorage.hpp"

// Small helpers shared by CaptureStorage, CalibrationStorage and
// CameraProfileStorage. They perform no UI work and never throw for expected
// I/O failures.
namespace storage_utils {

// ISO-8601 UTC timestamp, for example "2026-12-15T21:30:00Z".
std::string utcTimestamp(std::chrono::system_clock::time_point timePoint);

// Removes a file and ignores every error (used to roll back partial writes).
void removeFileQuietly(const std::filesystem::path& path);

// Writes the whole buffer in binary mode. Returns false on any stream error.
bool writeBytes(const std::filesystem::path& path, const std::vector<unsigned char>& bytes);

// Parses file names such as "000042.png" into 42. Rejects non-digit stems and
// values that do not fit in 32 bits.
bool numericStem(const std::filesystem::path& path, std::uint32_t& id);

// YAML (cv::FileStorage) serialization of camera identity and capture mode.
// Readers leave fields untouched when the node or a key is missing, so files
// written by older versions still load.
void readCameraIdentity(const cv::FileNode& node, CameraIdentity& identity);
void writeCameraIdentity(cv::FileStorage& storage, const char* name, const CameraIdentity& identity);
void readCaptureConfiguration(const cv::FileNode& node, CaptureConfiguration& capture);
void writeCaptureConfiguration(cv::FileStorage& storage, const char* name, const CaptureConfiguration& capture);

} // namespace storage_utils
