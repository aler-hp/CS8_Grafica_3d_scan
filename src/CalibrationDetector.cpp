#include "CalibrationDetector.hpp"

#include <algorithm>
#include <cmath>

#include <opencv2/calib3d.hpp>
#include <opencv2/imgproc.hpp>

namespace {

constexpr int kMaxPatternDimension = 64;

bool convertToGray8(const cv::Mat& image, cv::Mat& gray, std::string& error)
{
    if (image.empty()) {
        error = "Image is empty.";
        return false;
    }
    if (image.depth() != CV_8U) {
        error = "Unsupported image depth; 8-bit images are required.";
        return false;
    }

    try {
        switch (image.channels()) {
        case 1:
            gray = image;
            break;
        case 3:
            cv::cvtColor(image, gray, cv::COLOR_BGR2GRAY);
            break;
        case 4:
            cv::cvtColor(image, gray, cv::COLOR_BGRA2GRAY);
            break;
        default:
            error = "Unsupported channel count.";
            return false;
        }
    } catch (const cv::Exception& exception) {
        error = std::string("Grayscale conversion failed: ") + exception.what();
        return false;
    }

    return !gray.empty();
}

} // namespace

bool PatternConfig::valid() const
{
    return columns >= 2 &&
        rows >= 2 &&
        columns <= kMaxPatternDimension &&
        rows <= kMaxPatternDimension &&
        std::isfinite(squareSizeMm) &&
        squareSizeMm > 0.0;
}

bool PatternConfig::operator==(const PatternConfig& other) const
{
    return columns == other.columns &&
        rows == other.rows &&
        squareSizeMm == other.squareSizeMm;
}

DetectionResult CalibrationDetector::detect(const cv::Mat& image, const PatternConfig& config)
{
    DetectionResult result;
    if (!config.valid()) {
        result.status = DetectionStatus::InvalidConfig;
        result.error = "Invalid pattern configuration.";
        return result;
    }

    result.expectedCorners = config.cornerCount();

    cv::Mat gray;
    std::string conversionError;
    if (!convertToGray8(image, gray, conversionError)) {
        result.status = DetectionStatus::NotDetected;
        result.error = conversionError;
        return result;
    }

    std::vector<cv::Point2f> corners;
    bool found = false;

    try {
        const int flags =
            cv::CALIB_CB_ADAPTIVE_THRESH |
            cv::CALIB_CB_NORMALIZE_IMAGE;

        found = cv::findChessboardCorners(
            gray,
            cv::Size(config.columns, config.rows),
            corners,
            flags);

        if (!found) {
            result.status = DetectionStatus::NotDetected;
            return result;
        }

        const cv::TermCriteria criteria(
            cv::TermCriteria::EPS | cv::TermCriteria::MAX_ITER,
            30,
            0.01);
        cv::cornerSubPix(gray, corners, cv::Size(5, 5), cv::Size(-1, -1), criteria);
    } catch (const cv::Exception& exception) {
        result.status = DetectionStatus::NotDetected;
        result.error = std::string("Checkerboard detection failed: ") + exception.what();
        return result;
    }

    if (static_cast<int>(corners.size()) != config.cornerCount()) {
        result.status = DetectionStatus::NotDetected;
        result.error = "Detection returned an incomplete corner set.";
        return result;
    }

    normalizeCornerOrder(corners, config);

    result.status = DetectionStatus::Detected;
    result.corners = std::move(corners);
    return result;
}

StereoDetection CalibrationDetector::detectPair(
    const cv::Mat& leftImage,
    const cv::Mat& rightImage,
    const PatternConfig& config)
{
    StereoDetection detection;
    detection.left = detect(leftImage, config);
    detection.right = detect(rightImage, config);
    return detection;
}

void CalibrationDetector::normalizeCornerOrder(
    std::vector<cv::Point2f>& corners,
    const PatternConfig& config)
{
    if (!config.valid() ||
        static_cast<int>(corners.size()) != config.cornerCount()) {
        return;
    }

    const int rows = config.rows;
    const int columns = config.columns;

    // findChessboardCorners returns a row-major grid but its first corner can
    // be any of the four physical outer corners depending on small perspective
    // differences. Pick the outer corner closest to the image top-left and
    // apply the matching grid symmetry (identity, horizontal/vertical flip or
    // 180-degree rotation). Both stereo views therefore assign index 0 and all
    // remaining indices to the same physical corners.
    const cv::Point2f candidates[4] = {
        corners[0],
        corners[columns - 1],
        corners[(rows - 1) * columns],
        corners[rows * columns - 1]
    };

    int best = 0;
    float bestSum = candidates[0].x + candidates[0].y;
    for (int i = 1; i < 4; ++i) {
        const float sum = candidates[i].x + candidates[i].y;
        if (sum < bestSum) {
            bestSum = sum;
            best = i;
        }
    }

    if (best == 0) {
        return;
    }

    std::vector<cv::Point2f> normalized(corners.size());
    for (int row = 0; row < rows; ++row) {
        for (int column = 0; column < columns; ++column) {
            int sourceRow = row;
            int sourceColumn = column;
            switch (best) {
            case 1: // Original top-right becomes (0, 0): flip horizontally.
                sourceColumn = columns - 1 - column;
                break;
            case 2: // Original bottom-left becomes (0, 0): flip vertically.
                sourceRow = rows - 1 - row;
                break;
            case 3: // Original bottom-right becomes (0, 0): rotate 180 degrees.
                sourceRow = rows - 1 - row;
                sourceColumn = columns - 1 - column;
                break;
            default:
                break;
            }
            normalized[row * columns + column] = corners[sourceRow * columns + sourceColumn];
        }
    }
    corners = std::move(normalized);
}
