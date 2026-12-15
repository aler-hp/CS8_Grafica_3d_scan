#include "CameraProfiles.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <system_error>
#include <utility>

namespace {

constexpr int kProfileFormatVersion = 1;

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

void removeFileQuietly(const std::filesystem::path& path)
{
    std::error_code error;
    std::filesystem::remove(path, error);
}

bool isValidProfileId(const std::string& id)
{
    if (id.empty() || id == "." || id == "..") {
        return false;
    }
    return std::all_of(id.begin(), id.end(), [](unsigned char c) {
        return std::isalnum(c) != 0 || c == '_' || c == '-';
    });
}

bool normalizeCameraMatrix(const cv::Mat& input, cv::Mat& output)
{
    if (input.empty()) {
        return false;
    }
    cv::Mat matrix = input;
    if (matrix.type() != CV_64F) {
        matrix.convertTo(matrix, CV_64F);
    }
    if (matrix.rows != 3 || matrix.cols != 3 || matrix.channels() != 1 ||
        !cv::checkRange(matrix)) {
        return false;
    }
    output = matrix.clone();
    return true;
}

bool normalizeDistortion(const cv::Mat& input, cv::Mat& output)
{
    if (input.empty()) {
        return false;
    }
    cv::Mat matrix = input;
    if (matrix.type() != CV_64F) {
        matrix.convertTo(matrix, CV_64F);
    }
    if (matrix.channels() != 1 || matrix.total() < 4 || !cv::checkRange(matrix)) {
        return false;
    }
    output = matrix.reshape(1, 1).clone();
    return true;
}

bool structurallyValid(const CameraProfile& profile)
{
    if (profile.imageWidth <= 0 || profile.imageHeight <= 0 || !profile.pattern.valid()) {
        return false;
    }
    if (profile.cameraMatrix.rows != 3 || profile.cameraMatrix.cols != 3 ||
        profile.cameraMatrix.type() != CV_64F || !cv::checkRange(profile.cameraMatrix)) {
        return false;
    }
    if (profile.cameraMatrix.at<double>(0, 0) <= 0.0 ||
        profile.cameraMatrix.at<double>(1, 1) <= 0.0) {
        return false;
    }
    if (profile.distortionCoefficients.empty() ||
        profile.distortionCoefficients.total() < 4 ||
        profile.distortionCoefficients.type() != CV_64F ||
        !cv::checkRange(profile.distortionCoefficients)) {
        return false;
    }
    return std::isfinite(profile.rmsError) &&
        std::isfinite(profile.meanError) &&
        std::isfinite(profile.maxError);
}

std::string validationStatusKey(ProfileValidationStatus status)
{
    switch (status) {
    case ProfileValidationStatus::Validated:
        return "validated";
    case ProfileValidationStatus::Failed:
        return "failed";
    case ProfileValidationStatus::Invalidated:
        return "invalidated";
    case ProfileValidationStatus::Unvalidated:
    default:
        return "unvalidated";
    }
}

ProfileValidationStatus parseValidationStatus(const std::string& text)
{
    if (text == "validated") {
        return ProfileValidationStatus::Validated;
    }
    if (text == "failed") {
        return ProfileValidationStatus::Failed;
    }
    if (text == "invalidated") {
        return ProfileValidationStatus::Invalidated;
    }
    return ProfileValidationStatus::Unvalidated;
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

std::vector<std::uint32_t> readIdSequence(const cv::FileNode& node)
{
    std::vector<std::uint32_t> ids;
    if (node.empty() || !node.isSeq()) {
        return ids;
    }
    for (const cv::FileNode& entry : node) {
        int value = 0;
        entry >> value;
        if (value > 0) {
            ids.push_back(static_cast<std::uint32_t>(value));
        }
    }
    return ids;
}

void writeIdSequence(cv::FileStorage& storage, const char* name, const std::vector<std::uint32_t>& ids)
{
    storage << name << "[";
    for (const std::uint32_t id : ids) {
        storage << static_cast<int>(id);
    }
    storage << "]";
}

} // namespace

const char* profileValidationStatusText(ProfileValidationStatus status)
{
    switch (status) {
    case ProfileValidationStatus::Validated:
        return "Validated";
    case ProfileValidationStatus::Failed:
        return "Validation failed";
    case ProfileValidationStatus::Invalidated:
        return "Invalidated";
    case ProfileValidationStatus::Unvalidated:
    default:
        return "Unvalidated";
    }
}

bool CameraProfile::intrinsicsValid() const
{
    if (validationStatus == ProfileValidationStatus::Invalidated ||
        validationStatus == ProfileValidationStatus::Failed) {
        return false;
    }
    return structurallyValid(*this);
}

bool CameraProfile::usable() const
{
    return intrinsicsValid();
}

ProfileCompatibility checkProfileCompatibility(
    const CameraProfile& profile,
    const CameraIdentity& currentIdentity,
    int expectedWidth,
    int expectedHeight,
    bool configurationConfirmed)
{
    ProfileCompatibility result;
    result.intrinsicsUsable = profile.intrinsicsValid();
    if (!result.intrinsicsUsable) {
        result.issues.push_back(
            "Profile is invalidated, failed validation, or contains invalid intrinsic parameters.");
    }

    const bool profileHasId = !profile.hardware.deviceId.empty();
    const bool currentHasId = !currentIdentity.deviceId.empty();
    if (profileHasId && currentHasId) {
        result.hardwareIdentityMatches = profile.hardware.deviceId == currentIdentity.deviceId;
        if (!result.hardwareIdentityMatches) {
            result.issues.push_back(
                "Hardware identity does not match the current camera; the camera may have been replaced.");
        }
    } else {
        result.hardwareIdentityMissing = true;
    }

    if (expectedWidth > 0 && expectedHeight > 0) {
        result.resolutionMatches =
            profile.imageWidth == expectedWidth && profile.imageHeight == expectedHeight;
        if (!result.resolutionMatches) {
            std::ostringstream message;
            message << "Profile resolution " << profile.imageWidth << " x " << profile.imageHeight
                    << " does not match the current image resolution " << expectedWidth << " x "
                    << expectedHeight << '.';
            result.issues.push_back(message.str());
        }
    } else {
        result.resolutionMatches = false;
        result.issues.push_back(
            "Current image resolution is unknown; the profile resolution cannot be verified.");
    }

    // DirectShow/OpenCV cannot verify focus or optical changes. Explicit
    // confirmation is therefore always required, and is the only identity
    // evidence when no hardware path was recorded.
    if (!configurationConfirmed) {
        result.confirmationRequired = true;
        result.issues.push_back(
            "Explicit confirmation is required: camera identity, resolution, focus and optical setup are unchanged.");
    }

    result.compatible = result.intrinsicsUsable && result.issues.empty();
    return result;
}

CameraProfileStorage::CameraProfileStorage(std::filesystem::path root)
    : root_(std::move(root))
{
}

bool CameraProfileStorage::initialize(std::string& error)
{
    initialized_ = false;
    try {
        std::error_code filesystemError;
        std::filesystem::create_directories(root_, filesystemError);
        if (filesystemError) {
            error = "Could not create camera profile directory " + root_.string() + ": " +
                filesystemError.message();
            return false;
        }
        initialized_ = true;
        return true;
    } catch (const std::filesystem::filesystem_error& exception) {
        error = std::string("Filesystem error while preparing camera profile storage: ") +
            exception.what();
        return false;
    }
}

bool CameraProfileStorage::profilePath(
    const std::string& profileId,
    std::filesystem::path& path) const
{
    if (!isValidProfileId(profileId)) {
        return false;
    }
    path = root_ / (profileId + ".yml");
    return true;
}

bool CameraProfileStorage::generateUniqueId(std::string& id) const
{
    const std::time_t now = std::time(nullptr);
    std::tm utc{};
#ifdef _WIN32
    gmtime_s(&utc, &now);
#else
    gmtime_r(&now, &utc);
#endif
    char buffer[48] = {};
    std::strftime(buffer, sizeof(buffer), "profile_%Y%m%d-%H%M%S", &utc);
    const std::string base = buffer;

    for (int suffix = 1; suffix < 1000; ++suffix) {
        std::string candidate = base;
        if (suffix > 1) {
            candidate += "_" + std::to_string(suffix);
        }
        std::error_code existsError;
        const bool exists = std::filesystem::exists(root_ / (candidate + ".yml"), existsError);
        if (!exists && !existsError) {
            id = candidate;
            return true;
        }
    }
    return false;
}

std::vector<CameraProfile> CameraProfileStorage::listProfiles() const
{
    std::vector<CameraProfile> profiles;
    if (!initialized_) {
        return profiles;
    }

    std::error_code iteratorError;
    std::filesystem::directory_iterator iterator(root_, iteratorError);
    if (iteratorError) {
        return profiles;
    }

    for (const auto& entry : iterator) {
        std::error_code entryError;
        if (!entry.is_regular_file(entryError) || entryError) {
            continue;
        }
        if (entry.path().extension() != ".yml") {
            continue;
        }
        CameraProfile profile;
        std::string error;
        if (readProfileFile(entry.path(), profile, error)) {
            profiles.push_back(std::move(profile));
        }
    }

    std::sort(
        profiles.begin(),
        profiles.end(),
        [](const CameraProfile& a, const CameraProfile& b) {
            if (a.calibrationDateUtc != b.calibrationDateUtc) {
                return a.calibrationDateUtc < b.calibrationDateUtc;
            }
            return a.id < b.id;
        });
    return profiles;
}

bool CameraProfileStorage::loadProfile(
    const std::string& profileId,
    CameraProfile& profile,
    std::string& error) const
{
    if (!initialized_) {
        error = "Camera profile storage is not initialized.";
        return false;
    }
    std::filesystem::path path;
    if (!profilePath(profileId, path)) {
        error = "Invalid camera profile identifier.";
        return false;
    }
    return readProfileFile(path, profile, error);
}

bool CameraProfileStorage::saveNewProfile(CameraProfile& profile, std::string& error) const
{
    if (!initialized_) {
        error = "Camera profile storage is not initialized.";
        return false;
    }
    if (profile.label.empty()) {
        error = "A camera profile label is required to identify the physical camera.";
        return false;
    }
    if (!structurallyValid(profile)) {
        error = "Camera profile intrinsics, resolution, pattern or error statistics are invalid.";
        return false;
    }

    if (profile.id.empty()) {
        if (!generateUniqueId(profile.id)) {
            error = "Could not allocate a unique camera profile identifier.";
            return false;
        }
    } else if (!isValidProfileId(profile.id)) {
        error = "Camera profile identifier contains unsupported characters.";
        return false;
    }

    std::filesystem::path target;
    if (!profilePath(profile.id, target)) {
        error = "Invalid camera profile identifier.";
        return false;
    }
    std::error_code existsError;
    if (std::filesystem::exists(target, existsError)) {
        error = "Camera profile " + profile.id + " already exists; overwriting requires an explicit replace.";
        return false;
    }
    if (existsError) {
        error = "Could not inspect camera profile path: " + existsError.message();
        return false;
    }

    if (profile.calibrationDateUtc.empty()) {
        profile.calibrationDateUtc = utcTimestamp(std::chrono::system_clock::now());
    }
    return writeProfileFile(target, profile, false, error);
}

bool CameraProfileStorage::replaceProfile(const CameraProfile& profile, std::string& error) const
{
    if (!initialized_) {
        error = "Camera profile storage is not initialized.";
        return false;
    }
    if (profile.label.empty() || !structurallyValid(profile)) {
        error = "Camera profile is incomplete or invalid.";
        return false;
    }
    std::filesystem::path target;
    if (!profilePath(profile.id, target)) {
        error = "Invalid camera profile identifier.";
        return false;
    }
    std::error_code existsError;
    if (!std::filesystem::is_regular_file(target, existsError) || existsError) {
        error = "Camera profile " + profile.id + " does not exist; create a new profile instead.";
        return false;
    }
    return writeProfileFile(target, profile, true, error);
}

std::string CameraProfileStorage::formatSampleIdList(const std::vector<std::uint32_t>& ids)
{
    std::ostringstream stream;
    for (std::size_t i = 0; i < ids.size(); ++i) {
        if (i != 0) {
            stream << ", ";
        }
        stream << CalibrationStorage::formatId(ids[i]);
    }
    return stream.str();
}

bool CameraProfileStorage::readProfileFile(
    const std::filesystem::path& file,
    CameraProfile& profile,
    std::string& error) const
{
    profile = CameraProfile{};
    try {
        cv::FileStorage storage(file.string(), cv::FileStorage::READ);
        if (!storage.isOpened()) {
            error = "Could not open camera profile: " + file.string();
            return false;
        }

        int version = 0;
        if (storage["format_version"].empty()) {
            error = "Camera profile has no format version: " + file.string();
            return false;
        }
        storage["format_version"] >> version;
        if (version != kProfileFormatVersion) {
            error = "Unsupported camera profile format version: " + file.string();
            return false;
        }

        profile.id = file.stem().string();
        if (!storage["profile_id"].empty()) {
            storage["profile_id"] >> profile.id;
        }
        if (!storage["label"].empty()) {
            storage["label"] >> profile.label;
        }
        readCameraIdentity(storage["camera"], profile.hardware);
        if (profile.label.empty()) {
            profile.label = !profile.hardware.name.empty() ? profile.hardware.name : profile.id;
        }

        if (!storage["image_width"].empty()) {
            storage["image_width"] >> profile.imageWidth;
        }
        if (!storage["image_height"].empty()) {
            storage["image_height"] >> profile.imageHeight;
        }
        readCaptureConfiguration(storage["capture"], profile.capture);

        if (!storage["optical_configuration"].empty()) {
            storage["optical_configuration"] >> profile.opticalConfiguration;
        }
        if (!storage["focus_setting"].empty()) {
            storage["focus_setting"] >> profile.focusSetting;
        }

        cv::Mat rawCamera;
        cv::Mat rawDistortion;
        if (!storage["camera_matrix"].empty()) {
            storage["camera_matrix"] >> rawCamera;
        }
        if (!storage["distortion_coefficients"].empty()) {
            storage["distortion_coefficients"] >> rawDistortion;
        }
        if (!normalizeCameraMatrix(rawCamera, profile.cameraMatrix)) {
            error = "Camera profile has an invalid camera matrix: " + file.string();
            return false;
        }
        if (!normalizeDistortion(rawDistortion, profile.distortionCoefficients)) {
            error = "Camera profile has invalid distortion coefficients: " + file.string();
            return false;
        }

        if (!storage["calibration_model"].empty()) {
            storage["calibration_model"] >> profile.calibrationModel;
        }
        if (!storage["calibration_flags"].empty()) {
            storage["calibration_flags"] >> profile.calibrationFlags;
        }
        if (!storage["source_session_name"].empty()) {
            storage["source_session_name"] >> profile.sourceSessionName;
        }
        if (!storage["source_session_directory"].empty()) {
            storage["source_session_directory"] >> profile.sourceSessionDirectory;
        }

        const cv::FileNode patternNode = storage["pattern"];
        if (!patternNode.empty()) {
            if (!patternNode["columns"].empty()) {
                patternNode["columns"] >> profile.pattern.columns;
            }
            if (!patternNode["rows"].empty()) {
                patternNode["rows"] >> profile.pattern.rows;
            }
            if (!patternNode["square_size_mm"].empty()) {
                patternNode["square_size_mm"] >> profile.pattern.squareSizeMm;
            }
        }

        const cv::FileNode errorNode = storage["reprojection_error"];
        if (!errorNode.empty()) {
            if (!errorNode["rms_px"].empty()) {
                errorNode["rms_px"] >> profile.rmsError;
            }
            if (!errorNode["mean_px"].empty()) {
                errorNode["mean_px"] >> profile.meanError;
            }
            if (!errorNode["max_px"].empty()) {
                errorNode["max_px"] >> profile.maxError;
            }
        }

        profile.includedSampleIds = readIdSequence(storage["included_sample_ids"]);
        profile.excludedSampleIds = readIdSequence(storage["excluded_sample_ids"]);

        if (!storage["calibration_date_utc"].empty()) {
            storage["calibration_date_utc"] >> profile.calibrationDateUtc;
        }
        std::string validationText;
        if (!storage["validation_status"].empty()) {
            storage["validation_status"] >> validationText;
        }
        profile.validationStatus = parseValidationStatus(validationText);
        if (!storage["validation_date_utc"].empty()) {
            storage["validation_date_utc"] >> profile.validationDateUtc;
        }
        if (!storage["validation_message"].empty()) {
            storage["validation_message"] >> profile.validationMessage;
        }

        if (!structurallyValid(profile)) {
            error = "Camera profile is structurally invalid: " + file.string();
            return false;
        }
        return true;
    } catch (const cv::Exception& exception) {
        error = std::string("OpenCV could not read the camera profile: ") + exception.what();
        return false;
    } catch (const std::exception& exception) {
        error = std::string("Could not read the camera profile: ") + exception.what();
        return false;
    }
}

bool CameraProfileStorage::writeProfileFile(
    const std::filesystem::path& target,
    const CameraProfile& profile,
    bool replaceExisting,
    std::string& error) const
{
    const std::filesystem::path temporary = target.string() + ".tmp.yml";
    try {
        removeFileQuietly(temporary);
        cv::FileStorage storage(
            temporary.string(),
            cv::FileStorage::WRITE | cv::FileStorage::FORMAT_YAML);
        if (!storage.isOpened()) {
            error = "Could not open temporary camera profile for writing.";
            return false;
        }

        storage << "format_version" << kProfileFormatVersion;
        storage << "profile_id" << profile.id;
        storage << "label" << profile.label;
        writeCameraIdentity(storage, "camera", profile.hardware);
        storage << "image_width" << profile.imageWidth;
        storage << "image_height" << profile.imageHeight;
        writeCaptureConfiguration(storage, "capture", profile.capture);
        storage << "optical_configuration" << profile.opticalConfiguration;
        storage << "focus_setting" << profile.focusSetting;
        storage << "camera_matrix" << profile.cameraMatrix;
        storage << "distortion_coefficients" << profile.distortionCoefficients;
        storage << "calibration_model" << profile.calibrationModel;
        storage << "calibration_flags" << profile.calibrationFlags;
        storage << "source_session_name" << profile.sourceSessionName;
        storage << "source_session_directory" << profile.sourceSessionDirectory;
        storage << "pattern" << "{";
        storage << "columns" << profile.pattern.columns;
        storage << "rows" << profile.pattern.rows;
        storage << "square_size_mm" << profile.pattern.squareSizeMm;
        storage << "unit" << "mm";
        storage << "}";
        storage << "reprojection_error" << "{";
        storage << "rms_px" << profile.rmsError;
        storage << "mean_px" << profile.meanError;
        storage << "max_px" << profile.maxError;
        storage << "}";
        writeIdSequence(storage, "included_sample_ids", profile.includedSampleIds);
        writeIdSequence(storage, "excluded_sample_ids", profile.excludedSampleIds);
        storage << "calibration_date_utc" << profile.calibrationDateUtc;
        storage << "validation_status" << validationStatusKey(profile.validationStatus);
        storage << "validation_date_utc" << profile.validationDateUtc;
        storage << "validation_message" << profile.validationMessage;
        storage.release();
    } catch (const cv::Exception& exception) {
        removeFileQuietly(temporary);
        error = std::string("Could not serialize camera profile YAML: ") + exception.what();
        return false;
    }

    std::error_code sizeError;
    const std::uintmax_t size = std::filesystem::file_size(temporary, sizeError);
    if (sizeError || size == 0) {
        removeFileQuietly(temporary);
        error = "Temporary camera profile file was not written correctly.";
        return false;
    }

    std::error_code existsError;
    const bool targetExists = std::filesystem::exists(target, existsError);
    if (!replaceExisting && (targetExists || existsError)) {
        removeFileQuietly(temporary);
        error = "Refusing to overwrite existing camera profile " + target.filename().string() + '.';
        return false;
    }
    if (replaceExisting && (!targetExists || existsError)) {
        removeFileQuietly(temporary);
        error = "Camera profile to replace does not exist: " + target.filename().string() + '.';
        return false;
    }

    std::error_code renameError;
    std::filesystem::rename(temporary, target, renameError);
    if (renameError) {
        removeFileQuietly(temporary);
        error = "Could not write camera profile: " + renameError.message();
        return false;
    }
    return true;
}
