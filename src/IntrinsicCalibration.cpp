#include "IntrinsicCalibration.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>
#include <limits>
#include <sstream>
#include <utility>

#include <opencv2/calib3d.hpp>
#include <opencv2/imgproc.hpp>

namespace {

constexpr double kPi = 3.14159265358979323846;

std::string utcNow()
{
    const std::time_t rawTime = std::time(nullptr);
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

bool finiteCorners(const std::vector<cv::Point2f>& corners)
{
    return std::all_of(corners.begin(), corners.end(), [](const cv::Point2f& point) {
        return std::isfinite(point.x) && std::isfinite(point.y);
    });
}

double vectorAngleDegrees(const cv::Vec3d& a, const cv::Vec3d& b)
{
    const double dot = std::clamp(a.dot(b), -1.0, 1.0);
    return std::acos(dot) * 180.0 / kPi;
}

CalibrationQualityReport analyzeQuality(
    const std::vector<std::vector<cv::Point2f>>& cornersPerView,
    const std::vector<cv::Mat>& rotationVectors,
    const std::vector<cv::Mat>& translationVectors,
    int imageWidth,
    int imageHeight)
{
    CalibrationQualityReport report;
    if (imageWidth <= 0 || imageHeight <= 0) {
        return report;
    }

    std::vector<cv::Point2f> allCorners;
    for (const std::vector<cv::Point2f>& viewCorners : cornersPerView) {
        allCorners.insert(allCorners.end(), viewCorners.begin(), viewCorners.end());
    }

    if (allCorners.size() >= 3) {
        std::vector<cv::Point2f> hull;
        cv::convexHull(allCorners, hull);
        const double area = std::abs(cv::contourArea(hull));
        report.coverageFraction = std::clamp(
            area / (static_cast<double>(imageWidth) * static_cast<double>(imageHeight)),
            0.0,
            1.0);
    }

    bool cells[3][3] = {};
    for (const cv::Point2f& point : allCorners) {
        const int column = std::clamp(
            static_cast<int>(point.x * 3.0f / static_cast<float>(imageWidth)), 0, 2);
        const int row = std::clamp(
            static_cast<int>(point.y * 3.0f / static_cast<float>(imageHeight)), 0, 2);
        cells[row][column] = true;
    }
    for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < 3; ++column) {
            if (cells[row][column]) {
                ++report.gridCellsCovered;
            }
        }
    }
    report.coverageSufficient =
        report.coverageFraction >= IntrinsicCalibration::kMinimumCoverageFraction &&
        report.gridCellsCovered >= IntrinsicCalibration::kMinimumGridCellsCovered;
    if (!report.coverageSufficient) {
        report.warnings.push_back(
            "Poor image coverage: spread the checkerboard over more of the image area and corners.");
    }

    std::vector<cv::Vec3d> normals;
    normals.reserve(rotationVectors.size());
    for (const cv::Mat& rotationVector : rotationVectors) {
        try {
            cv::Mat rotation;
            cv::Rodrigues(rotationVector, rotation);
            cv::Vec3d normal(
                rotation.at<double>(0, 2),
                rotation.at<double>(1, 2),
                rotation.at<double>(2, 2));
            const double length = cv::norm(normal);
            if (length > 0.0) {
                normal /= length;
            }
            normals.push_back(normal);
        } catch (const cv::Exception&) {
            normals.emplace_back(0.0, 0.0, 1.0);
        }
    }

    double maxAngle = 0.0;
    for (std::size_t i = 0; i < normals.size(); ++i) {
        for (std::size_t j = i + 1; j < normals.size(); ++j) {
            maxAngle = std::max(maxAngle, vectorAngleDegrees(normals[i], normals[j]));
        }
    }

    std::vector<cv::Vec3d> distinctNormals;
    for (const cv::Vec3d& normal : normals) {
        const bool isNew = std::all_of(
            distinctNormals.begin(),
            distinctNormals.end(),
            [&normal](const cv::Vec3d& existing) {
                return vectorAngleDegrees(existing, normal) > 10.0;
            });
        if (isNew) {
            distinctNormals.push_back(normal);
        }
    }

    report.maxNormalAngleDeg = maxAngle;
    report.distinctOrientationCount = static_cast<int>(distinctNormals.size());
    report.poseDiversitySufficient =
        report.distinctOrientationCount >= 3 && report.maxNormalAngleDeg >= 15.0;

    if (!translationVectors.empty()) {
        cv::Vec3d minimum(std::numeric_limits<double>::max(), std::numeric_limits<double>::max(), std::numeric_limits<double>::max());
        cv::Vec3d maximum(std::numeric_limits<double>::lowest(), std::numeric_limits<double>::lowest(), std::numeric_limits<double>::lowest());
        double depthSum = 0.0;
        for (const cv::Mat& translationVector : translationVectors) {
            if (translationVector.total() < 3) {
                continue;
            }
            const cv::Vec3d t(
                translationVector.at<double>(0),
                translationVector.at<double>(1),
                translationVector.at<double>(2));
            minimum[0] = std::min(minimum[0], t[0]);
            minimum[1] = std::min(minimum[1], t[1]);
            minimum[2] = std::min(minimum[2], t[2]);
            maximum[0] = std::max(maximum[0], t[0]);
            maximum[1] = std::max(maximum[1], t[1]);
            maximum[2] = std::max(maximum[2], t[2]);
            depthSum += std::abs(t[2]);
        }
        const cv::Vec3d range = maximum - minimum;
        const double maxRange = std::max({ range[0], range[1], range[2] });
        const double meanDepth = depthSum / static_cast<double>(translationVectors.size());
        report.translationSpreadRatio = maxRange / std::max(meanDepth, 1e-6);
    }

    if (!report.poseDiversitySufficient) {
        report.warnings.push_back(
            "Insufficient pose diversity: include more tilted board orientations (at least three distinct orientations).");
    }
    if (report.translationSpreadRatio < 0.05) {
        report.warnings.push_back(
            "Limited translation variation: vary the board position and distance across the dataset.");
    }

    return report;
}

} // namespace

std::vector<cv::Point3f> IntrinsicCalibration::objectPoints(const PatternConfig& config)
{
    std::vector<cv::Point3f> points;
    if (!config.valid()) {
        return points;
    }
    points.reserve(static_cast<std::size_t>(config.columns * config.rows));
    for (int row = 0; row < config.rows; ++row) {
        for (int column = 0; column < config.columns; ++column) {
            points.emplace_back(
                static_cast<float>(column * config.squareSizeMm),
                static_cast<float>(row * config.squareSizeMm),
                0.0f);
        }
    }
    return points;
}

double IntrinsicCalibration::computeViewRms(
    const std::vector<cv::Point3f>& objectPoints,
    const std::vector<cv::Point2f>& detectedCorners,
    const cv::Mat& rotationVector,
    const cv::Mat& translationVector,
    const cv::Mat& cameraMatrix,
    const cv::Mat& distortionCoefficients,
    std::vector<cv::Point2f>* projectedCorners)
{
    if (objectPoints.empty() ||
        detectedCorners.size() != objectPoints.size() ||
        rotationVector.empty() ||
        translationVector.empty() ||
        cameraMatrix.empty() ||
        distortionCoefficients.empty()) {
        return -1.0;
    }

    std::vector<cv::Point2f> projected;
    try {
        cv::projectPoints(
            objectPoints,
            rotationVector,
            translationVector,
            cameraMatrix,
            distortionCoefficients,
            projected);
    } catch (const cv::Exception&) {
        return -1.0;
    }
    if (projected.size() != detectedCorners.size()) {
        return -1.0;
    }

    double sumSquared = 0.0;
    for (std::size_t i = 0; i < projected.size(); ++i) {
        const double dx = static_cast<double>(projected[i].x) - static_cast<double>(detectedCorners[i].x);
        const double dy = static_cast<double>(projected[i].y) - static_cast<double>(detectedCorners[i].y);
        sumSquared += dx * dx + dy * dy;
    }

    if (projectedCorners != nullptr) {
        *projectedCorners = projected;
    }
    return std::sqrt(sumSquared / static_cast<double>(projected.size()));
}

IntrinsicCalibrationResult IntrinsicCalibration::calibrateIntrinsics(
    const std::vector<CalibrationSample>& samples,
    bool leftCamera,
    const PatternConfig& pattern)
{
    IntrinsicCalibrationResult result;
    result.pattern = pattern;
    if (!pattern.valid()) {
        result.error = "Invalid calibration pattern configuration.";
        return result;
    }

    const std::vector<cv::Point3f> board = objectPoints(pattern);
    const std::size_t expectedCorners = static_cast<std::size_t>(pattern.cornerCount());

    struct UsedView {
        const CalibrationSample* sample = nullptr;
        std::vector<cv::Point2f> corners;
        int width = 0;
        int height = 0;
    };

    std::vector<UsedView> views;
    const char* sideName = leftCamera ? "left" : "right";
    bool haveResolution = false;
    int expectedWidth = 0;
    int expectedHeight = 0;
    int firstResolutionSampleId = 0;

    for (const CalibrationSample& sample : samples) {
        if (!sample.valid || sample.excluded) {
            if (sample.id != 0) {
                result.excludedSampleIds.push_back(sample.id);
            }
            continue;
        }

        const std::vector<cv::Point2f>& corners =
            leftCamera ? sample.leftCorners : sample.rightCorners;
        const int width = leftCamera ? sample.leftWidth : sample.rightWidth;
        const int height = leftCamera ? sample.leftHeight : sample.rightHeight;

        if (corners.size() != expectedCorners) {
            std::ostringstream message;
            message << "Sample " << CalibrationStorage::formatId(sample.id) << " has "
                    << corners.size() << " " << sideName << " corners; expected "
                    << expectedCorners << '.';
            result.error = message.str();
            return result;
        }
        if (width <= 0 || height <= 0) {
            result.error = "Sample " + CalibrationStorage::formatId(sample.id) +
                " has invalid image dimensions.";
            return result;
        }
        if (!finiteCorners(corners)) {
            result.error = "Sample " + CalibrationStorage::formatId(sample.id) +
                " contains non-finite corner coordinates.";
            return result;
        }

        if (!haveResolution) {
            haveResolution = true;
            expectedWidth = width;
            expectedHeight = height;
            firstResolutionSampleId = static_cast<int>(sample.id);
        } else if (width != expectedWidth || height != expectedHeight) {
            std::ostringstream message;
            message << "Dataset mixes image resolutions for the " << sideName
                    << " camera: sample " << CalibrationStorage::formatId(sample.id)
                    << " is " << width << " x " << height << ", while sample "
                    << CalibrationStorage::formatId(static_cast<std::uint32_t>(firstResolutionSampleId))
                    << " is " << expectedWidth << " x " << expectedHeight
                    << ". Use a single camera configuration per calibration dataset.";
            result.error = message.str();
            return result;
        }

        views.push_back(UsedView{ &sample, corners, width, height });
    }

    std::sort(views.begin(), views.end(), [](const UsedView& a, const UsedView& b) {
        return a.sample->id < b.sample->id;
    });
    std::sort(result.excludedSampleIds.begin(), result.excludedSampleIds.end());
    result.excludedSampleIds.erase(
        std::unique(result.excludedSampleIds.begin(), result.excludedSampleIds.end()),
        result.excludedSampleIds.end());

    if (static_cast<int>(views.size()) < kMinimumCalibrationViews) {
        std::ostringstream message;
        message << "At least " << kMinimumCalibrationViews
                << " included samples with complete checkerboard detections are required for intrinsic calibration; "
                << views.size() << " available.";
        result.error = message.str();
        return result;
    }

    result.imageWidth = expectedWidth;
    result.imageHeight = expectedHeight;
    result.includedSampleIds.reserve(views.size());
    std::vector<std::vector<cv::Point3f>> objectPointsPerView(views.size(), board);
    std::vector<std::vector<cv::Point2f>> imagePoints;
    imagePoints.reserve(views.size());
    for (const UsedView& view : views) {
        result.includedSampleIds.push_back(view.sample->id);
        imagePoints.push_back(view.corners);
    }

    cv::Mat cameraMatrix = cv::Mat::eye(3, 3, CV_64F);
    cv::Mat distortionCoefficients = cv::Mat::zeros(1, 5, CV_64F);
    std::vector<cv::Mat> rotationVectors;
    std::vector<cv::Mat> translationVectors;
    double rms = 0.0;

    try {
        const cv::TermCriteria criteria(
            cv::TermCriteria::COUNT | cv::TermCriteria::EPS,
            100,
            1e-6);
        rms = cv::calibrateCamera(
            objectPointsPerView,
            imagePoints,
            cv::Size(expectedWidth, expectedHeight),
            cameraMatrix,
            distortionCoefficients,
            rotationVectors,
            translationVectors,
            0,
            criteria);
    } catch (const cv::Exception& exception) {
        result.error = std::string("OpenCV calibrateCamera failed: ") + exception.what();
        return result;
    }

    if (rotationVectors.size() != views.size() || translationVectors.size() != views.size()) {
        result.error = "OpenCV returned an unexpected number of calibration poses.";
        return result;
    }
    if (cameraMatrix.rows != 3 || cameraMatrix.cols != 3 ||
        distortionCoefficients.empty() || distortionCoefficients.total() < 4 ||
        !cv::checkRange(cameraMatrix) || !cv::checkRange(distortionCoefficients) ||
        cameraMatrix.at<double>(0, 0) <= 0.0 || cameraMatrix.at<double>(1, 1) <= 0.0 ||
        !std::isfinite(rms)) {
        result.error = "Calibration produced invalid or non-finite intrinsic parameters.";
        return result;
    }

    cameraMatrix.convertTo(cameraMatrix, CV_64F);
    distortionCoefficients.convertTo(distortionCoefficients, CV_64F);
    distortionCoefficients = distortionCoefficients.reshape(1, 1).clone();

    result.cameraMatrix = cameraMatrix.clone();
    result.distortionCoefficients = distortionCoefficients;
    result.rotationVectors = rotationVectors;
    result.translationVectors = translationVectors;
    result.rms = rms;

    std::vector<std::vector<cv::Point2f>> cornersPerView;
    cornersPerView.reserve(views.size());
    double sumError = 0.0;
    double maxError = 0.0;
    for (std::size_t i = 0; i < views.size(); ++i) {
        ImageReprojectionError viewError;
        viewError.sampleId = views[i].sample->id;
        viewError.rmsPx = computeViewRms(
            board,
            views[i].corners,
            rotationVectors[i],
            translationVectors[i],
            result.cameraMatrix,
            result.distortionCoefficients,
            &viewError.reprojectedCorners);
        if (viewError.rmsPx < 0.0 || !std::isfinite(viewError.rmsPx)) {
            result.error = "Could not compute reprojection error for sample " +
                CalibrationStorage::formatId(viewError.sampleId) + '.';
            return result;
        }
        sumError += viewError.rmsPx;
        maxError = std::max(maxError, viewError.rmsPx);
        result.perViewErrors.push_back(std::move(viewError));
        cornersPerView.push_back(views[i].corners);
    }

    result.meanError = sumError / static_cast<double>(result.perViewErrors.size());
    result.maxError = maxError;
    const double problematicThreshold = std::max(
        kProblematicViewRmsPx,
        result.meanError * kProblematicRelativeFactor);
    for (ImageReprojectionError& viewError : result.perViewErrors) {
        viewError.problematic = viewError.rmsPx > problematicThreshold;
    }

    result.quality = analyzeQuality(
        cornersPerView,
        rotationVectors,
        translationVectors,
        expectedWidth,
        expectedHeight);

    if (static_cast<int>(views.size()) < kRecommendedMinimumViews) {
        std::ostringstream warning;
        warning << "Fewer than " << kRecommendedMinimumViews
                << " samples were included; approximately 25-30 diverse views are recommended for initial intrinsic calibration.";
        result.quality.warnings.push_back(warning.str());
    }
    if (result.meanError > kWarningMeanErrorPx) {
        std::ostringstream warning;
        warning << "Mean per-view reprojection error is above the diagnostic guidance of "
                << kWarningMeanErrorPx << " px.";
        result.quality.warnings.push_back(warning.str());
    }
    if (result.maxError > kWarningMaxErrorPx) {
        std::ostringstream warning;
        warning << "Maximum per-view reprojection error is above the diagnostic guidance of "
                << kWarningMaxErrorPx << " px; review the flagged samples.";
        result.quality.warnings.push_back(warning.str());
    }

    const double fx = cameraMatrix.at<double>(0, 0);
    const double fy = cameraMatrix.at<double>(1, 1);
    const double cx = cameraMatrix.at<double>(0, 2);
    const double cy = cameraMatrix.at<double>(1, 2);
    const double maxDimension = static_cast<double>(std::max(expectedWidth, expectedHeight));
    bool plausible = true;
    if (fx < 0.05 * maxDimension || fy < 0.05 * maxDimension ||
        fx > 20.0 * maxDimension || fy > 20.0 * maxDimension) {
        plausible = false;
        result.quality.warnings.push_back(
            "Implausible focal lengths: fx/fy are far outside the expected range for this image size.");
    }
    if (cx < -0.25 * expectedWidth || cx > 1.25 * expectedWidth ||
        cy < -0.25 * expectedHeight || cy > 1.25 * expectedHeight) {
        plausible = false;
        result.quality.warnings.push_back(
            "Implausible principal point: cx/cy lie far outside the image.");
    }
    double maxDistortion = 0.0;
    // Linear indexing works for both 1xN and Nx1 coefficient vectors.
    const int coefficientCount = static_cast<int>(distortionCoefficients.total());
    for (int i = 0; i < coefficientCount; ++i) {
        maxDistortion = std::max(maxDistortion, std::abs(distortionCoefficients.at<double>(i)));
    }
    if (maxDistortion > 10.0) {
        plausible = false;
        result.quality.warnings.push_back(
            "Implausibly large distortion coefficients; inspect the dataset and calibration result.");
    }
    result.quality.plausible = plausible;

    result.success = true;
    return result;
}

ValidationReport IntrinsicCalibration::validateCamera(
    const CameraProfile& profile,
    const std::vector<CalibrationSample>& samples,
    bool leftCamera,
    const std::string& validationSourceLabel)
{
    ValidationReport report;
    report.profileId = profile.id;
    report.sourceLabel = validationSourceLabel;
    report.imageWidth = profile.imageWidth;
    report.imageHeight = profile.imageHeight;
    report.pattern = profile.pattern;

    if (!profile.intrinsicsValid()) {
        report.error =
            "Selected profile is not usable for validation (invalidated, failed validation, or invalid intrinsics).";
        return report;
    }
    if (!profile.pattern.valid()) {
        report.error = "Selected profile has an invalid pattern configuration.";
        return report;
    }

    const std::vector<cv::Point3f> board = objectPoints(profile.pattern);
    const std::size_t expectedCorners = static_cast<std::size_t>(profile.pattern.cornerCount());
    const char* sideName = leftCamera ? "left" : "right";

    struct UsedValidationView {
        const CalibrationSample* sample = nullptr;
        std::vector<cv::Point2f> corners;
    };
    std::vector<UsedValidationView> usedViews;

    for (const CalibrationSample& sample : samples) {
        if (!sample.valid || sample.excluded) {
            continue;
        }
        const std::vector<cv::Point2f>& corners =
            leftCamera ? sample.leftCorners : sample.rightCorners;
        const int width = leftCamera ? sample.leftWidth : sample.rightWidth;
        const int height = leftCamera ? sample.leftHeight : sample.rightHeight;

        if (corners.size() != expectedCorners) {
            std::ostringstream message;
            message << "Validation sample " << CalibrationStorage::formatId(sample.id) << " has "
                    << corners.size() << " " << sideName << " corners; the profile pattern expects "
                    << expectedCorners << '.';
            report.error = message.str();
            return report;
        }
        if (width != profile.imageWidth || height != profile.imageHeight) {
            std::ostringstream message;
            message << "Validation sample " << CalibrationStorage::formatId(sample.id)
                    << " resolution (" << width << " x " << height
                    << ") does not match profile resolution (" << profile.imageWidth << " x "
                    << profile.imageHeight << ").";
            report.error = message.str();
            return report;
        }
        if (!finiteCorners(corners)) {
            report.error = "Validation sample " + CalibrationStorage::formatId(sample.id) +
                " contains non-finite corner coordinates.";
            return report;
        }
        usedViews.push_back(UsedValidationView{ &sample, corners });
    }

    std::sort(usedViews.begin(), usedViews.end(), [](const UsedValidationView& a, const UsedValidationView& b) {
        return a.sample->id < b.sample->id;
    });

    if (usedViews.empty()) {
        report.error = "No valid, included validation samples are available.";
        return report;
    }

    double sumError = 0.0;
    double maxError = 0.0;
    double sumSquares = 0.0;

    for (const UsedValidationView& used : usedViews) {
        cv::Mat rotationVector;
        cv::Mat translationVector;
        try {
            if (!cv::solvePnP(
                    board,
                    used.corners,
                    profile.cameraMatrix,
                    profile.distortionCoefficients,
                    rotationVector,
                    translationVector,
                    false,
                    cv::SOLVEPNP_ITERATIVE)) {
                report.error = "Pose estimation failed for validation sample " +
                    CalibrationStorage::formatId(used.sample->id) + '.';
                return report;
            }
        } catch (const cv::Exception& exception) {
            report.error = "Pose estimation failed for validation sample " +
                CalibrationStorage::formatId(used.sample->id) + ": " + exception.what();
            return report;
        }

        ValidationViewError view;
        view.sampleId = used.sample->id;
        view.rotationVector = rotationVector;
        view.translationVector = translationVector;
        view.rmsPx = computeViewRms(
            board,
            used.corners,
            rotationVector,
            translationVector,
            profile.cameraMatrix,
            profile.distortionCoefficients,
            &view.reprojectedCorners);
        if (view.rmsPx < 0.0 || !std::isfinite(view.rmsPx)) {
            report.error = "Could not compute validation reprojection error for sample " +
                CalibrationStorage::formatId(view.sampleId) + '.';
            return report;
        }

        sumError += view.rmsPx;
        maxError = std::max(maxError, view.rmsPx);
        sumSquares += view.rmsPx * view.rmsPx;
        report.views.push_back(std::move(view));
    }

    const double viewCount = static_cast<double>(report.views.size());
    report.meanError = sumError / viewCount;
    report.maxError = maxError;
    report.overallRms = std::sqrt(sumSquares / viewCount);
    const double problematicThreshold = std::max(
        kProblematicViewRmsPx,
        report.meanError * kProblematicRelativeFactor);
    bool anyProblematic = false;
    for (ValidationViewError& view : report.views) {
        view.problematic = view.rmsPx > problematicThreshold;
        anyProblematic = anyProblematic || view.problematic;
    }

    report.passed =
        report.overallRms <= kValidationPassOverallRmsPx &&
        report.maxError <= kValidationPassMaxViewRmsPx;

    if (!report.passed) {
        report.warnings.push_back(
            "Validation error is above the diagnostic guidance (overall RMS <= 1.5 px, max view <= 2.5 px). "
            "Inspect focus, optical configuration and image resolution before reusing these intrinsics.");
    }
    if (anyProblematic) {
        report.warnings.push_back(
            "At least one validation view has a high reprojection error; check focus, motion blur or corner detection.");
    }
    if (report.views.size() < static_cast<std::size_t>(kRecommendedValidationViews)) {
        report.warnings.push_back(
            "Fewer than 2 independent validation pairs; 2-3 are recommended.");
    }

    report.success = true;
    return report;
}

CameraProfile IntrinsicCalibration::createProfile(
    const IntrinsicCalibrationResult& result,
    const ProfileCreationInput& input)
{
    CameraProfile profile;
    profile.label = input.label;
    profile.hardware = input.hardware;
    profile.imageWidth = result.imageWidth;
    profile.imageHeight = result.imageHeight;

    profile.capture = input.capture;
    // The calibration resolution is authoritative; keep the rest of the
    // capture configuration when it was recorded with the dataset.
    profile.capture.width = result.imageWidth;
    profile.capture.height = result.imageHeight;
    if (profile.capture.backend.empty()) {
        profile.capture.backend = input.hardware.backend;
    }

    profile.opticalConfiguration = input.opticalConfiguration;
    profile.focusSetting = input.focusSetting;
    profile.cameraMatrix = result.cameraMatrix.clone();
    profile.distortionCoefficients = result.distortionCoefficients.clone();
    profile.calibrationModel = "pinhole_radial_tangential_5";
    profile.calibrationFlags = 0;
    profile.sourceSessionName = input.sourceSessionName;
    profile.sourceSessionDirectory = input.sourceSessionDirectory;
    profile.pattern = result.pattern;
    profile.rmsError = result.rms;
    profile.meanError = result.meanError;
    profile.maxError = result.maxError;
    profile.includedSampleIds = result.includedSampleIds;
    profile.excludedSampleIds = result.excludedSampleIds;
    profile.calibrationDateUtc = input.calibrationDateUtc.empty() ? utcNow() : input.calibrationDateUtc;
    profile.validationStatus = ProfileValidationStatus::Unvalidated;
    return profile;
}

cv::Mat IntrinsicCalibration::undistortImage(const cv::Mat& image, const CameraProfile& profile)
{
    if (image.empty() || !profile.intrinsicsValid()) {
        return {};
    }
    try {
        cv::Mat undistorted;
        cv::undistort(image, undistorted, profile.cameraMatrix, profile.distortionCoefficients);
        return undistorted;
    } catch (const cv::Exception&) {
        return {};
    }
}
