#include "CalibrationStorage.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <ctime>
#include <exception>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <system_error>
#include <utility>

#include <opencv2/imgcodecs.hpp>

namespace {

constexpr int kFormatVersion = 1;

std::string sessionKindKey(CalibrationSessionKind kind)
{
    switch (kind) {
    case CalibrationSessionKind::QuickStereoRecalibration:
        return "quick_stereo_recalibration";
    case CalibrationSessionKind::Validation:
        return "validation";
    case CalibrationSessionKind::FullIntrinsic:
    default:
        return "full_intrinsic";
    }
}

CalibrationSessionKind parseSessionKind(const std::string& text)
{
    if (text == "quick_stereo_recalibration") {
        return CalibrationSessionKind::QuickStereoRecalibration;
    }
    if (text == "validation") {
        return CalibrationSessionKind::Validation;
    }
    // v0.2 sessions do not contain session_kind and are full calibration datasets.
    return CalibrationSessionKind::FullIntrinsic;
}

std::string sessionStatusKey(CalibrationSessionStatus status)
{
    switch (status) {
    case CalibrationSessionStatus::PendingExtrinsicCalibration:
        return "pending_extrinsic_calibration";
    case CalibrationSessionStatus::IntrinsicsCalibrated:
        return "intrinsics_calibrated";
    case CalibrationSessionStatus::ValidationDataset:
        return "validation_dataset";
    case CalibrationSessionStatus::ValidationPassed:
        return "validation_passed";
    case CalibrationSessionStatus::ValidationFailed:
        return "validation_failed";
    case CalibrationSessionStatus::Collecting:
    default:
        return "collecting";
    }
}

CalibrationSessionStatus defaultSessionStatus(CalibrationSessionKind kind)
{
    switch (kind) {
    case CalibrationSessionKind::QuickStereoRecalibration:
        return CalibrationSessionStatus::PendingExtrinsicCalibration;
    case CalibrationSessionKind::Validation:
        return CalibrationSessionStatus::ValidationDataset;
    case CalibrationSessionKind::FullIntrinsic:
    default:
        return CalibrationSessionStatus::Collecting;
    }
}

CalibrationSessionStatus parseSessionStatus(const std::string& text, CalibrationSessionKind kind)
{
    if (text == "collecting") {
        return CalibrationSessionStatus::Collecting;
    }
    if (text == "pending_extrinsic_calibration") {
        return CalibrationSessionStatus::PendingExtrinsicCalibration;
    }
    if (text == "intrinsics_calibrated") {
        return CalibrationSessionStatus::IntrinsicsCalibrated;
    }
    if (text == "validation_dataset") {
        return CalibrationSessionStatus::ValidationDataset;
    }
    if (text == "validation_passed") {
        return CalibrationSessionStatus::ValidationPassed;
    }
    if (text == "validation_failed") {
        return CalibrationSessionStatus::ValidationFailed;
    }
    return defaultSessionStatus(kind);
}

void readCameraIdentity(const cv::FileNode& node, CameraIdentity& identity)
{
    if (node.empty() || !node.isMap()) {
        return;
    }
    if (!node["device_id"].empty()) {
        node["device_id"] >> identity.deviceId;
    }
    if (!node["name"].empty()) {
        node["name"] >> identity.name;
    }
    if (!node["short_id"].empty()) {
        node["short_id"] >> identity.shortId;
    }
    if (!node["device_index"].empty()) {
        node["device_index"] >> identity.deviceIndex;
    }
    if (!node["backend"].empty()) {
        node["backend"] >> identity.backend;
    }
}

void writeCameraIdentity(cv::FileStorage& storage, const char* name, const CameraIdentity& identity)
{
    storage << name << "{";
    storage << "device_id" << identity.deviceId;
    storage << "name" << identity.name;
    storage << "short_id" << identity.shortId;
    storage << "device_index" << identity.deviceIndex;
    storage << "backend" << identity.backend;
    storage << "}";
}

void readCaptureConfiguration(const cv::FileNode& node, CaptureConfiguration& capture)
{
    if (node.empty() || !node.isMap()) {
        return;
    }
    if (!node["width"].empty()) {
        node["width"] >> capture.width;
    }
    if (!node["height"].empty()) {
        node["height"] >> capture.height;
    }
    if (!node["fps"].empty()) {
        node["fps"] >> capture.fps;
    }
    if (!node["fourcc"].empty()) {
        node["fourcc"] >> capture.fourcc;
    }
    if (!node["backend"].empty()) {
        node["backend"] >> capture.backend;
    }
}

void writeCaptureConfiguration(cv::FileStorage& storage, const char* name, const CaptureConfiguration& capture)
{
    storage << name << "{";
    storage << "width" << capture.width;
    storage << "height" << capture.height;
    storage << "fps" << capture.fps;
    storage << "fourcc" << capture.fourcc;
    storage << "backend" << capture.backend;
    storage << "}";
}

void readRigConfiguration(const cv::FileNode& node, RigConfiguration& rig)
{
    if (node.empty() || !node.isMap()) {
        return;
    }
    int hasBaseline = 0;
    int hasWorkingDistance = 0;
    if (!node["has_baseline"].empty()) {
        node["has_baseline"] >> hasBaseline;
    }
    if (!node["baseline_mm"].empty()) {
        node["baseline_mm"] >> rig.baselineMm;
    }
    if (!node["has_working_distance"].empty()) {
        node["has_working_distance"] >> hasWorkingDistance;
    }
    if (!node["working_distance_mm"].empty()) {
        node["working_distance_mm"] >> rig.workingDistanceMm;
    }
    if (!node["camera_positioning"].empty()) {
        node["camera_positioning"] >> rig.cameraPositioning;
    }
    if (!node["notes"].empty()) {
        node["notes"] >> rig.notes;
    }
    rig.hasBaseline = hasBaseline != 0;
    rig.hasWorkingDistance = hasWorkingDistance != 0;
}

void writeRigConfiguration(cv::FileStorage& storage, const char* name, const RigConfiguration& rig)
{
    storage << name << "{";
    storage << "has_baseline" << (rig.hasBaseline ? 1 : 0);
    storage << "baseline_mm" << rig.baselineMm;
    storage << "has_working_distance" << (rig.hasWorkingDistance ? 1 : 0);
    storage << "working_distance_mm" << rig.workingDistanceMm;
    storage << "camera_positioning" << rig.cameraPositioning;
    storage << "notes" << rig.notes;
    storage << "}";
}

void updateSampleCounts(CalibrationSessionInfo& info, const std::vector<CalibrationSample>& samples)
{
    info.sampleCount = samples.size();
    info.invalidCount = 0;
    info.excludedCount = 0;
    for (const CalibrationSample& sample : samples) {
        if (!sample.valid) {
            ++info.invalidCount;
        }
        if (sample.excluded) {
            ++info.excludedCount;
        }
    }
}

std::string utcTimestamp(std::chrono::system_clock::time_point timePoint)
{
    const std::time_t rawTime = std::chrono::system_clock::to_time_t(timePoint);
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

std::string sessionDirectoryName(std::chrono::system_clock::time_point timePoint)
{
    const std::time_t rawTime = std::chrono::system_clock::to_time_t(timePoint);
    std::tm utc{};
#ifdef _WIN32
    gmtime_s(&utc, &rawTime);
#else
    gmtime_r(&rawTime, &utc);
#endif

    char buffer[32] = {};
    std::strftime(buffer, sizeof(buffer), "session_%Y%m%d-%H%M%S", &utc);
    return std::string(buffer);
}

void removeFileQuietly(const std::filesystem::path& path)
{
    std::error_code error;
    std::filesystem::remove(path, error);
}

bool writeBytes(const std::filesystem::path& path, const std::vector<unsigned char>& bytes)
{
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (!output) {
        return false;
    }

    output.write(
        reinterpret_cast<const char*>(bytes.data()),
        static_cast<std::streamsize>(bytes.size()));
    output.close();
    return static_cast<bool>(output);
}

bool replaceFile(
    const std::filesystem::path& temporary,
    const std::filesystem::path& target,
    std::string& error)
{
    std::error_code filesystemError;
    const std::filesystem::path backup = target.string() + ".bak";

    const bool targetExists = std::filesystem::exists(target, filesystemError);
    if (filesystemError) {
        error = "Could not inspect " + target.string() + ": " + filesystemError.message();
        return false;
    }

    if (targetExists) {
        removeFileQuietly(backup);
        filesystemError.clear();
        std::filesystem::rename(target, backup, filesystemError);
        if (filesystemError) {
            error = "Could not replace " + target.string() + ": " + filesystemError.message();
            return false;
        }
    }

    filesystemError.clear();
    std::filesystem::rename(temporary, target, filesystemError);
    if (filesystemError) {
        if (targetExists) {
            std::error_code restoreError;
            std::filesystem::rename(backup, target, restoreError);
        }
        error = "Could not write " + target.string() + ": " + filesystemError.message();
        return false;
    }

    if (targetExists) {
        removeFileQuietly(backup);
    }
    return true;
}

bool relativeSessionPath(
    const std::filesystem::path& sessionDirectory,
    const std::string& relative,
    std::filesystem::path& result)
{
    if (relative.empty()) {
        return false;
    }

    const std::filesystem::path relativePath(relative);
    if (relativePath.is_absolute()) {
        return false;
    }

    for (const auto& component : relativePath) {
        if (component == "..") {
            return false;
        }
    }

    result = sessionDirectory / relativePath;
    return true;
}

bool readCorners(const cv::FileNode& node, std::vector<cv::Point2f>& corners, std::string& error)
{
    corners.clear();
    if (node.empty()) {
        error = "Missing corner matrix.";
        return false;
    }

    try {
        cv::Mat matrix;
        node >> matrix;
        if (matrix.empty() || matrix.channels() != 2) {
            error = "Corner matrix is empty or has an unexpected channel count.";
            return false;
        }

        cv::Mat converted;
        if (matrix.type() != CV_32FC2) {
            matrix.convertTo(converted, CV_32F);
            matrix = converted;
        }
        if (!matrix.isContinuous()) {
            matrix = matrix.clone();
        }

        const std::size_t count = static_cast<std::size_t>(matrix.total());
        corners.resize(count);
        if (count > 0) {
            std::memcpy(corners.data(), matrix.data, count * sizeof(cv::Point2f));
        }
        return true;
    } catch (const cv::Exception& exception) {
        error = std::string("Could not read corner matrix: ") + exception.what();
        return false;
    }
}

cv::Mat cornersToMat(const std::vector<cv::Point2f>& corners)
{
    cv::Mat matrix(static_cast<int>(corners.size()), 1, CV_32FC2);
    if (!corners.empty()) {
        std::memcpy(matrix.data, corners.data(), corners.size() * sizeof(cv::Point2f));
    }
    return matrix;
}

bool validateCorners(
    const std::vector<cv::Point2f>& corners,
    const PatternConfig& pattern,
    int width,
    int height,
    const char* side,
    std::string& error)
{
    if (static_cast<int>(corners.size()) != pattern.cornerCount()) {
        std::ostringstream message;
        message << side << " has " << corners.size()
                << " corners; expected " << pattern.cornerCount() << '.';
        error = message.str();
        return false;
    }
    if (width <= 0 || height <= 0) {
        error = std::string(side) + " image dimensions are invalid.";
        return false;
    }

    for (const cv::Point2f& point : corners) {
        if (!std::isfinite(point.x) || !std::isfinite(point.y) ||
            point.x < -1.0f || point.y < -1.0f ||
            point.x > static_cast<float>(width) + 1.0f ||
            point.y > static_cast<float>(height) + 1.0f) {
            error = std::string(side) + " contains an invalid corner coordinate.";
            return false;
        }
    }
    return true;
}

bool numericStem(const std::filesystem::path& path, std::uint32_t& id)
{
    const std::string stem = path.stem().string();
    if (stem.empty() ||
        !std::all_of(stem.begin(), stem.end(), [](unsigned char c) { return std::isdigit(c) != 0; })) {
        return false;
    }
    try {
        const unsigned long value = std::stoul(stem);
        if (value > std::numeric_limits<std::uint32_t>::max()) {
            return false;
        }
        id = static_cast<std::uint32_t>(value);
        return true;
    } catch (const std::exception&) {
        return false;
    }
}

bool validateSample(
    CalibrationSample& sample,
    const CalibrationSessionInfo& info,
    const std::filesystem::path& sessionDirectory,
    bool decodeImages)
{
    sample.valid = true;
    sample.validationError.clear();

    auto fail = [&sample](std::string message) {
        sample.valid = false;
        sample.validationError = std::move(message);
        return false;
    };

    if (sample.id == 0) {
        return fail("Sample identifier is missing.");
    }
    if (sample.leftWidth <= 0 || sample.leftHeight <= 0 ||
        sample.rightWidth <= 0 || sample.rightHeight <= 0) {
        return fail("Image dimensions are missing or invalid.");
    }

    std::string cornerError;
    if (!validateCorners(sample.leftCorners, info.pattern, sample.leftWidth, sample.leftHeight, "Left", cornerError)) {
        return fail(cornerError);
    }
    if (!validateCorners(sample.rightCorners, info.pattern, sample.rightWidth, sample.rightHeight, "Right", cornerError)) {
        return fail(cornerError);
    }

    std::filesystem::path leftFile;
    std::filesystem::path rightFile;
    if (!relativeSessionPath(sessionDirectory, sample.leftPath, leftFile) ||
        !relativeSessionPath(sessionDirectory, sample.rightPath, rightFile)) {
        return fail("Image path is missing or invalid.");
    }

    auto checkImage = [&](const std::filesystem::path& file, const char* side, int width, int height) -> bool {
        std::error_code error;
        if (!std::filesystem::is_regular_file(file, error) || error) {
            return fail(std::string(side) + " image file is missing: " + file.filename().string());
        }
        std::error_code sizeError;
        const std::uintmax_t size = std::filesystem::file_size(file, sizeError);
        if (sizeError || size == 0) {
            return fail(std::string(side) + " image file is empty or unreadable.");
        }

        if (decodeImages) {
            cv::Mat image;
            try {
                image = cv::imread(file.string(), cv::IMREAD_UNCHANGED);
            } catch (const cv::Exception&) {
                return fail(std::string(side) + " image could not be decoded.");
            }
            if (image.empty()) {
                return fail(std::string(side) + " image could not be decoded.");
            }
            if (image.cols != width || image.rows != height) {
                return fail(std::string(side) + " image dimensions do not match the stored metadata.");
            }
        }
        return true;
    };

    if (!checkImage(leftFile, "Left", sample.leftWidth, sample.leftHeight)) {
        return false;
    }
    if (!checkImage(rightFile, "Right", sample.rightWidth, sample.rightHeight)) {
        return false;
    }

    return true;
}

} // namespace

CalibrationStorage::CalibrationStorage(std::filesystem::path root)
    : root_(std::move(root))
{
}

bool CalibrationStorage::initialize(std::string& error)
{
    initialized_ = false;
    try {
        std::error_code filesystemError;
        std::filesystem::create_directories(root_, filesystemError);
        if (filesystemError) {
            error = "Could not create calibration root " + root_.string() + ": " + filesystemError.message();
            return false;
        }
        initialized_ = true;
        return true;
    } catch (const std::filesystem::filesystem_error& exception) {
        error = std::string("Filesystem error while preparing calibration storage: ") + exception.what();
        return false;
    }
}

std::vector<CalibrationSessionInfo> CalibrationStorage::listSessions() const
{
    std::vector<CalibrationSessionInfo> sessions;
    if (!initialized_) {
        return sessions;
    }

    std::error_code iteratorError;
    std::filesystem::directory_iterator iterator(root_, iteratorError);
    if (iteratorError) {
        return sessions;
    }

    for (const auto& entry : iterator) {
        std::error_code entryError;
        if (!entry.is_directory(entryError) || entryError) {
            continue;
        }

        const std::filesystem::path sessionFile = entry.path() / sessionFileName();
        std::error_code existsError;
        if (!std::filesystem::is_regular_file(sessionFile, existsError) || existsError) {
            continue;
        }

        CalibrationSessionInfo info;
        std::vector<CalibrationSample> samples;
        std::string error;
        if (parseSession(entry.path(), info, samples, false, error)) {
            sessions.push_back(std::move(info));
        }
    }

    std::sort(sessions.begin(), sessions.end(), [](const CalibrationSessionInfo& a, const CalibrationSessionInfo& b) {
        return a.name < b.name;
    });
    return sessions;
}

bool CalibrationStorage::createSession(
    const PatternConfig& pattern,
    CalibrationSessionInfo& created,
    std::string& error)
{
    return createSession(pattern, CalibrationSessionOptions{}, created, error);
}

bool CalibrationStorage::createSession(
    const PatternConfig& pattern,
    const CalibrationSessionOptions& options,
    CalibrationSessionInfo& created,
    std::string& error)
{
    if (!initialized_) {
        error = "Calibration storage is not initialized.";
        return false;
    }
    if (!pattern.valid()) {
        error = "Invalid pattern configuration.";
        return false;
    }
    if (!options.leftProfileId.empty() &&
        options.leftProfileId == options.rightProfileId) {
        error = "Left and right camera profiles must be different.";
        return false;
    }

    try {
        const auto now = std::chrono::system_clock::now();
        const std::string baseName = sessionDirectoryName(now);

        std::filesystem::path directory;
        bool foundUnique = false;
        for (int suffix = 1; suffix < 1000; ++suffix) {
            std::string candidate = baseName;
            if (suffix > 1) {
                candidate += "_" + std::to_string(suffix);
            }
            directory = root_ / candidate;
            std::error_code existsError;
            const bool exists = std::filesystem::exists(directory, existsError);
            if (!exists && !existsError) {
                foundUnique = true;
                break;
            }
        }
        if (!foundUnique) {
            error = "Could not allocate a unique calibration session directory.";
            return false;
        }

        std::error_code createError;
        std::filesystem::create_directories(directory / "left", createError);
        if (createError) {
            error = "Could not create session directory: " + createError.message();
            return false;
        }
        createError.clear();
        std::filesystem::create_directories(directory / "right", createError);
        if (createError) {
            error = "Could not create session directory: " + createError.message();
            return false;
        }

        CalibrationSessionInfo info;
        info.directory = directory;
        info.name = directory.filename().generic_string();
        info.createdAtUtc = utcTimestamp(now);
        info.pattern = pattern;
        info.kind = options.kind;
        info.status = defaultSessionStatus(options.kind);
        info.leftCamera = options.leftCamera;
        info.rightCamera = options.rightCamera;
        info.leftCapture = options.leftCapture;
        info.rightCapture = options.rightCapture;
        info.leftProfileId = options.leftProfileId;
        info.rightProfileId = options.rightProfileId;
        info.rig = options.rig;
        updateSampleCounts(info, {});

        if (!writeSession(directory, info, {}, error)) {
            std::error_code cleanupError;
            std::filesystem::remove_all(directory, cleanupError);
            return false;
        }

        created = std::move(info);
        return true;
    } catch (const std::filesystem::filesystem_error& exception) {
        error = std::string("Filesystem error while creating a calibration session: ") + exception.what();
        return false;
    } catch (const std::exception& exception) {
        error = std::string("Unexpected error while creating a calibration session: ") + exception.what();
        return false;
    }
}

bool CalibrationStorage::updateSessionInfo(
    const CalibrationSessionInfo& info,
    std::string& error) const
{
    try {
        CalibrationSessionInfo existing;
        std::vector<CalibrationSample> samples;
        if (!parseSession(info.directory, existing, samples, false, error)) {
            return false;
        }
        if (existing.pattern != info.pattern) {
            error = "Cannot change the pattern configuration of an existing calibration session.";
            return false;
        }

        CalibrationSessionInfo updated = info;
        if (updated.name.empty()) {
            updated.name = info.directory.filename().generic_string();
        }
        if (updated.createdAtUtc.empty()) {
            updated.createdAtUtc = existing.createdAtUtc;
        }
        updateSampleCounts(updated, samples);
        return writeSession(info.directory, updated, samples, error);
    } catch (const std::filesystem::filesystem_error& exception) {
        error = std::string("Filesystem error while updating calibration session metadata: ") + exception.what();
        return false;
    } catch (const std::exception& exception) {
        error = std::string("Unexpected error while updating calibration session metadata: ") + exception.what();
        return false;
    }
}

bool CalibrationStorage::setSampleExcluded(
    const std::filesystem::path& sessionDirectory,
    std::uint32_t sampleId,
    bool excluded,
    std::string& error) const
{
    try {
        CalibrationSessionInfo info;
        std::vector<CalibrationSample> samples;
        if (!parseSession(sessionDirectory, info, samples, false, error)) {
            return false;
        }

        const auto found = std::find_if(
            samples.begin(),
            samples.end(),
            [sampleId](const CalibrationSample& sample) { return sample.id == sampleId; });
        if (found == samples.end()) {
            error = "Calibration sample " + formatId(sampleId) + " was not found.";
            return false;
        }
        if (!found->valid) {
            error = "Only valid calibration samples can be included or excluded.";
            return false;
        }

        found->excluded = excluded;
        updateSampleCounts(info, samples);
        return writeSession(sessionDirectory, info, samples, error);
    } catch (const std::filesystem::filesystem_error& exception) {
        error = std::string("Filesystem error while updating sample inclusion: ") + exception.what();
        return false;
    } catch (const std::exception& exception) {
        error = std::string("Unexpected error while updating sample inclusion: ") + exception.what();
        return false;
    }
}

bool CalibrationStorage::openSession(
    const std::filesystem::path& directory,
    CalibrationSessionInfo& info,
    std::vector<CalibrationSample>& samples,
    std::string& error) const
{
    return parseSession(directory, info, samples, true, error);
}

bool CalibrationStorage::saveSample(
    const std::filesystem::path& sessionDirectory,
    const CalibrationSaveInput& input,
    CalibrationSample& saved,
    std::string& error) const
{
    if (!input.pattern.valid()) {
        error = "Invalid pattern configuration.";
        return false;
    }
    if (input.left.empty() || input.right.empty()) {
        error = "Cannot store an empty calibration pair.";
        return false;
    }

    std::string cornerError;
    if (!validateCorners(input.leftCorners, input.pattern, input.left.cols, input.left.rows, "Left", cornerError) ||
        !validateCorners(input.rightCorners, input.pattern, input.right.cols, input.right.rows, "Right", cornerError)) {
        error = "Complete subpixel corner sets are required for both images: " + cornerError;
        return false;
    }

    try {
        CalibrationSessionInfo info;
        std::vector<CalibrationSample> samples;
        if (!parseSession(sessionDirectory, info, samples, false, error)) {
            return false;
        }
        if (info.pattern != input.pattern) {
            error = "Pattern configuration does not match the active calibration session.";
            return false;
        }
        for (const CalibrationSample& existing : samples) {
            if (!existing.valid) {
                continue;
            }
            const bool sameLeft = existing.leftWidth == input.left.cols &&
                existing.leftHeight == input.left.rows;
            const bool sameRight = existing.rightWidth == input.right.cols &&
                existing.rightHeight == input.right.rows;
            if (!sameLeft || !sameRight) {
                std::ostringstream message;
                message << "Sample resolution (left " << input.left.cols << " x " << input.left.rows
                        << ", right " << input.right.cols << " x " << input.right.rows
                        << ") does not match the active session's camera configuration (left "
                        << existing.leftWidth << " x " << existing.leftHeight << ", right "
                        << existing.rightWidth << " x " << existing.rightHeight
                        << "). Create a new session for a different camera configuration.";
                error = message.str();
                return false;
            }
        }

        std::vector<unsigned char> leftBytes;
        std::vector<unsigned char> rightBytes;
        try {
            if (!cv::imencode(".png", input.left, leftBytes)) {
                error = "OpenCV could not encode the left image as PNG.";
                return false;
            }
            if (!cv::imencode(".png", input.right, rightBytes)) {
                error = "OpenCV could not encode the right image as PNG.";
                return false;
            }
        } catch (const cv::Exception& exception) {
            error = std::string("Image encoding failed: ") + exception.what();
            return false;
        }

        std::uint32_t maxId = 0;
        for (const CalibrationSample& sample : samples) {
            maxId = std::max(maxId, sample.id);
        }
        auto inspectDirectory = [&maxId](const std::filesystem::path& directory) {
            std::error_code errorCode;
            std::filesystem::directory_iterator iterator(directory, errorCode);
            if (errorCode) {
                return;
            }
            for (const auto& entry : iterator) {
                std::error_code entryError;
                if (!entry.is_regular_file(entryError) || entryError) {
                    continue;
                }
                std::uint32_t id = 0;
                if (numericStem(entry.path(), id)) {
                    maxId = std::max(maxId, id);
                }
            }
        };
        inspectDirectory(sessionDirectory / "left");
        inspectDirectory(sessionDirectory / "right");

        if (maxId == std::numeric_limits<std::uint32_t>::max()) {
            error = "Could not allocate a calibration sample identifier.";
            return false;
        }
        const std::uint32_t id = maxId + 1;
        const std::string idText = formatId(id);
        const std::string fileName = idText + ".png";

        const std::filesystem::path leftRelative = std::filesystem::path("left") / fileName;
        const std::filesystem::path rightRelative = std::filesystem::path("right") / fileName;
        const std::filesystem::path leftPath = sessionDirectory / leftRelative;
        const std::filesystem::path rightPath = sessionDirectory / rightRelative;

        std::error_code existsError;
        if (std::filesystem::exists(leftPath, existsError) ||
            std::filesystem::exists(rightPath, existsError)) {
            error = "Refusing to overwrite existing calibration images for id " + idText + '.';
            return false;
        }

        auto capturedAt = input.capturedAt;
        if (capturedAt.time_since_epoch().count() == 0) {
            capturedAt = std::chrono::system_clock::now();
        }

        CalibrationSample sample;
        sample.id = id;
        sample.capturedAtUtc = utcTimestamp(capturedAt);
        sample.leftPath = leftRelative.generic_string();
        sample.rightPath = rightRelative.generic_string();
        sample.leftWidth = input.left.cols;
        sample.leftHeight = input.left.rows;
        sample.rightWidth = input.right.cols;
        sample.rightHeight = input.right.rows;
        sample.leftCorners = input.leftCorners;
        sample.rightCorners = input.rightCorners;
        sample.valid = true;

        if (!writeBytes(leftPath, leftBytes)) {
            removeFileQuietly(leftPath);
            error = "Could not write " + sample.leftPath + '.';
            return false;
        }
        if (!writeBytes(rightPath, rightBytes)) {
            removeFileQuietly(leftPath);
            removeFileQuietly(rightPath);
            error = "Could not write " + sample.rightPath + '.';
            return false;
        }

        samples.push_back(sample);
        updateSampleCounts(info, samples);

        if (!writeSession(sessionDirectory, info, samples, error)) {
            removeFileQuietly(leftPath);
            removeFileQuietly(rightPath);
            return false;
        }

        saved = std::move(sample);
        return true;
    } catch (const std::filesystem::filesystem_error& exception) {
        error = std::string("Filesystem error while storing a calibration sample: ") + exception.what();
        return false;
    } catch (const std::exception& exception) {
        error = std::string("Unexpected error while storing a calibration sample: ") + exception.what();
        return false;
    }
}

bool CalibrationStorage::deleteSample(
    const std::filesystem::path& sessionDirectory,
    std::uint32_t sampleId,
    std::string& error) const
{
    try {
        CalibrationSessionInfo info;
        std::vector<CalibrationSample> samples;
        if (!parseSession(sessionDirectory, info, samples, false, error)) {
            return false;
        }

        const auto found = std::find_if(
            samples.begin(),
            samples.end(),
            [sampleId](const CalibrationSample& sample) { return sample.id == sampleId; });
        if (found == samples.end()) {
            error = "Calibration sample " + formatId(sampleId) + " was not found.";
            return false;
        }

        const CalibrationSample removed = *found;
        samples.erase(found);
        updateSampleCounts(info, samples);

        if (!writeSession(sessionDirectory, info, samples, error)) {
            return false;
        }

        std::filesystem::path leftFile;
        std::filesystem::path rightFile;
        if (relativeSessionPath(sessionDirectory, removed.leftPath, leftFile)) {
            removeFileQuietly(leftFile);
        }
        if (relativeSessionPath(sessionDirectory, removed.rightPath, rightFile)) {
            removeFileQuietly(rightFile);
        }
        return true;
    } catch (const std::filesystem::filesystem_error& exception) {
        error = std::string("Filesystem error while deleting a calibration sample: ") + exception.what();
        return false;
    } catch (const std::exception& exception) {
        error = std::string("Unexpected error while deleting a calibration sample: ") + exception.what();
        return false;
    }
}

std::string CalibrationStorage::formatId(std::uint32_t id)
{
    std::ostringstream stream;
    stream << std::setw(6) << std::setfill('0') << id;
    return stream.str();
}

const char* CalibrationStorage::sessionKindText(CalibrationSessionKind kind)
{
    switch (kind) {
    case CalibrationSessionKind::QuickStereoRecalibration:
        return "Quick stereo recalibration dataset";
    case CalibrationSessionKind::Validation:
        return "Validation dataset";
    case CalibrationSessionKind::FullIntrinsic:
    default:
        return "Full intrinsic calibration dataset";
    }
}

const char* CalibrationStorage::sessionStatusText(CalibrationSessionStatus status)
{
    switch (status) {
    case CalibrationSessionStatus::PendingExtrinsicCalibration:
        return "Pending extrinsic calibration (v0.4)";
    case CalibrationSessionStatus::IntrinsicsCalibrated:
        return "Intrinsic calibration completed";
    case CalibrationSessionStatus::ValidationDataset:
        return "Validation dataset";
    case CalibrationSessionStatus::ValidationPassed:
        return "Validation passed";
    case CalibrationSessionStatus::ValidationFailed:
        return "Validation failed";
    case CalibrationSessionStatus::Collecting:
    default:
        return "Collecting samples";
    }
}

bool CalibrationStorage::parseSession(
    const std::filesystem::path& directory,
    CalibrationSessionInfo& info,
    std::vector<CalibrationSample>& samples,
    bool decodeImages,
    std::string& error) const
{
    samples.clear();

    const std::filesystem::path sessionFile = directory / sessionFileName();
    std::error_code existsError;
    if (!std::filesystem::is_regular_file(sessionFile, existsError) || existsError) {
        error = "Calibration session file is missing: " + sessionFile.string();
        return false;
    }

    try {
        cv::FileStorage storage(sessionFile.string(), cv::FileStorage::READ);
        if (!storage.isOpened()) {
            error = "Could not open calibration session file: " + sessionFile.string();
            return false;
        }

        int version = 0;
        cv::FileNode versionNode = storage["format_version"];
        if (versionNode.empty()) {
            error = "Calibration session file has no format version.";
            return false;
        }
        versionNode >> version;
        if (version != kFormatVersion) {
            error = "Unsupported calibration session format version.";
            return false;
        }

        cv::FileNode patternNode = storage["pattern"];
        PatternConfig pattern;
        if (patternNode.empty()) {
            error = "Calibration session file has no pattern configuration.";
            return false;
        }
        patternNode["columns"] >> pattern.columns;
        patternNode["rows"] >> pattern.rows;
        patternNode["square_size_mm"] >> pattern.squareSizeMm;
        if (!pattern.valid()) {
            error = "Calibration session contains an invalid pattern configuration.";
            return false;
        }

        info = CalibrationSessionInfo{};
        info.directory = directory;
        info.name = directory.filename().generic_string();
        info.pattern = pattern;

        cv::FileNode createdAtNode = storage["created_at_utc"];
        if (!createdAtNode.empty()) {
            createdAtNode >> info.createdAtUtc;
        }
        if (info.createdAtUtc.empty()) {
            info.createdAtUtc = "-";
        }

        std::string kindText;
        if (!storage["session_kind"].empty()) {
            storage["session_kind"] >> kindText;
        }
        info.kind = parseSessionKind(kindText);

        std::string statusText;
        if (!storage["status"].empty()) {
            storage["status"] >> statusText;
        }
        info.status = parseSessionStatus(statusText, info.kind);

        if (!storage["left_profile_id"].empty()) {
            storage["left_profile_id"] >> info.leftProfileId;
        }
        if (!storage["right_profile_id"].empty()) {
            storage["right_profile_id"] >> info.rightProfileId;
        }

        // Optional v0.3 metadata; v0.2 sessions leave these fields empty/default.
        readCameraIdentity(storage["left_camera"], info.leftCamera);
        readCameraIdentity(storage["right_camera"], info.rightCamera);
        readCaptureConfiguration(storage["left_capture"], info.leftCapture);
        readCaptureConfiguration(storage["right_capture"], info.rightCapture);
        readRigConfiguration(storage["rig"], info.rig);

        cv::FileNode samplesNode = storage["samples"];
        if (!samplesNode.empty()) {
            if (!samplesNode.isSeq()) {
                error = "Calibration session samples node is not a sequence.";
                return false;
            }

            for (const cv::FileNode& sampleNode : samplesNode) {
                CalibrationSample sample;
                bool hasId = false;
                try {
                    cv::FileNode idNode = sampleNode["id"];
                    if (!idNode.empty()) {
                        int idValue = 0;
                        idNode >> idValue;
                        if (idValue > 0) {
                            sample.id = static_cast<std::uint32_t>(idValue);
                            hasId = true;
                        }
                    }
                } catch (const cv::Exception&) {
                    hasId = false;
                }
                if (!hasId) {
                    continue;
                }

                bool parseOk = true;
                std::string parseError;
                try {
                    if (!sampleNode["captured_at_utc"].empty()) {
                        sampleNode["captured_at_utc"] >> sample.capturedAtUtc;
                    }
                    if (!sampleNode["left_image"].empty()) {
                        sampleNode["left_image"] >> sample.leftPath;
                    }
                    if (!sampleNode["right_image"].empty()) {
                        sampleNode["right_image"] >> sample.rightPath;
                    }
                    if (!sampleNode["left_width"].empty()) {
                        sampleNode["left_width"] >> sample.leftWidth;
                    }
                    if (!sampleNode["left_height"].empty()) {
                        sampleNode["left_height"] >> sample.leftHeight;
                    }
                    if (!sampleNode["right_width"].empty()) {
                        sampleNode["right_width"] >> sample.rightWidth;
                    }
                    if (!sampleNode["right_height"].empty()) {
                        sampleNode["right_height"] >> sample.rightHeight;
                    }
                } catch (const cv::Exception& exception) {
                    parseOk = false;
                    parseError = std::string("Could not read sample metadata: ") + exception.what();
                }

                if (parseOk) {
                    std::string leftError;
                    std::string rightError;
                    if (!readCorners(sampleNode["left_corners"], sample.leftCorners, leftError)) {
                        parseOk = false;
                        parseError = "Left: " + leftError;
                    } else if (!readCorners(sampleNode["right_corners"], sample.rightCorners, rightError)) {
                        parseOk = false;
                        parseError = "Right: " + rightError;
                    }
                }

                if (!parseOk) {
                    sample.valid = false;
                    sample.validationError = parseError;
                } else {
                    validateSample(sample, info, directory, decodeImages);
                }

                int excludedValue = 0;
                if (!sampleNode["excluded"].empty()) {
                    sampleNode["excluded"] >> excludedValue;
                }
                sample.excluded = excludedValue != 0;

                samples.push_back(std::move(sample));
            }
        }

        updateSampleCounts(info, samples);

        std::sort(samples.begin(), samples.end(), [](const CalibrationSample& a, const CalibrationSample& b) {
            return a.id < b.id;
        });
        return true;
    } catch (const cv::Exception& exception) {
        error = std::string("OpenCV could not read the calibration session: ") + exception.what();
        return false;
    } catch (const std::exception& exception) {
        error = std::string("Could not read the calibration session: ") + exception.what();
        return false;
    }
}

bool CalibrationStorage::writeSession(
    const std::filesystem::path& directory,
    const CalibrationSessionInfo& info,
    const std::vector<CalibrationSample>& samples,
    std::string& error) const
{
    const std::filesystem::path target = directory / sessionFileName();
    const std::filesystem::path temporary = directory / "calibration.tmp.yml";

    try {
        removeFileQuietly(temporary);

        cv::FileStorage storage(
            temporary.string(),
            cv::FileStorage::WRITE | cv::FileStorage::FORMAT_YAML);
        if (!storage.isOpened()) {
            error = "Could not open temporary calibration session file for writing.";
            return false;
        }

        storage << "format_version" << kFormatVersion;
        storage << "created_at_utc" << info.createdAtUtc;
        storage << "pattern" << "{";
        storage << "columns" << info.pattern.columns;
        storage << "rows" << info.pattern.rows;
        storage << "square_size_mm" << info.pattern.squareSizeMm;
        storage << "unit" << "mm";
        storage << "}";

        storage << "session_kind" << sessionKindKey(info.kind);
        storage << "status" << sessionStatusKey(info.status);
        storage << "left_profile_id" << info.leftProfileId;
        storage << "right_profile_id" << info.rightProfileId;
        writeCameraIdentity(storage, "left_camera", info.leftCamera);
        writeCameraIdentity(storage, "right_camera", info.rightCamera);
        writeCaptureConfiguration(storage, "left_capture", info.leftCapture);
        writeCaptureConfiguration(storage, "right_capture", info.rightCapture);
        writeRigConfiguration(storage, "rig", info.rig);

        storage << "samples" << "[";
        for (const CalibrationSample& sample : samples) {
            storage << "{";
            storage << "id" << static_cast<int>(sample.id);
            storage << "captured_at_utc" << sample.capturedAtUtc;
            storage << "left_image" << sample.leftPath;
            storage << "right_image" << sample.rightPath;
            storage << "left_width" << sample.leftWidth;
            storage << "left_height" << sample.leftHeight;
            storage << "right_width" << sample.rightWidth;
            storage << "right_height" << sample.rightHeight;
            storage << "excluded" << (sample.excluded ? 1 : 0);
            if (!sample.leftCorners.empty()) {
                storage << "left_corners" << cornersToMat(sample.leftCorners);
            }
            if (!sample.rightCorners.empty()) {
                storage << "right_corners" << cornersToMat(sample.rightCorners);
            }
            storage << "}";
        }
        storage << "]";

        storage.release();
    } catch (const cv::Exception& exception) {
        removeFileQuietly(temporary);
        error = std::string("Could not serialize calibration session YAML: ") + exception.what();
        return false;
    }

    std::error_code sizeError;
    const std::uintmax_t size = std::filesystem::file_size(temporary, sizeError);
    if (sizeError || size == 0) {
        removeFileQuietly(temporary);
        error = "Temporary calibration session file was not written correctly.";
        return false;
    }

    if (!replaceFile(temporary, target, error)) {
        removeFileQuietly(temporary);
        return false;
    }
    return true;
}
