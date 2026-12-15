#include <algorithm>
#include <cmath>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include <opencv2/core.hpp>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>

#include "CalibrationDetector.hpp"
#include "CalibrationStorage.hpp"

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
        std::abs(pattern.squareSizeMm - 25.0) < 1e-9 && pattern.valid();
    check(patternOk, "default pattern is 9 x 6 inner corners with 25 mm squares");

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

    const PatternConfig largerPattern{ 10, 7, 25.0 };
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

    PatternConfig normalizedPattern{ 9, 6, 25.0 };
    std::vector<cv::Point2f> reversed = leftDetection.corners;
    std::reverse(reversed.begin(), reversed.end());
    CalibrationDetector::normalizeCornerOrder(reversed, normalizedPattern);
    check(reversed.front() == leftDetection.corners.front() &&
        reversed.back() == leftDetection.corners.back(),
        "corner order normalization is idempotent after a 180 degree reversal");

    std::filesystem::remove_all(tempRoot, cleanupError);
    std::cout << (gFailures == 0 ? "All calibration tests passed.\n" : "Some calibration tests failed.\n");
    return gFailures == 0 ? 0 : 1;
}
