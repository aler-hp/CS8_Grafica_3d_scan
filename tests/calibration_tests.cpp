#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include <opencv2/calib3d.hpp>
#include <opencv2/core.hpp>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>

#include "CalibrationDetector.hpp"
#include "CalibrationStorage.hpp"
#include "CameraProfiles.hpp"
#include "CaptureStorage.hpp"
#include "IntrinsicCalibration.hpp"

namespace {

int gFailures = 0;

void check(bool condition, const std::string& message)
{
    if (condition) {
        std::cout << "[PASS] " << message << '\n';
    } else {
        ++gFailures;
        std::cout << "[FAIL] " << message << '\n';
    }
}

cv::Mat makeCheckerboard(int columns, int rows, int squareSize, double angleDegrees = 0.0)
{
    const int squaresX = columns + 1;
    const int squaresY = rows + 1;
    const int margin = 70;
    const int width = squaresX * squareSize + margin * 2 + 120;
    const int height = squaresY * squareSize + margin * 2 + 80;

    cv::Mat image(height, width, CV_8UC3, cv::Scalar(245, 245, 245));
    const int originX = margin + 40;
    const int originY = margin + 20;

    for (int row = 0; row < squaresY; ++row) {
        for (int column = 0; column < squaresX; ++column) {
            if (((row + column) % 2) == 0) {
                cv::rectangle(
                    image,
                    cv::Point(originX + column * squareSize, originY + row * squareSize),
                    cv::Point(originX + (column + 1) * squareSize, originY + (row + 1) * squareSize),
                    cv::Scalar(15, 15, 15),
                    cv::FILLED);
            }
        }
    }

    if (angleDegrees != 0.0) {
        const cv::Point2f center(width * 0.5f, height * 0.5f);
        const cv::Mat rotation = cv::getRotationMatrix2D(center, angleDegrees, 1.0);
        cv::Mat rotated;
        cv::warpAffine(image, rotated, rotation, image.size(), cv::INTER_LINEAR, cv::BORDER_CONSTANT, cv::Scalar(245, 245, 245));
        image = rotated;
    }

    cv::Mat blurred;
    cv::GaussianBlur(image, blurred, cv::Size(3, 3), 0.7);
    return blurred;
}

cv::Mat perspectiveView(const cv::Mat& source)
{
    const float width = static_cast<float>(source.cols);
    const float height = static_cast<float>(source.rows);
    std::vector<cv::Point2f> sourceCorners = {
        cv::Point2f(0.0f, 0.0f),
        cv::Point2f(width - 1.0f, 0.0f),
        cv::Point2f(width - 1.0f, height - 1.0f),
        cv::Point2f(0.0f, height - 1.0f)
    };
    std::vector<cv::Point2f> destinationCorners = {
        cv::Point2f(18.0f, 12.0f),
        cv::Point2f(width + 2.0f, 4.0f),
        cv::Point2f(width - 8.0f, height + 6.0f),
        cv::Point2f(4.0f, height - 10.0f)
    };
    const cv::Mat transform = cv::getPerspectiveTransform(sourceCorners, destinationCorners);
    cv::Mat result;
    cv::warpPerspective(
        source,
        result,
        transform,
        cv::Size(source.cols + 24, source.rows + 20),
        cv::INTER_LINEAR,
        cv::BORDER_CONSTANT,
        cv::Scalar(245, 245, 245));
    return result;
}

bool imagesEqualApproximately(const cv::Mat& a, const cv::Mat& b)
{
    if (a.size() != b.size() || a.type() != b.type()) {
        return false;
    }
    cv::Mat difference;
    cv::absdiff(a, b, difference);
    return cv::countNonZero(difference.reshape(1)) == 0;
}

struct SyntheticCameraModel {
    cv::Mat cameraMatrix;
    cv::Mat distortion;
};

SyntheticCameraModel makeSyntheticCamera(
    double fx,
    double fy,
    double cx,
    double cy,
    double k1,
    double k2,
    double p1,
    double p2,
    double k3)
{
    SyntheticCameraModel model;
    model.cameraMatrix = cv::Mat::zeros(3, 3, CV_64F);
    model.cameraMatrix.at<double>(0, 0) = fx;
    model.cameraMatrix.at<double>(0, 2) = cx;
    model.cameraMatrix.at<double>(1, 1) = fy;
    model.cameraMatrix.at<double>(1, 2) = cy;
    model.cameraMatrix.at<double>(2, 2) = 1.0;
    model.distortion = cv::Mat::zeros(1, 5, CV_64F);
    model.distortion.at<double>(0, 0) = k1;
    model.distortion.at<double>(0, 1) = k2;
    model.distortion.at<double>(0, 2) = p1;
    model.distortion.at<double>(0, 3) = p2;
    model.distortion.at<double>(0, 4) = k3;
    return model;
}

struct SyntheticPose {
    double x = 0.0;
    double y = 0.0;
    double z = 650.0;
    double rxDeg = 0.0;
    double ryDeg = 0.0;
    double rzDeg = 0.0;
};

bool projectSyntheticPose(
    const SyntheticCameraModel& camera,
    const PatternConfig& pattern,
    const SyntheticPose& pose,
    int width,
    int height,
    std::vector<cv::Point2f>& corners)
{
    const double degrees = 3.14159265358979323846 / 180.0;
    cv::Mat rx;
    cv::Mat ry;
    cv::Mat rz;
    cv::Rodrigues(cv::Vec3d(pose.rxDeg * degrees, 0.0, 0.0), rx);
    cv::Rodrigues(cv::Vec3d(0.0, pose.ryDeg * degrees, 0.0), ry);
    cv::Rodrigues(cv::Vec3d(0.0, 0.0, pose.rzDeg * degrees), rz);
    const cv::Mat rotation = rz * ry * rx;
    cv::Mat rotationVector;
    cv::Rodrigues(rotation, rotationVector);

    const double halfWidth = (pattern.columns - 1) * pattern.squareSizeMm * 0.5;
    const double halfHeight = (pattern.rows - 1) * pattern.squareSizeMm * 0.5;
    cv::Mat center = cv::Mat::zeros(3, 1, CV_64F);
    center.at<double>(0) = halfWidth;
    center.at<double>(1) = halfHeight;
    cv::Mat target = cv::Mat::zeros(3, 1, CV_64F);
    target.at<double>(0) = pose.x;
    target.at<double>(1) = pose.y;
    target.at<double>(2) = pose.z;
    const cv::Mat translation = target - rotation * center;

    const std::vector<cv::Point3f> board = IntrinsicCalibration::objectPoints(pattern);
    cv::projectPoints(
        board,
        rotationVector,
        translation,
        camera.cameraMatrix,
        camera.distortion,
        corners);
    for (const cv::Point2f& point : corners) {
        if (!std::isfinite(point.x) || !std::isfinite(point.y) ||
            point.x < 2.0f || point.y < 2.0f ||
            point.x > static_cast<float>(width - 3) ||
            point.y > static_cast<float>(height - 3)) {
            return false;
        }
    }
    return true;
}

std::vector<CalibrationSample> makeSyntheticSamples(
    const SyntheticCameraModel& leftCamera,
    const SyntheticCameraModel& rightCamera,
    const PatternConfig& pattern,
    int width,
    int height,
    const std::vector<SyntheticPose>& leftPoses,
    const std::vector<SyntheticPose>& rightPoses,
    std::uint32_t firstId)
{
    std::vector<CalibrationSample> samples;
    const std::size_t count = std::min(leftPoses.size(), rightPoses.size());
    for (std::size_t i = 0; i < count; ++i) {
        CalibrationSample sample;
        sample.id = firstId + static_cast<std::uint32_t>(i);
        sample.capturedAtUtc = "2026-01-01T00:00:00Z";
        sample.leftWidth = width;
        sample.leftHeight = height;
        sample.rightWidth = width;
        sample.rightHeight = height;
        const bool leftOk = projectSyntheticPose(leftCamera, pattern, leftPoses[i], width, height, sample.leftCorners);
        const bool rightOk = projectSyntheticPose(rightCamera, pattern, rightPoses[i], width, height, sample.rightCorners);
        sample.valid = leftOk && rightOk;
        samples.push_back(std::move(sample));
    }
    return samples;
}

std::vector<SyntheticPose> calibrationPoses()
{
    return {
        { -180.0, -120.0, 650.0, 20.0, 5.0, 0.0 },
        { 180.0, -120.0, 650.0, -20.0, 5.0, 10.0 },
        { -180.0, 120.0, 650.0, 20.0, -25.0, -10.0 },
        { 180.0, 120.0, 650.0, -20.0, -25.0, 0.0 },
        { -200.0, 0.0, 700.0, 0.0, 25.0, 15.0 },
        { 200.0, 0.0, 700.0, 0.0, -25.0, -15.0 },
        { 0.0, -140.0, 600.0, 25.0, 0.0, 0.0 },
        { 0.0, 140.0, 600.0, -25.0, 0.0, 0.0 },
        { -150.0, -80.0, 750.0, 15.0, 20.0, 20.0 },
        { 150.0, 80.0, 750.0, -15.0, -20.0, -20.0 },
        { -120.0, 100.0, 620.0, -25.0, 15.0, 5.0 },
        { 120.0, -100.0, 620.0, 25.0, -15.0, -5.0 }
    };
}

std::vector<SyntheticPose> validationPoses()
{
    return {
        { -60.0, -50.0, 680.0, 10.0, 10.0, 5.0 },
        { 70.0, 60.0, 700.0, -12.0, -8.0, -6.0 },
        { 0.0, 0.0, 720.0, 5.0, -15.0, 8.0 }
    };
}

bool matricesEqualExactly(const cv::Mat& a, const cv::Mat& b)
{
    if (a.size() != b.size() || a.type() != b.type()) {
        return false;
    }
    const cv::Mat different = (a != b);
    return cv::countNonZero(different.reshape(1)) == 0;
}

void writeLegacySessionYaml(
    const std::filesystem::path& directory,
    const PatternConfig& pattern,
    const CalibrationSample& sample)
{
    std::error_code error;
    std::filesystem::create_directories(directory / "left", error);
    std::filesystem::create_directories(directory / "right", error);
    cv::FileStorage storage(
        (directory / "calibration.yml").string(),
        cv::FileStorage::WRITE | cv::FileStorage::FORMAT_YAML);
    storage << "format_version" << 1;
    storage << "created_at_utc" << "2026-01-01T00:00:00Z";
    storage << "pattern" << "{";
    storage << "columns" << pattern.columns;
    storage << "rows" << pattern.rows;
    storage << "square_size_mm" << pattern.squareSizeMm;
    storage << "}";
    storage << "samples" << "[";
    storage << "{";
    storage << "id" << 1;
    storage << "captured_at_utc" << sample.capturedAtUtc;
    storage << "left_image" << sample.leftPath;
    storage << "right_image" << sample.rightPath;
    storage << "left_width" << sample.leftWidth;
    storage << "left_height" << sample.leftHeight;
    storage << "right_width" << sample.rightWidth;
    storage << "right_height" << sample.rightHeight;
    cv::Mat leftCorners(static_cast<int>(sample.leftCorners.size()), 1, CV_32FC2);
    if (!sample.leftCorners.empty()) {
        std::memcpy(leftCorners.data, sample.leftCorners.data(), sample.leftCorners.size() * sizeof(cv::Point2f));
    }
    cv::Mat rightCorners(static_cast<int>(sample.rightCorners.size()), 1, CV_32FC2);
    if (!sample.rightCorners.empty()) {
        std::memcpy(rightCorners.data, sample.rightCorners.data(), sample.rightCorners.size() * sizeof(cv::Point2f));
    }
    storage << "left_corners" << leftCorners;
    storage << "right_corners" << rightCorners;
    storage << "}";
    storage << "]";
}

cv::Mat makeProfileTestImage(const CameraProfile& profile)
{
    const int width = profile.imageWidth;
    const int height = profile.imageHeight;
    cv::Mat image(height, width, CV_8UC1, cv::Scalar(0));
    const std::vector<cv::Point3f> points = {
        { -250.0f, -180.0f, 500.0f }, { 0.0f, -180.0f, 500.0f }, { 250.0f, -180.0f, 500.0f },
        { -250.0f, 0.0f, 500.0f }, { 0.0f, 0.0f, 500.0f }, { 250.0f, 0.0f, 500.0f },
        { -250.0f, 180.0f, 500.0f }, { 0.0f, 180.0f, 500.0f }, { 250.0f, 180.0f, 500.0f }
    };
    const cv::Mat rvec = cv::Mat::zeros(3, 1, CV_64F);
    const cv::Mat tvec = cv::Mat::zeros(3, 1, CV_64F);
    std::vector<cv::Point2f> distorted;
    cv::projectPoints(points, rvec, tvec, profile.cameraMatrix, profile.distortionCoefficients, distorted);
    for (const cv::Point2f& point : distorted) {
        cv::circle(image, point, 4, cv::Scalar(255), cv::FILLED);
    }
    return image;
}

bool containsId(const std::vector<std::uint32_t>& ids, std::uint32_t id)
{
    return std::find(ids.begin(), ids.end(), id) != ids.end();
}

} // namespace

int main()
{
    const std::filesystem::path tempRoot =
        std::filesystem::temp_directory_path() / "stereo_scanner_calibration_tests";
    std::error_code cleanupError;
    std::filesystem::remove_all(tempRoot, cleanupError);
    std::filesystem::create_directories(tempRoot, cleanupError);

    PatternConfig pattern;
    bool patternOk = pattern.columns == 9 && pattern.rows == 6 &&
        std::abs(pattern.squareSizeMm - 22.4) < 1e-9 && pattern.valid();
    check(patternOk, "default pattern is 9 x 6 inner corners with 22.4 mm squares");

    const cv::Mat leftImage = makeCheckerboard(pattern.columns, pattern.rows, 80);
    const cv::Mat rightImage = perspectiveView(leftImage);

    check(cv::imwrite((tempRoot / "left.png").string(), leftImage), "write synthetic left PNG");
    check(cv::imwrite((tempRoot / "right.png").string(), rightImage), "write synthetic right PNG");

    // Offline detection from PNG files (no camera access).
    const cv::Mat loadedLeft = cv::imread((tempRoot / "left.png").string(), cv::IMREAD_UNCHANGED);
    const cv::Mat loadedRight = cv::imread((tempRoot / "right.png").string(), cv::IMREAD_UNCHANGED);
    check(!loadedLeft.empty() && !loadedRight.empty(), "reload captured PNG images offline");

    const DetectionResult leftDetection = CalibrationDetector::detect(loadedLeft, pattern);
    const DetectionResult rightDetection = CalibrationDetector::detect(loadedRight, pattern);
    check(leftDetection.complete(), "checkerboard detected completely in left image");
    check(rightDetection.complete(), "checkerboard detected completely in right image");
    check(leftDetection.corners.size() == 54 && rightDetection.corners.size() == 54,
        "both views return 54 inner corners");

    bool finiteCorners = true;
    for (const cv::Point2f& corner : leftDetection.corners) {
        if (!std::isfinite(corner.x) || !std::isfinite(corner.y)) {
            finiteCorners = false;
        }
    }
    for (const cv::Point2f& corner : rightDetection.corners) {
        if (!std::isfinite(corner.x) || !std::isfinite(corner.y)) {
            finiteCorners = false;
        }
    }
    check(finiteCorners, "detected corners are finite");

    bool subpixelRight = false;
    for (const cv::Point2f& corner : rightDetection.corners) {
        if (std::abs(corner.x - std::round(corner.x)) > 1e-4f ||
            std::abs(corner.y - std::round(corner.y)) > 1e-4f) {
            subpixelRight = true;
            break;
        }
    }
    check(subpixelRight, "perspective view corner coordinates contain subpixel refinement");

    const bool leftOrdered = (leftDetection.corners.front().x + leftDetection.corners.front().y) <=
        (leftDetection.corners.back().x + leftDetection.corners.back().y);
    const bool rightOrdered = (rightDetection.corners.front().x + rightDetection.corners.front().y) <=
        (rightDetection.corners.back().x + rightDetection.corners.back().y);
    check(leftOrdered && rightOrdered, "corner grid ordering is normalized in both views");

    // Consistency: apply the same perspective transform used for the right view
    // to the left corners and check that matching indices remain close.
    const float width = static_cast<float>(leftImage.cols);
    const float height = static_cast<float>(leftImage.rows);
    std::vector<cv::Point2f> sourceCorners = {
        cv::Point2f(0.0f, 0.0f),
        cv::Point2f(width - 1.0f, 0.0f),
        cv::Point2f(width - 1.0f, height - 1.0f),
        cv::Point2f(0.0f, height - 1.0f)
    };
    std::vector<cv::Point2f> destinationCorners = {
        cv::Point2f(18.0f, 12.0f),
        cv::Point2f(width + 2.0f, 4.0f),
        cv::Point2f(width - 8.0f, height + 6.0f),
        cv::Point2f(4.0f, height - 10.0f)
    };
    const cv::Mat transform = cv::getPerspectiveTransform(sourceCorners, destinationCorners);
    std::vector<cv::Point2f> expectedRight;
    cv::perspectiveTransform(leftDetection.corners, expectedRight, transform);
    double maxIndexError = 0.0;
    const std::size_t compareCount = std::min(expectedRight.size(), rightDetection.corners.size());
    for (std::size_t i = 0; i < compareCount; ++i) {
        maxIndexError = std::max(
            maxIndexError,
            static_cast<double>(cv::norm(expectedRight[i] - rightDetection.corners[i])));
    }
    check(compareCount == 54 && maxIndexError < 3.0,
        "corner ordering matches the same physical corners between views");

    const cv::Mat blank(480, 640, CV_8UC3, cv::Scalar(120, 120, 120));
    const DetectionResult blankDetection = CalibrationDetector::detect(blank, pattern);
    check(blankDetection.status == DetectionStatus::NotDetected && blankDetection.corners.empty(),
        "blank image reports no detection");

    PatternConfig invalidPattern;
    invalidPattern.columns = 1;
    const DetectionResult invalidDetection = CalibrationDetector::detect(loadedLeft, invalidPattern);
    check(invalidDetection.status == DetectionStatus::InvalidConfig && !invalidDetection.complete(),
        "invalid pattern configuration is rejected");

    const PatternConfig largerPattern{ 10, 7, 22.4 };
    const DetectionResult largerDetection = CalibrationDetector::detect(loadedLeft, largerPattern);
    check(!largerDetection.complete(),
        "a pattern larger than the printed board is not reported as complete");

    CalibrationStorage storage(tempRoot / "calibration");
    std::string error;
    check(storage.initialize(error), "initialize calibration storage");

    CalibrationSessionInfo session;
    check(storage.createSession(pattern, session, error), "create separate calibration session");
    check(std::filesystem::is_regular_file(session.directory / CalibrationStorage::sessionFileName()),
        "session YAML file exists");

    CalibrationSaveInput input;
    input.left = loadedLeft;
    input.right = loadedRight;
    input.leftCorners = leftDetection.corners;
    input.rightCorners = rightDetection.corners;
    input.pattern = pattern;
    input.capturedAt = std::chrono::system_clock::now();

    CalibrationSaveInput invalidInput = input;
    invalidInput.leftCorners.resize(20);
    CalibrationSample rejected;
    check(!storage.saveSample(session.directory, invalidInput, rejected, error),
        "incomplete corner set is rejected by storage");

    CalibrationSaveInput wrongPatternInput = input;
    wrongPatternInput.pattern.squareSizeMm = 30.0;
    check(!storage.saveSample(session.directory, wrongPatternInput, rejected, error),
        "pattern mismatch is rejected by storage");

    CalibrationSample saved;
    check(storage.saveSample(session.directory, input, saved, error),
        "save valid calibration pair with corners and pattern");
    check(saved.id == 1 && saved.valid, "saved sample receives id 1");
    check(std::filesystem::is_regular_file(session.directory / saved.leftPath) &&
        std::filesystem::is_regular_file(session.directory / saved.rightPath),
        "original PNG images are stored");

    {
        std::ifstream yamlInput(session.directory / CalibrationStorage::sessionFileName());
        std::string contents(
            (std::istreambuf_iterator<char>(yamlInput)),
            std::istreambuf_iterator<char>());
        check(contents.find("format_version") != std::string::npos &&
            contents.find("square_size_mm") != std::string::npos &&
            contents.find("left_corners") != std::string::npos &&
            contents.find("right_corners") != std::string::npos,
            "YAML contains pattern configuration and corners");
    }

    CalibrationSessionInfo reopenedInfo;
    std::vector<CalibrationSample> reopenedSamples;
    check(storage.openSession(session.directory, reopenedInfo, reopenedSamples, error),
        "saved calibration session reopens");
    check(reopenedSamples.size() == 1 && reopenedSamples[0].valid,
        "reopened session contains one valid sample");
    check(reopenedInfo.pattern == pattern && reopenedSamples[0].leftCorners.size() == 54,
        "reopened session restores pattern and corner count");
    if (!reopenedSamples.empty() && !leftDetection.corners.empty()) {
        const double cornerError = cv::norm(reopenedSamples[0].leftCorners.front() - leftDetection.corners.front());
        check(cornerError < 1e-3, "reopened corner coordinates match the detected coordinates");
    }

    // Re-detect offline from the stored original PNGs.
    const cv::Mat reopenedLeft = cv::imread((session.directory / saved.leftPath).string(), cv::IMREAD_UNCHANGED);
    const cv::Mat reopenedRight = cv::imread((session.directory / saved.rightPath).string(), cv::IMREAD_UNCHANGED);
    check(imagesEqualApproximately(loadedLeft, reopenedLeft) &&
        imagesEqualApproximately(loadedRight, reopenedRight),
        "stored PNG pixels match the detected source images");
    const StereoDetection redetected = CalibrationDetector::detectPair(reopenedLeft, reopenedRight, pattern);
    check(redetected.complete(), "offline re-detection works on stored session images");

    // Corrupt a copy of the session by deleting one image, then delete the invalid sample.
    const std::uint32_t corruptId = saved.id;
    std::filesystem::remove(session.directory / saved.rightPath);
    std::vector<CalibrationSample> corruptedSamples;
    check(storage.openSession(session.directory, reopenedInfo, corruptedSamples, error),
        "session with missing image still opens for inspection");
    check(corruptedSamples.size() == 1 && !corruptedSamples[0].valid &&
        !corruptedSamples[0].validationError.empty(),
        "missing image marks the sample invalid");
    check(storage.deleteSample(session.directory, corruptId, error),
        "invalid sample can be deleted");
    check(storage.openSession(session.directory, reopenedInfo, corruptedSamples, error) &&
        corruptedSamples.empty() && reopenedInfo.sampleCount == 0,
        "deleted sample is removed from the reopened session");

    const auto sessions = storage.listSessions();
    check(sessions.size() == 1 && sessions[0].name == session.name,
        "session list reports the saved session");

    PatternConfig normalizedPattern{ 9, 6, 22.4 };
    std::vector<cv::Point2f> reversed = leftDetection.corners;
    std::reverse(reversed.begin(), reversed.end());
    CalibrationDetector::normalizeCornerOrder(reversed, normalizedPattern);
    check(reversed.front() == leftDetection.corners.front() &&
        reversed.back() == leftDetection.corners.back(),
        "corner order normalization is idempotent after a 180 degree reversal");

    // ---------------------------------------------------------------------
    // v0.3: intrinsic calibration, profiles, compatibility, validation,
    // quick recalibration datasets and acquisition session metadata.
    // ---------------------------------------------------------------------

    // Legacy v0.2 session without v0.3 metadata must still load as FullIntrinsic.
    const std::filesystem::path legacyDirectory = tempRoot / "legacy_v02";
    std::filesystem::create_directories(legacyDirectory / "left", cleanupError);
    std::filesystem::create_directories(legacyDirectory / "right", cleanupError);
    std::filesystem::copy_file(
        tempRoot / "left.png",
        legacyDirectory / "left" / "000001.png",
        std::filesystem::copy_options::overwrite_existing);
    std::filesystem::copy_file(
        tempRoot / "right.png",
        legacyDirectory / "right" / "000001.png",
        std::filesystem::copy_options::overwrite_existing);
    CalibrationSample legacySample;
    legacySample.id = 1;
    legacySample.capturedAtUtc = "2026-01-01T00:00:00Z";
    legacySample.leftPath = "left/000001.png";
    legacySample.rightPath = "right/000001.png";
    legacySample.leftWidth = loadedLeft.cols;
    legacySample.leftHeight = loadedLeft.rows;
    legacySample.rightWidth = loadedRight.cols;
    legacySample.rightHeight = loadedRight.rows;
    legacySample.leftCorners = leftDetection.corners;
    legacySample.rightCorners = rightDetection.corners;
    legacySample.valid = true;
    writeLegacySessionYaml(legacyDirectory, pattern, legacySample);

    CalibrationSessionInfo legacyInfo;
    std::vector<CalibrationSample> legacySamples;
    check(storage.openSession(legacyDirectory, legacyInfo, legacySamples, error),
        "legacy v0.2 session without v0.3 fields still opens");
    check(legacyInfo.kind == CalibrationSessionKind::FullIntrinsic &&
        legacyInfo.status == CalibrationSessionStatus::Collecting &&
        legacySamples.size() == 1 && legacySamples[0].valid && !legacySamples[0].excluded &&
        legacyInfo.leftCamera.deviceId.empty() && legacyInfo.leftProfileId.empty(),
        "legacy v0.2 session defaults to FullIntrinsic with empty v0.3 metadata");

    // Synthetic cameras with deliberately different intrinsics.
    const int synthWidth = 1280;
    const int synthHeight = 960;
    const PatternConfig synthPattern{ 9, 6, 22.4 };
    const SyntheticCameraModel syntheticLeft = makeSyntheticCamera(
        1000.0, 990.0, 645.0, 475.0, 0.08, -0.12, 0.001, -0.0008, 0.01);
    const SyntheticCameraModel syntheticRight = makeSyntheticCamera(
        970.0, 965.0, 630.0, 480.0, 0.05, -0.08, -0.0006, 0.0004, 0.005);

    const std::vector<SyntheticPose> calibPoses = calibrationPoses();
    const std::vector<CalibrationSample> syntheticSamples = makeSyntheticSamples(
        syntheticLeft,
        syntheticRight,
        synthPattern,
        synthWidth,
        synthHeight,
        calibPoses,
        calibPoses,
        1);
    bool syntheticValid = syntheticSamples.size() == calibPoses.size();
    for (const CalibrationSample& sample : syntheticSamples) {
        syntheticValid = syntheticValid && sample.valid &&
            sample.leftCorners.size() == static_cast<std::size_t>(synthPattern.cornerCount()) &&
            sample.rightCorners.size() == static_cast<std::size_t>(synthPattern.cornerCount());
    }
    check(syntheticValid, "synthetic calibration poses project inside both images");

    const IntrinsicCalibrationResult leftResult =
        IntrinsicCalibration::calibrateIntrinsics(syntheticSamples, true, synthPattern);
    const IntrinsicCalibrationResult rightResult =
        IntrinsicCalibration::calibrateIntrinsics(syntheticSamples, false, synthPattern);

    check(leftResult.success && rightResult.success,
        "full intrinsic calibration succeeds offline for left and right cameras");
    if (!leftResult.success) {
        std::cout << "  left calibration error: " << leftResult.error << '\n';
    }
    if (!rightResult.success) {
        std::cout << "  right calibration error: " << rightResult.error << '\n';
    }
    check(leftResult.cameraMatrix.rows == 3 && leftResult.cameraMatrix.cols == 3 &&
        leftResult.cameraMatrix.type() == CV_64F &&
        leftResult.distortionCoefficients.total() == 5 &&
        leftResult.rotationVectors.size() == calibPoses.size() &&
        leftResult.translationVectors.size() == calibPoses.size() &&
        leftResult.perViewErrors.size() == calibPoses.size(),
        "intrinsic result stores camera matrix, 5 distortion coefficients, per-view poses and errors");
    check(leftResult.includedSampleIds.size() == calibPoses.size() &&
        leftResult.excludedSampleIds.empty(),
        "intrinsic result records included and excluded sample identifiers");
    check(leftResult.success && rightResult.success &&
        leftResult.rms < 0.2 && rightResult.rms < 0.2 &&
        leftResult.meanError < 0.2 && leftResult.maxError < 0.2 &&
        rightResult.meanError < 0.2 && rightResult.maxError < 0.2,
        "synthetic reprojection errors are small for both cameras");

    const double leftFx = leftResult.cameraMatrix.at<double>(0, 0);
    const double leftFy = leftResult.cameraMatrix.at<double>(1, 1);
    const double leftCx = leftResult.cameraMatrix.at<double>(0, 2);
    const double leftCy = leftResult.cameraMatrix.at<double>(1, 2);
    const double rightFx = rightResult.cameraMatrix.at<double>(0, 0);
    const double rightFy = rightResult.cameraMatrix.at<double>(1, 1);
    const double rightCx = rightResult.cameraMatrix.at<double>(0, 2);
    const double rightCy = rightResult.cameraMatrix.at<double>(1, 2);
    check(leftResult.success && rightResult.success &&
        std::abs(leftFx - 1000.0) < 30.0 && std::abs(leftFy - 990.0) < 30.0 &&
        std::abs(leftCx - 645.0) < 8.0 && std::abs(leftCy - 475.0) < 8.0 &&
        std::abs(rightFx - 970.0) < 30.0 && std::abs(rightFy - 965.0) < 30.0 &&
        std::abs(rightCx - 630.0) < 8.0 && std::abs(rightCy - 480.0) < 8.0,
        "left and right intrinsics are recovered independently from synthetic views");
    check(leftResult.quality.plausible && rightResult.quality.plausible &&
        leftResult.quality.coverageSufficient && leftResult.quality.poseDiversitySufficient,
        "synthetic dataset passes coverage, pose diversity and plausibility diagnostics");
    bool hasFewSampleWarning = false;
    for (const std::string& warning : leftResult.quality.warnings) {
        if (warning.find("Fewer than 25") != std::string::npos) {
            hasFewSampleWarning = true;
        }
    }
    check(hasFewSampleWarning, "fewer than 25 samples produces a recommendation warning, not a failure");

    // Reversible sample exclusion and recalibration.
    std::vector<CalibrationSample> excludedDataset = syntheticSamples;
    excludedDataset[5].excluded = true;
    const IntrinsicCalibrationResult excludedResult =
        IntrinsicCalibration::calibrateIntrinsics(excludedDataset, true, synthPattern);
    check(excludedResult.success &&
        excludedResult.includedSampleIds.size() == calibPoses.size() - 1 &&
        !containsId(excludedResult.includedSampleIds, 6) &&
        containsId(excludedResult.excludedSampleIds, 6) &&
        excludedResult.perViewErrors.size() == calibPoses.size() - 1,
        "excluded sample is omitted from calibration and recorded as excluded");

    std::vector<CalibrationSample> mixedResolution = syntheticSamples;
    mixedResolution[2].leftWidth = 640;
    mixedResolution[2].leftHeight = 480;
    const IntrinsicCalibrationResult mixedResolutionResult =
        IntrinsicCalibration::calibrateIntrinsics(mixedResolution, true, synthPattern);
    check(!mixedResolutionResult.success &&
        mixedResolutionResult.error.find("mixes image resolutions") != std::string::npos,
        "solver rejects a dataset mixing camera resolutions");

    const std::vector<CalibrationSample> tooFewSamples(syntheticSamples.begin(), syntheticSamples.begin() + 2);
    const IntrinsicCalibrationResult tooFewResult =
        IntrinsicCalibration::calibrateIntrinsics(tooFewSamples, true, synthPattern);
    check(!tooFewResult.success, "solver requires at least three included calibration views");

    // Full intrinsic dataset persisted and reopened offline from the v0.2 structure.
    CalibrationSessionInfo fullIntrinsicSession;
    check(storage.createSession(synthPattern, fullIntrinsicSession, error),
        "create full intrinsic calibration dataset session");
    const cv::Mat syntheticImage(synthHeight, synthWidth, CV_8UC3, cv::Scalar(40, 40, 40));
    bool savedAllSynthetic = true;
    for (std::size_t i = 0; i < syntheticSamples.size(); ++i) {
        CalibrationSaveInput saveInput;
        saveInput.left = syntheticImage;
        saveInput.right = syntheticImage;
        saveInput.leftCorners = syntheticSamples[i].leftCorners;
        saveInput.rightCorners = syntheticSamples[i].rightCorners;
        saveInput.pattern = synthPattern;
        saveInput.capturedAt = std::chrono::system_clock::now();
        CalibrationSample stored;
        if (!storage.saveSample(fullIntrinsicSession.directory, saveInput, stored, error)) {
            savedAllSynthetic = false;
            std::cout << "  save synthetic sample failed: " << error << '\n';
            break;
        }
    }
    check(savedAllSynthetic, "save offline synthetic intrinsic calibration dataset through existing storage");
    CalibrationSessionInfo reopenedFullInfo;
    std::vector<CalibrationSample> reopenedFullSamples;
    check(storage.openSession(fullIntrinsicSession.directory, reopenedFullInfo, reopenedFullSamples, error) &&
        reopenedFullSamples.size() == syntheticSamples.size(),
        "offline full intrinsic dataset reopens with all samples");
    const IntrinsicCalibrationResult offlineLeftResult =
        IntrinsicCalibration::calibrateIntrinsics(reopenedFullSamples, true, reopenedFullInfo.pattern);
    const IntrinsicCalibrationResult offlineRightResult =
        IntrinsicCalibration::calibrateIntrinsics(reopenedFullSamples, false, reopenedFullInfo.pattern);
    check(offlineLeftResult.success && offlineRightResult.success &&
        offlineLeftResult.includedSampleIds.size() == syntheticSamples.size(),
        "full intrinsic calibration runs from a reopened dataset without cameras");

    // Mixed-resolution sample is rejected by the dataset storage.
    CalibrationSaveInput mismatchedResolutionInput;
    mismatchedResolutionInput.left = cv::Mat(480, 640, CV_8UC3, cv::Scalar(10, 10, 10));
    mismatchedResolutionInput.right = mismatchedResolutionInput.left;
    mismatchedResolutionInput.leftCorners = syntheticSamples[0].leftCorners;
    mismatchedResolutionInput.rightCorners = syntheticSamples[0].rightCorners;
    mismatchedResolutionInput.pattern = synthPattern;
    CalibrationSample rejectedResolutionSample;
    check(!storage.saveSample(
            fullIntrinsicSession.directory,
            mismatchedResolutionInput,
            rejectedResolutionSample,
            error) && error.find("resolution") != std::string::npos,
        "storage rejects samples that mix incompatible camera resolutions");

    // Reversible exclusion flags persist in the session YAML.
    const std::uint32_t toggleSampleId = reopenedFullSamples.front().id;
    check(storage.setSampleExcluded(fullIntrinsicSession.directory, toggleSampleId, true, error),
        "exclude sample in stored dataset");
    std::vector<CalibrationSample> toggledSamples;
    CalibrationSessionInfo toggledInfo;
    check(storage.openSession(fullIntrinsicSession.directory, toggledInfo, toggledSamples, error) &&
        toggledInfo.excludedCount == 1 && toggledSamples.front().excluded,
        "excluded flag and count persist after reopening");
    check(storage.setSampleExcluded(fullIntrinsicSession.directory, toggleSampleId, false, error),
        "include previously excluded sample again");
    check(storage.openSession(fullIntrinsicSession.directory, toggledInfo, toggledSamples, error) &&
        toggledInfo.excludedCount == 0 && !toggledSamples.front().excluded,
        "exclusion is reversible and persists");

    // Camera profiles from calibration results.
    CameraIdentity leftIdentity;
    leftIdentity.deviceId = "usb#vid_0c45&pid_636b&mi_00#left";
    leftIdentity.name = "USB Camera";
    leftIdentity.shortId = "LEFT0001";
    leftIdentity.deviceIndex = 1;
    leftIdentity.backend = "DSHOW";
    CameraIdentity rightIdentity;
    rightIdentity.deviceId = "usb#vid_0c45&pid_636b&mi_00#right";
    rightIdentity.name = "USB Camera";
    rightIdentity.shortId = "RIGHT002";
    rightIdentity.deviceIndex = 2;
    rightIdentity.backend = "DSHOW";

    ProfileCreationInput leftInput;
    leftInput.label = "Left IMILAB";
    leftInput.hardware = leftIdentity;
    leftInput.capture.fps = 30.0;
    leftInput.capture.fourcc = "YUY2";
    leftInput.capture.backend = "DSHOW";
    leftInput.opticalConfiguration = "Fixed lens, default optics";
    leftInput.focusSetting = "Manual focus confirmed";
    leftInput.sourceSessionName = fullIntrinsicSession.name;
    leftInput.sourceSessionDirectory = fullIntrinsicSession.directory.generic_string();
    ProfileCreationInput rightInput = leftInput;
    rightInput.label = "Right IMILAB";
    rightInput.hardware = rightIdentity;
    rightInput.focusSetting = "Manual focus confirmed";

    CameraProfile leftProfile = IntrinsicCalibration::createProfile(leftResult, leftInput);
    CameraProfile rightProfile = IntrinsicCalibration::createProfile(rightResult, rightInput);
    check(leftProfile.label == "Left IMILAB" &&
        leftProfile.hardware.deviceId == leftIdentity.deviceId &&
        leftProfile.imageWidth == synthWidth && leftProfile.imageHeight == synthHeight &&
        leftProfile.pattern == synthPattern &&
        leftProfile.includedSampleIds == leftResult.includedSampleIds &&
        leftProfile.excludedSampleIds == leftResult.excludedSampleIds &&
        leftProfile.validationStatus == ProfileValidationStatus::Unvalidated &&
        leftProfile.calibrationDateUtc.empty() == false,
        "profile is built from calibration result with identity, pattern, capture config and error stats");
    check(leftProfile.intrinsicsValid() && rightProfile.intrinsicsValid(),
        "newly created profiles have valid intrinsics");

    CameraProfileStorage profileStorage(tempRoot / "calibration" / "profiles");
    check(profileStorage.initialize(error), "initialize camera profile storage");
    CameraProfile savedLeftProfile = leftProfile;
    CameraProfile savedRightProfile = rightProfile;
    check(profileStorage.saveNewProfile(savedLeftProfile, error) &&
        profileStorage.saveNewProfile(savedRightProfile, error),
        "save left and right camera profiles");
    check(savedLeftProfile.id != savedRightProfile.id &&
        !savedLeftProfile.id.empty() && !savedRightProfile.id.empty(),
        "profiles receive unique identifiers");
    bool profilesOnDisk = true;
    for (const CameraProfile& savedProfile : { savedLeftProfile, savedRightProfile }) {
        profilesOnDisk = profilesOnDisk &&
            std::filesystem::is_regular_file(profileStorage.root() / (savedProfile.id + ".yml"));
    }
    check(profilesOnDisk, "profiles are persisted as YAML files with OpenCV FileStorage");
    check(profileStorage.listProfiles().size() == 2, "profile list returns both saved profiles");

    CameraProfile loadedLeftProfile;
    CameraProfile loadedRightProfile;
    check(profileStorage.loadProfile(savedLeftProfile.id, loadedLeftProfile, error) &&
        profileStorage.loadProfile(savedRightProfile.id, loadedRightProfile, error),
        "saved profiles reload from YAML");
    check(loadedLeftProfile.label == leftProfile.label &&
        loadedLeftProfile.hardware.deviceId == leftIdentity.deviceId &&
        loadedLeftProfile.hardware.shortId == leftIdentity.shortId &&
        loadedLeftProfile.imageWidth == synthWidth && loadedLeftProfile.imageHeight == synthHeight &&
        loadedLeftProfile.pattern == synthPattern &&
        loadedLeftProfile.calibrationModel == "pinhole_radial_tangential_5" &&
        loadedLeftProfile.calibrationFlags == 0 &&
        loadedLeftProfile.sourceSessionName == fullIntrinsicSession.name &&
        loadedLeftProfile.opticalConfiguration == leftInput.opticalConfiguration &&
        loadedLeftProfile.focusSetting == leftInput.focusSetting &&
        loadedLeftProfile.capture.fps == 30.0 && loadedLeftProfile.capture.fourcc == "YUY2" &&
        loadedLeftProfile.includedSampleIds == leftProfile.includedSampleIds &&
        loadedLeftProfile.excludedSampleIds == leftProfile.excludedSampleIds &&
        loadedLeftProfile.validationStatus == ProfileValidationStatus::Unvalidated &&
        loadedLeftProfile.rmsError == leftProfile.rmsError,
        "profile YAML round-trip preserves identity, configuration, pattern and statistics");
    check(matricesEqualExactly(loadedLeftProfile.cameraMatrix, leftProfile.cameraMatrix) &&
        matricesEqualExactly(loadedLeftProfile.distortionCoefficients, leftProfile.distortionCoefficients) &&
        matricesEqualExactly(loadedRightProfile.cameraMatrix, rightProfile.cameraMatrix) &&
        matricesEqualExactly(loadedRightProfile.distortionCoefficients, rightProfile.distortionCoefficients) &&
        loadedLeftProfile.cameraMatrix.rows == 3 &&
        loadedRightProfile.cameraMatrix.rows == 3 &&
        loadedLeftProfile.distortionCoefficients.total() == 5 &&
        loadedRightProfile.distortionCoefficients.total() == 5,
        "profile YAML round-trip preserves camera matrices and distortion coefficients");
    check(matricesEqualExactly(loadedLeftProfile.cameraMatrix, loadedRightProfile.cameraMatrix) == false,
        "left and right profiles keep independent intrinsic calibrations");

    CameraProfile duplicateProfile = savedLeftProfile;
    check(!profileStorage.saveNewProfile(duplicateProfile, error) &&
        error.find("already exists") != std::string::npos,
        "saving a profile never overwrites an existing profile automatically");

    // Profile compatibility rules.
    const ProfileCompatibility compatible = checkProfileCompatibility(
        loadedLeftProfile, leftIdentity, synthWidth, synthHeight, true);
    check(compatible.compatible && compatible.intrinsicsUsable &&
        compatible.hardwareIdentityMatches && compatible.resolutionMatches &&
        compatible.issues.empty(),
        "profile is compatible with matching hardware ID, resolution and confirmation");
    const ProfileCompatibility unconfirmed = checkProfileCompatibility(
        loadedLeftProfile, leftIdentity, synthWidth, synthHeight, false);
    check(!unconfirmed.compatible && unconfirmed.confirmationRequired && unconfirmed.hasIssues(),
        "profile requires explicit configuration confirmation");
    CameraIdentity replacedIdentity = leftIdentity;
    replacedIdentity.deviceId = "usb#replacement";
    const ProfileCompatibility replaced = checkProfileCompatibility(
        loadedLeftProfile, replacedIdentity, synthWidth, synthHeight, true);
    check(!replaced.compatible && !replaced.hardwareIdentityMatches,
        "profile with a different hardware ID is rejected (camera replacement)");
    const ProfileCompatibility wrongResolution = checkProfileCompatibility(
        loadedLeftProfile, leftIdentity, 1920, 1080, true);
    check(!wrongResolution.compatible && !wrongResolution.resolutionMatches,
        "profile with a different image resolution is rejected");
    CameraIdentity unknownIdentity;
    const ProfileCompatibility manualIdentity = checkProfileCompatibility(
        loadedRightProfile, unknownIdentity, synthWidth, synthHeight, true);
    check(manualIdentity.compatible && manualIdentity.hardwareIdentityMissing &&
        !manualIdentity.hardwareIdentityMatches,
        "missing hardware ID is accepted only with explicit user confirmation");
    const ProfileCompatibility manualUnconfirmed = checkProfileCompatibility(
        loadedRightProfile, unknownIdentity, synthWidth, synthHeight, false);
    check(!manualUnconfirmed.compatible && manualUnconfirmed.confirmationRequired,
        "missing hardware ID without confirmation is rejected");
    CameraIdentity indexOnlyIdentity = leftIdentity;
    indexOnlyIdentity.deviceId.clear();
    const ProfileCompatibility indexOnly = checkProfileCompatibility(
        loadedLeftProfile, indexOnlyIdentity, synthWidth, synthHeight, false);
    check(!indexOnly.compatible,
        "device index alone is never treated as a persistent hardware identifier");

    // Independent validation with the saved profile (intrinsics untouched).
    const std::vector<SyntheticPose> valPoses = validationPoses();
    std::vector<CalibrationSample> validationSamples = makeSyntheticSamples(
        syntheticLeft,
        syntheticRight,
        synthPattern,
        synthWidth,
        synthHeight,
        valPoses,
        valPoses,
        101);
    const cv::Mat leftMatrixBeforeValidation = loadedLeftProfile.cameraMatrix.clone();
    const cv::Mat leftDistortionBeforeValidation = loadedLeftProfile.distortionCoefficients.clone();
    const ValidationReport leftValidation = IntrinsicCalibration::validateCamera(
        loadedLeftProfile, validationSamples, true, "validation_session");
    const ValidationReport rightValidation = IntrinsicCalibration::validateCamera(
        loadedRightProfile, validationSamples, false, "validation_session");
    check(leftValidation.success && leftValidation.passed &&
        leftValidation.views.size() == valPoses.size() &&
        leftValidation.overallRms < 0.2 && leftValidation.maxError < 0.2,
        "independent intrinsic validation passes for the left profile");
    check(rightValidation.success && rightValidation.passed &&
        rightValidation.views.size() == valPoses.size() &&
        rightValidation.overallRms < 0.2 && rightValidation.maxError < 0.2,
        "independent intrinsic validation passes for the right profile");
    check(leftValidation.views.size() == valPoses.size() &&
        leftValidation.views[0].reprojectedCorners.size() == static_cast<std::size_t>(synthPattern.cornerCount()) &&
        !leftValidation.views[0].rotationVector.empty() &&
        !leftValidation.views[0].translationVector.empty(),
        "validation estimates poses and projected corners using fixed intrinsics");
    check(matricesEqualExactly(loadedLeftProfile.cameraMatrix, leftMatrixBeforeValidation) &&
        matricesEqualExactly(loadedLeftProfile.distortionCoefficients, leftDistortionBeforeValidation),
        "validation does not modify the intrinsic calibration");

    std::vector<CalibrationSample> wrongResolutionValidation = validationSamples;
    wrongResolutionValidation[0].leftWidth = 640;
    wrongResolutionValidation[0].leftHeight = 480;
    const ValidationReport wrongResolutionReport = IntrinsicCalibration::validateCamera(
        loadedLeftProfile, wrongResolutionValidation, true, "validation_session");
    check(!wrongResolutionReport.success && !wrongResolutionReport.passed &&
        wrongResolutionReport.error.find("does not match profile resolution") != std::string::npos,
        "validation rejects images whose resolution does not match the profile");

    CameraProfile implausibleProfile = loadedLeftProfile;
    implausibleProfile.cameraMatrix = loadedLeftProfile.cameraMatrix.clone();
    implausibleProfile.distortionCoefficients = loadedLeftProfile.distortionCoefficients.clone();
    implausibleProfile.cameraMatrix.at<double>(0, 0) = 2500.0;
    implausibleProfile.cameraMatrix.at<double>(1, 1) = 400.0;
    implausibleProfile.cameraMatrix.at<double>(0, 2) = 100.0;
    implausibleProfile.cameraMatrix.at<double>(1, 2) = 850.0;
    implausibleProfile.distortionCoefficients = cv::Mat::zeros(1, 5, CV_64F);
    const ValidationReport failedValidation = IntrinsicCalibration::validateCamera(
        implausibleProfile, validationSamples, true, "validation_session");
    check(failedValidation.success && !failedValidation.passed &&
        failedValidation.error.empty() && !failedValidation.warnings.empty(),
        "independent validation flags an incompatible/wrong profile without modifying it");

    // Undistortion preview: markers drawn at distorted coordinates must land
    // near the pinhole (zero-distortion) coordinates after undistortion.
    const cv::Mat distortedPreview = makeProfileTestImage(loadedLeftProfile);
    const cv::Mat undistortedPreview = IntrinsicCalibration::undistortImage(distortedPreview, loadedLeftProfile);
    check(!undistortedPreview.empty() &&
        undistortedPreview.size() == distortedPreview.size() &&
        undistortedPreview.type() == distortedPreview.type(),
        "undistortion preview produces an image of the same size and type");
    {
        const std::vector<cv::Point3f> points = {
            { -250.0f, -180.0f, 500.0f }, { 0.0f, -180.0f, 500.0f }, { 250.0f, -180.0f, 500.0f },
            { -250.0f, 0.0f, 500.0f }, { 0.0f, 0.0f, 500.0f }, { 250.0f, 0.0f, 500.0f },
            { -250.0f, 180.0f, 500.0f }, { 0.0f, 180.0f, 500.0f }, { 250.0f, 180.0f, 500.0f }
        };
        const cv::Mat zeroDistortionForIdeal = cv::Mat::zeros(1, 5, CV_64F);
        std::vector<cv::Point2f> idealPinhole;
        cv::projectPoints(
            points,
            cv::Mat::zeros(3, 1, CV_64F),
            cv::Mat::zeros(3, 1, CV_64F),
            loadedLeftProfile.cameraMatrix,
            zeroDistortionForIdeal,
            idealPinhole);
        std::vector<cv::Point2f> distortedPoints;
        cv::projectPoints(
            points,
            cv::Mat::zeros(3, 1, CV_64F),
            cv::Mat::zeros(3, 1, CV_64F),
            loadedLeftProfile.cameraMatrix,
            loadedLeftProfile.distortionCoefficients,
            distortedPoints);
        bool markersAtUndistortedPositions = true;
        if (undistortedPreview.empty()) {
            markersAtUndistortedPositions = false;
        } else {
            for (const cv::Point2f& point : idealPinhole) {
                const int cx = static_cast<int>(std::lround(point.x));
                const int cy = static_cast<int>(std::lround(point.y));
                double brightest = 0.0;
                for (int dy = -5; dy <= 5; ++dy) {
                    for (int dx = -5; dx <= 5; ++dx) {
                        const int x = cx + dx;
                        const int y = cy + dy;
                        if (x >= 0 && x < undistortedPreview.cols && y >= 0 && y < undistortedPreview.rows) {
                            brightest = std::max(brightest, static_cast<double>(undistortedPreview.at<unsigned char>(y, x)));
                        }
                    }
                }
                markersAtUndistortedPositions = markersAtUndistortedPositions && brightest > 200.0;
            }
        }
        check(markersAtUndistortedPositions,
            "undistorted preview maps distorted marker positions back to pinhole pixel positions");
    }

    // Quick stereo recalibration preparation: profile references, reduced
    // dataset, rig configuration, pending extrinsic calibration status and
    // preservation of intrinsic parameters.
    CalibrationSessionOptions quickOptions;
    quickOptions.kind = CalibrationSessionKind::QuickStereoRecalibration;
    quickOptions.leftCamera = leftIdentity;
    quickOptions.rightCamera = rightIdentity;
    quickOptions.leftCapture = loadedLeftProfile.capture;
    quickOptions.rightCapture = loadedRightProfile.capture;
    quickOptions.leftProfileId = loadedLeftProfile.id;
    quickOptions.rightProfileId = loadedRightProfile.id;
    quickOptions.rig.hasBaseline = true;
    quickOptions.rig.baselineMm = 118.5;
    quickOptions.rig.hasWorkingDistance = true;
    quickOptions.rig.workingDistanceMm = 650.0;
    quickOptions.rig.cameraPositioning = "Left and right on the rigid bar, marked mounts";
    quickOptions.rig.notes = "Rig remounted after transport";
    CalibrationSessionInfo quickSession;
    check(storage.createSession(synthPattern, quickOptions, quickSession, error),
        "create quick stereo recalibration session referencing both profiles");
    check(quickSession.kind == CalibrationSessionKind::QuickStereoRecalibration &&
        quickSession.status == CalibrationSessionStatus::PendingExtrinsicCalibration &&
        quickSession.leftProfileId == loadedLeftProfile.id &&
        quickSession.rightProfileId == loadedRightProfile.id &&
        quickSession.rig.hasBaseline && quickSession.rig.baselineMm == 118.5 &&
        quickSession.rig.hasWorkingDistance && quickSession.rig.workingDistanceMm == 650.0 &&
        quickSession.rig.cameraPositioning == quickOptions.rig.cameraPositioning,
        "quick session stores profile references, rig configuration and pending extrinsic status");

    CalibrationSessionInfo reopenedQuickInfo;
    std::vector<CalibrationSample> reopenedQuickSamples;
    check(storage.openSession(quickSession.directory, reopenedQuickInfo, reopenedQuickSamples, error) &&
        reopenedQuickInfo.kind == CalibrationSessionKind::QuickStereoRecalibration &&
        reopenedQuickInfo.status == CalibrationSessionStatus::PendingExtrinsicCalibration &&
        reopenedQuickInfo.leftProfileId == loadedLeftProfile.id &&
        reopenedQuickInfo.rightProfileId == loadedRightProfile.id &&
        reopenedQuickInfo.rig.baselineMm == 118.5 && reopenedQuickSamples.empty(),
        "quick session metadata reopens from disk with pending extrinsic calibration status");

    const std::size_t quickSampleCount = 5;
    bool quickSamplesSaved = true;
    for (std::size_t i = 0; i < quickSampleCount; ++i) {
        CalibrationSaveInput saveInput;
        saveInput.left = cv::Mat(synthHeight, synthWidth, CV_8UC3, cv::Scalar(30, 30, 30));
        saveInput.right = saveInput.left;
        saveInput.leftCorners = syntheticSamples[i].leftCorners;
        saveInput.rightCorners = syntheticSamples[i].rightCorners;
        saveInput.pattern = synthPattern;
        saveInput.capturedAt = std::chrono::system_clock::now();
        CalibrationSample stored;
        if (!storage.saveSample(quickSession.directory, saveInput, stored, error)) {
            quickSamplesSaved = false;
            std::cout << "  quick sample save failed: " << error << '\n';
            break;
        }
    }
    check(quickSamplesSaved, "acquire reduced quick recalibration dataset (5 pairs)");
    check(storage.openSession(quickSession.directory, reopenedQuickInfo, reopenedQuickSamples, error) &&
        reopenedQuickSamples.size() == quickSampleCount &&
        reopenedQuickInfo.status == CalibrationSessionStatus::PendingExtrinsicCalibration,
        "quick dataset reopens with reduced sample count and remains pending extrinsic calibration");

    CameraProfile reloadedLeftAfterQuick;
    CameraProfile reloadedRightAfterQuick;
    check(profileStorage.loadProfile(loadedLeftProfile.id, reloadedLeftAfterQuick, error) &&
        profileStorage.loadProfile(loadedRightProfile.id, reloadedRightAfterQuick, error) &&
        matricesEqualExactly(reloadedLeftAfterQuick.cameraMatrix, loadedLeftProfile.cameraMatrix) &&
        matricesEqualExactly(reloadedLeftAfterQuick.distortionCoefficients, loadedLeftProfile.distortionCoefficients) &&
        matricesEqualExactly(reloadedRightAfterQuick.cameraMatrix, loadedRightProfile.cameraMatrix) &&
        matricesEqualExactly(reloadedRightAfterQuick.distortionCoefficients, loadedRightProfile.distortionCoefficients),
        "quick recalibration preparation preserves selected intrinsic parameters");

    // Adding a sample with a different resolution to the quick session is rejected.
    CalibrationSaveInput quickMismatchInput;
    quickMismatchInput.left = cv::Mat(480, 640, CV_8UC3, cv::Scalar(20, 20, 20));
    quickMismatchInput.right = quickMismatchInput.left;
    quickMismatchInput.leftCorners = syntheticSamples[0].leftCorners;
    quickMismatchInput.rightCorners = syntheticSamples[0].rightCorners;
    quickMismatchInput.pattern = synthPattern;
    CalibrationSample rejectedQuickSample;
    check(!storage.saveSample(quickSession.directory, quickMismatchInput, rejectedQuickSample, error),
        "quick recalibration session rejects samples with incompatible resolution");

    // Independent validation dataset session referencing the profiles.
    CalibrationSessionOptions validationOptions;
    validationOptions.kind = CalibrationSessionKind::Validation;
    validationOptions.leftCamera = leftIdentity;
    validationOptions.rightCamera = rightIdentity;
    validationOptions.leftCapture = loadedLeftProfile.capture;
    validationOptions.rightCapture = loadedRightProfile.capture;
    validationOptions.leftProfileId = loadedLeftProfile.id;
    validationOptions.rightProfileId = loadedRightProfile.id;
    validationOptions.rig = quickOptions.rig;
    CalibrationSessionInfo validationSession;
    check(storage.createSession(synthPattern, validationOptions, validationSession, error) &&
        validationSession.kind == CalibrationSessionKind::Validation &&
        validationSession.status == CalibrationSessionStatus::ValidationDataset,
        "create independent validation dataset session referencing both profiles");
    bool validationSaved = true;
    for (const CalibrationSample& source : validationSamples) {
        CalibrationSaveInput saveInput;
        saveInput.left = cv::Mat(synthHeight, synthWidth, CV_8UC3, cv::Scalar(25, 25, 25));
        saveInput.right = saveInput.left;
        saveInput.leftCorners = source.leftCorners;
        saveInput.rightCorners = source.rightCorners;
        saveInput.pattern = synthPattern;
        saveInput.capturedAt = std::chrono::system_clock::now();
        CalibrationSample stored;
        if (!storage.saveSample(validationSession.directory, saveInput, stored, error)) {
            validationSaved = false;
            break;
        }
    }
    CalibrationSessionInfo reopenedValidationInfo;
    std::vector<CalibrationSample> reopenedValidationSamples;
    check(validationSaved &&
        storage.openSession(validationSession.directory, reopenedValidationInfo, reopenedValidationSamples, error) &&
        reopenedValidationSamples.size() == validationSamples.size() &&
        reopenedValidationInfo.kind == CalibrationSessionKind::Validation &&
        reopenedValidationInfo.leftProfileId == loadedLeftProfile.id,
        "independent validation dataset is stored and reopened offline");
    const ValidationReport storedValidation = IntrinsicCalibration::validateCamera(
        loadedLeftProfile, reopenedValidationSamples, true, reopenedValidationInfo.name);
    check(storedValidation.success && storedValidation.passed &&
        storedValidation.views.size() == validationSamples.size(),
        "validation succeeds on the reopened independent validation dataset without cameras");

    // Profile validation status update and explicit invalidation.
    CameraProfile validatedLeft = reloadedLeftAfterQuick;
    validatedLeft.validationStatus = ProfileValidationStatus::Validated;
    validatedLeft.validationDateUtc = "2026-01-02T00:00:00Z";
    validatedLeft.validationMessage = "Independent validation passed (synthetic dataset)";
    const cv::Mat validatedMatrixBefore = validatedLeft.cameraMatrix.clone();
    const cv::Mat validatedDistortionBefore = validatedLeft.distortionCoefficients.clone();
    check(profileStorage.replaceProfile(validatedLeft, error),
        "explicitly persist validation status without changing intrinsics");
    CameraProfile reloadedValidated;
    check(profileStorage.loadProfile(validatedLeft.id, reloadedValidated, error) &&
        reloadedValidated.validationStatus == ProfileValidationStatus::Validated &&
        reloadedValidated.validationDateUtc == "2026-01-02T00:00:00Z" &&
        reloadedValidated.validationMessage == validatedLeft.validationMessage &&
        matricesEqualExactly(reloadedValidated.cameraMatrix, validatedMatrixBefore) &&
        matricesEqualExactly(reloadedValidated.distortionCoefficients, validatedDistortionBefore),
        "validation status round-trips through YAML and intrinsics remain unchanged");

    CameraProfile invalidatedRight = reloadedRightAfterQuick;
    invalidatedRight.validationStatus = ProfileValidationStatus::Invalidated;
    invalidatedRight.validationDateUtc = "2026-01-03T00:00:00Z";
    invalidatedRight.validationMessage = "Invalidated explicitly after optical change";
    check(profileStorage.replaceProfile(invalidatedRight, error),
        "explicitly invalidate a profile");
    CameraProfile reloadedInvalidated;
    check(profileStorage.loadProfile(invalidatedRight.id, reloadedInvalidated, error) &&
        reloadedInvalidated.validationStatus == ProfileValidationStatus::Invalidated &&
        !reloadedInvalidated.intrinsicsValid() && !reloadedInvalidated.usable(),
        "invalidated profile stays loadable for inspection but is not usable");
    const ProfileCompatibility invalidatedCompatibility = checkProfileCompatibility(
        reloadedInvalidated, rightIdentity, synthWidth, synthHeight, true);
    check(!invalidatedCompatibility.compatible && !invalidatedCompatibility.intrinsicsUsable,
        "invalidated profile is rejected by compatibility checks");

    // Normal object acquisition session metadata references profiles and rig.
    CaptureStorage captureStorage(tempRoot / "object_capture");
    check(captureStorage.initialize(error), "initialize object capture storage for session metadata");
    CaptureSessionMetadata captureSession;
    captureSession.leftProfileId = loadedLeftProfile.id;
    captureSession.rightProfileId = loadedRightProfile.id;
    captureSession.leftCamera = leftIdentity;
    captureSession.rightCamera = rightIdentity;
    captureSession.leftCapture = loadedLeftProfile.capture;
    captureSession.rightCapture = loadedRightProfile.capture;
    captureSession.leftCapture.width = synthWidth;
    captureSession.leftCapture.height = synthHeight;
    captureSession.rightCapture.width = synthWidth;
    captureSession.rightCapture.height = synthHeight;
    captureSession.pattern = synthPattern;
    captureSession.rig = quickOptions.rig;
    captureSession.stereoCalibrationStatus = "not_calibrated";
    check(captureStorage.writeSessionMetadata(captureSession, error),
        "write acquisition session metadata referencing profiles and rig");
    {
        cv::FileStorage metadata(
            (captureStorage.root() / "session.yml").string(),
            cv::FileStorage::READ);
        std::string leftProfileId;
        std::string rightProfileId;
        std::string status;
        std::string sessionKind;
        double baseline = 0.0;
        double squareSize = 0.0;
        if (metadata.isOpened()) {
            metadata["left_profile_id"] >> leftProfileId;
            metadata["right_profile_id"] >> rightProfileId;
            metadata["stereo_calibration_status"] >> status;
            metadata["session_kind"] >> sessionKind;
            metadata["rig"]["baseline_mm"] >> baseline;
            metadata["pattern"]["square_size_mm"] >> squareSize;
        }
        check(metadata.isOpened() &&
            leftProfileId == loadedLeftProfile.id &&
            rightProfileId == loadedRightProfile.id &&
            status == "not_calibrated" &&
            sessionKind == "object_acquisition" &&
            std::abs(baseline - 118.5) < 1e-9 &&
            std::abs(squareSize - 22.4) < 1e-9,
            "acquisition session YAML records kind, profile references, rig configuration and pattern units");
    }

    std::filesystem::remove_all(tempRoot, cleanupError);
    std::cout << (gFailures == 0 ? "All calibration tests passed.\n" : "Some calibration tests failed.\n");
    return gFailures == 0 ? 0 : 1;
}
