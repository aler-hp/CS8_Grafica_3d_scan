#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include <opencv2/core.hpp>

#include "CalibrationDetector.hpp"

struct CalibrationSample {
    std::uint32_t id = 0;
    std::string capturedAtUtc;
    std::string leftPath;
    std::string rightPath;
    int leftWidth = 0;
    int leftHeight = 0;
    int rightWidth = 0;
    int rightHeight = 0;
    std::vector<cv::Point2f> leftCorners;
    std::vector<cv::Point2f> rightCorners;
    bool valid = false;
    std::string validationError;
};

struct CalibrationSessionInfo {
    std::filesystem::path directory;
    std::string name;
    std::string createdAtUtc;
    PatternConfig pattern;
    std::size_t sampleCount = 0;
    std::size_t invalidCount = 0;
};

struct CalibrationSaveInput {
    cv::Mat left;
    cv::Mat right;
    std::vector<cv::Point2f> leftCorners;
    std::vector<cv::Point2f> rightCorners;
    PatternConfig pattern;
    std::chrono::system_clock::time_point capturedAt;
};

// Stores calibration sessions as directories containing original PNG pairs,
// corner coordinates and the pattern configuration in a FileStorage YAML file.
// It performs no UI work.
class CalibrationStorage {
public:
    explicit CalibrationStorage(std::filesystem::path root);

    CalibrationStorage(const CalibrationStorage&) = delete;
    CalibrationStorage& operator=(const CalibrationStorage&) = delete;

    bool initialize(std::string& error);
    const std::filesystem::path& root() const { return root_; }
    bool initialized() const { return initialized_; }

    std::vector<CalibrationSessionInfo> listSessions() const;

    bool createSession(
        const PatternConfig& pattern,
        CalibrationSessionInfo& created,
        std::string& error);

    bool openSession(
        const std::filesystem::path& directory,
        CalibrationSessionInfo& info,
        std::vector<CalibrationSample>& samples,
        std::string& error) const;

    bool saveSample(
        const std::filesystem::path& sessionDirectory,
        const CalibrationSaveInput& input,
        CalibrationSample& saved,
        std::string& error) const;

    bool deleteSample(
        const std::filesystem::path& sessionDirectory,
        std::uint32_t sampleId,
        std::string& error) const;

    static std::string formatId(std::uint32_t id);
    static const char* sessionFileName() { return "calibration.yml"; }

private:
    bool parseSession(
        const std::filesystem::path& directory,
        CalibrationSessionInfo& info,
        std::vector<CalibrationSample>& samples,
        bool decodeImages,
        std::string& error) const;

    bool writeSession(
        const std::filesystem::path& directory,
        const CalibrationSessionInfo& info,
        const std::vector<CalibrationSample>& samples,
        std::string& error) const;

    std::filesystem::path root_;
    bool initialized_ = false;
};
