#pragma once

#include <string>
#include <vector>

#include <opencv2/core.hpp>

struct PatternConfig {
    int columns = 9;          // Inner corners along a row.
    int rows = 6;             // Inner corners along a column.
    double squareSizeMm = 25.0;

    bool valid() const;
    int cornerCount() const { return columns * rows; }
    bool operator==(const PatternConfig& other) const;
    bool operator!=(const PatternConfig& other) const { return !(*this == other); }
};

enum class DetectionStatus {
    NotDetected,
    Detected,
    InvalidConfig
};

struct DetectionResult {
    DetectionStatus status = DetectionStatus::NotDetected;
    std::vector<cv::Point2f> corners;
    int expectedCorners = 0;
    std::string error;

    bool complete() const
    {
        return status == DetectionStatus::Detected &&
            expectedCorners > 0 &&
            static_cast<int>(corners.size()) == expectedCorners;
    }
};

struct StereoDetection {
    DetectionResult left;
    DetectionResult right;

    bool complete() const { return left.complete() && right.complete(); }
};

// Detects a planar checkerboard in a single image, refines every corner to
// subpixel accuracy and normalizes the grid ordering so both stereo views use
// the same physical corner indices. It performs no I/O and no UI work.
class CalibrationDetector {
public:
    static DetectionResult detect(const cv::Mat& image, const PatternConfig& config);
    static StereoDetection detectPair(
        const cv::Mat& leftImage,
        const cv::Mat& rightImage,
        const PatternConfig& config);

    // Exposed for offline tests and for validating restored datasets.
    static void normalizeCornerOrder(
        std::vector<cv::Point2f>& corners,
        const PatternConfig& config);
};
