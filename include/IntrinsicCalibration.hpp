#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <opencv2/core.hpp>

#include "CalibrationStorage.hpp"
#include "CameraProfiles.hpp"

struct ImageReprojectionError {
    std::uint32_t sampleId = 0;
    double rmsPx = 0.0;
    bool problematic = false;
    std::vector<cv::Point2f> reprojectedCorners;
};

struct CalibrationQualityReport {
    bool coverageSufficient = false;
    double coverageFraction = 0.0;
    int gridCellsCovered = 0;
    bool poseDiversitySufficient = false;
    double maxNormalAngleDeg = 0.0;
    int distinctOrientationCount = 0;
    double translationSpreadRatio = 0.0;
    bool plausible = true;
    std::vector<std::string> warnings;
};

struct IntrinsicCalibrationResult {
    bool success = false;
    std::string error;
    int imageWidth = 0;
    int imageHeight = 0;
    PatternConfig pattern;
    cv::Mat cameraMatrix;             // 3x3 CV_64F
    cv::Mat distortionCoefficients;   // 1x5 CV_64F: k1, k2, p1, p2, k3
    std::vector<cv::Mat> rotationVectors;
    std::vector<cv::Mat> translationVectors;
    std::vector<std::uint32_t> includedSampleIds;
    std::vector<std::uint32_t> excludedSampleIds;
    std::vector<ImageReprojectionError> perViewErrors;
    double rms = 0.0;                 // Overall RMS returned by calibrateCamera.
    double meanError = 0.0;           // Mean of per-view RMS errors.
    double maxError = 0.0;            // Maximum per-view RMS error.
    CalibrationQualityReport quality;
};

struct ValidationViewError {
    std::uint32_t sampleId = 0;
    cv::Mat rotationVector;
    cv::Mat translationVector;
    double rmsPx = 0.0;
    bool problematic = false;
    std::vector<cv::Point2f> reprojectedCorners;
};

struct ValidationReport {
    bool success = false;
    bool passed = false;
    std::string error;
    std::string profileId;
    std::string sourceLabel;
    int imageWidth = 0;
    int imageHeight = 0;
    PatternConfig pattern;
    std::vector<ValidationViewError> views;
    double overallRms = 0.0;
    double meanError = 0.0;
    double maxError = 0.0;
    std::vector<std::string> warnings;
};

struct ProfileCreationInput {
    std::string label;
    CameraIdentity hardware;
    CaptureConfiguration capture;
    std::string opticalConfiguration;
    std::string focusSetting;
    std::string sourceSessionName;
    std::string sourceSessionDirectory;
    std::string calibrationDateUtc;
};

// Offline intrinsic calibration and independent validation. The solver uses
// OpenCV's standard pinhole model with five distortion coefficients. Numerical
// thresholds are diagnostic guidance, not guarantees of calibration accuracy.
class IntrinsicCalibration {
public:
    static constexpr int kMinimumCalibrationViews = 3;
    static constexpr int kRecommendedMinimumViews = 25;
    static constexpr int kRecommendedValidationViews = 2;
    static constexpr int kRecommendedValidationViewsUpper = 3;
    static constexpr double kProblematicViewRmsPx = 2.0;
    static constexpr double kProblematicRelativeFactor = 2.5;
    static constexpr double kWarningMeanErrorPx = 1.0;
    static constexpr double kWarningMaxErrorPx = 2.0;
    static constexpr double kValidationPassOverallRmsPx = 1.5;
    static constexpr double kValidationPassMaxViewRmsPx = 2.5;
    static constexpr double kMinimumCoverageFraction = 0.15;
    static constexpr int kMinimumGridCellsCovered = 4;

    static std::vector<cv::Point3f> objectPoints(const PatternConfig& config);

    static IntrinsicCalibrationResult calibrateIntrinsics(
        const std::vector<CalibrationSample>& samples,
        bool leftCamera,
        const PatternConfig& pattern);

    static ValidationReport validateCamera(
        const CameraProfile& profile,
        const std::vector<CalibrationSample>& samples,
        bool leftCamera,
        const std::string& validationSourceLabel);

    static double computeViewRms(
        const std::vector<cv::Point3f>& objectPoints,
        const std::vector<cv::Point2f>& detectedCorners,
        const cv::Mat& rotationVector,
        const cv::Mat& translationVector,
        const cv::Mat& cameraMatrix,
        const cv::Mat& distortionCoefficients,
        std::vector<cv::Point2f>* projectedCorners = nullptr);

    static CameraProfile createProfile(
        const IntrinsicCalibrationResult& result,
        const ProfileCreationInput& input);

    static cv::Mat undistortImage(const cv::Mat& image, const CameraProfile& profile);
};
