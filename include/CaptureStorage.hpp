#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include <opencv2/core.hpp>

#include "CalibrationStorage.hpp"

struct CaptureInput {
    cv::Mat left;
    cv::Mat right;
    std::chrono::system_clock::time_point capturedAt;
    double leftTimestampMs = -1.0;
    double rightTimestampMs = -1.0;
    double leftReportedFps = 0.0;
    double rightReportedFps = 0.0;
    std::string leftFourcc;
    std::string rightFourcc;
};

struct CaptureRecord {
    std::uint32_t id = 0;
    std::string leftPath;   // Relative to the capture root, e.g. "left/000001.png"
    std::string rightPath;  // Relative to the capture root, e.g. "right/000001.png"
    std::string capturedAtUtc;
    int leftWidth = 0;
    int leftHeight = 0;
    int rightWidth = 0;
    int rightHeight = 0;
};

struct SaveResult {
    bool success = false;
    std::string error;
    CaptureRecord record;
};

// Session-level metadata for the normal object acquisition dataset. It is
// written to session.yml in the capture root and references the selected
// camera profiles and physical rig configuration without changing the existing
// left/right/metadata.csv layout.
struct CaptureSessionMetadata {
    std::string leftProfileId;
    std::string rightProfileId;
    CameraIdentity leftCamera;
    CameraIdentity rightCamera;
    CaptureConfiguration leftCapture;
    CaptureConfiguration rightCapture;
    PatternConfig pattern;
    RigConfiguration rig;
    std::string stereoCalibrationStatus = "not_calibrated";
};

class CaptureStorage {
public:
    explicit CaptureStorage(std::filesystem::path root);

    CaptureStorage(const CaptureStorage&) = delete;
    CaptureStorage& operator=(const CaptureStorage&) = delete;

    bool initialize(std::string& error);

    // Encodes both images before touching the filesystem, chooses a common
    // non-existing identifier, writes both PNGs and appends one metadata row.
    SaveResult savePair(const CaptureInput& input);

    bool writeSessionMetadata(const CaptureSessionMetadata& metadata, std::string& error) const;

    const std::filesystem::path& root() const { return root_; }
    const std::vector<CaptureRecord>& history() const { return history_; }
    std::size_t pairCount() const { return pairCount_; }
    bool initialized() const { return initialized_; }

    static std::string formatId(std::uint32_t id);

private:
    std::uint32_t maxExistingId() const;
    std::uint32_t findNextId() const;
    std::size_t countStoredPairs() const;
    bool ensureMetadataFile(std::string& error);
    bool loadHistory(std::string& error);

    std::filesystem::path root_;
    std::filesystem::path leftDirectory_;
    std::filesystem::path rightDirectory_;
    std::filesystem::path metadataFile_;

    std::vector<CaptureRecord> history_;
    std::size_t pairCount_ = 0;
    bool initialized_ = false;
};
