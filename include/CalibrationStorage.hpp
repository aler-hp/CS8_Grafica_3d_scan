#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include <opencv2/core.hpp>

#include "CalibrationDetector.hpp"

// Hardware information captured for a physical camera. deviceId is the
// normalized Windows hardware path when available; deviceIndex is stored only
// as diagnostic information and is never treated as a persistent identifier.
struct CameraIdentity {
    std::string deviceId;
    std::string name;
    std::string shortId;
    int deviceIndex = -1;
    std::string backend;

    bool hasHardwareId() const { return !deviceId.empty(); }
};

struct CaptureConfiguration {
    int width = 0;
    int height = 0;
    double fps = 0.0;
    std::string fourcc;
    std::string backend;
};

struct RigConfiguration {
    bool hasBaseline = false;
    double baselineMm = 0.0;
    bool hasWorkingDistance = false;
    double workingDistanceMm = 0.0;
    std::string cameraPositioning;
    std::string notes;
};

enum class CalibrationSessionKind {
    FullIntrinsic,
    QuickStereoRecalibration,
    Validation
};

enum class CalibrationSessionStatus {
    Collecting,
    PendingExtrinsicCalibration,
    IntrinsicsCalibrated,
    ValidationDataset,
    ValidationPassed,
    ValidationFailed
};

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
    bool excluded = false;
    std::string validationError;
};

struct CalibrationSessionInfo {
    std::filesystem::path directory;
    std::string name;
    std::string createdAtUtc;
    PatternConfig pattern;
    std::size_t sampleCount = 0;
    std::size_t invalidCount = 0;
    std::size_t excludedCount = 0;

    CalibrationSessionKind kind = CalibrationSessionKind::FullIntrinsic;
    CalibrationSessionStatus status = CalibrationSessionStatus::Collecting;
    CameraIdentity leftCamera;
    CameraIdentity rightCamera;
    CaptureConfiguration leftCapture;
    CaptureConfiguration rightCapture;
    std::string leftProfileId;
    std::string rightProfileId;
    RigConfiguration rig;
};

struct CalibrationSessionOptions {
    CalibrationSessionKind kind = CalibrationSessionKind::FullIntrinsic;
    CameraIdentity leftCamera;
    CameraIdentity rightCamera;
    CaptureConfiguration leftCapture;
    CaptureConfiguration rightCapture;
    std::string leftProfileId;
    std::string rightProfileId;
    RigConfiguration rig;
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

    bool createSession(
        const PatternConfig& pattern,
        const CalibrationSessionOptions& options,
        CalibrationSessionInfo& created,
        std::string& error);

    // Updates session kind/status/profile references/rig metadata while keeping
    // the stored pattern and samples untouched.
    bool updateSessionInfo(
        const CalibrationSessionInfo& info,
        std::string& error) const;

    bool setSampleExcluded(
        const std::filesystem::path& sessionDirectory,
        std::uint32_t sampleId,
        bool excluded,
        std::string& error) const;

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
    static const char* sessionKindText(CalibrationSessionKind kind);
    static const char* sessionStatusText(CalibrationSessionStatus status);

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
