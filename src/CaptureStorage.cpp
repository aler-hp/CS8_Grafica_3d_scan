#include "CaptureStorage.hpp"

#include <algorithm>
#include <cctype>
#include <ctime>
#include <exception>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <system_error>
#include <utility>
#include <vector>

#include <opencv2/imgcodecs.hpp>

namespace {

constexpr const char* kMetadataHeader =
    "capture_id,captured_at_utc,captured_at_unix_ms,left_path,right_path,"
    "left_timestamp_ms,right_timestamp_ms,left_width,left_height,right_width,right_height,"
    "left_fps,right_fps,left_fourcc,right_fourcc";

std::string csvEscape(const std::string& value)
{
    if (value.find_first_of(",\"\r\n") == std::string::npos) {
        return value;
    }

    std::string escaped;
    escaped.reserve(value.size() + 2);
    escaped.push_back('"');
    for (const char c : value) {
        if (c == '"') {
            escaped.push_back('"');
        }
        escaped.push_back(c);
    }
    escaped.push_back('"');
    return escaped;
}

std::vector<std::string> parseCsvLine(const std::string& line)
{
    std::vector<std::string> fields;
    std::string field;
    bool quoted = false;

    for (std::size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (quoted) {
            if (c == '"') {
                if (i + 1 < line.size() && line[i + 1] == '"') {
                    field.push_back('"');
                    ++i;
                } else {
                    quoted = false;
                }
            } else if (c != '\r') {
                field.push_back(c);
            }
        } else {
            if (c == '"') {
                quoted = true;
            } else if (c == ',') {
                fields.push_back(field);
                field.clear();
            } else if (c != '\r') {
                field.push_back(c);
            }
        }
    }

    fields.push_back(field);
    return fields;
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

std::int64_t unixMilliseconds(std::chrono::system_clock::time_point timePoint)
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               timePoint.time_since_epoch())
        .count();
}

std::string formatDouble(double value, int precision)
{
    std::ostringstream stream;
    stream << std::fixed << std::setprecision(precision) << value;
    return stream.str();
}

bool parseId(const std::string& text, std::uint32_t& id)
{
    if (text.empty()) {
        return false;
    }

    try {
        const unsigned long value = std::stoul(text);
        if (value > std::numeric_limits<std::uint32_t>::max()) {
            return false;
        }
        id = static_cast<std::uint32_t>(value);
        return true;
    } catch (const std::exception&) {
        return false;
    }
}

bool isPngPath(const std::filesystem::path& path)
{
    std::string extension = path.extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return extension == ".png";
}

bool numericStem(const std::filesystem::path& path, std::uint32_t& id)
{
    const std::string stem = path.stem().string();
    if (stem.empty() ||
        !std::all_of(stem.begin(), stem.end(), [](unsigned char c) { return std::isdigit(c) != 0; })) {
        return false;
    }
    return parseId(stem, id);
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

std::string trimCarriageReturn(std::string line)
{
    if (!line.empty() && line.back() == '\r') {
        line.pop_back();
    }
    return line;
}

void writeCameraIdentityYaml(cv::FileStorage& storage, const char* name, const CameraIdentity& identity)
{
    storage << name << "{";
    storage << "device_id" << identity.deviceId;
    storage << "name" << identity.name;
    storage << "short_id" << identity.shortId;
    storage << "device_index" << identity.deviceIndex;
    storage << "backend" << identity.backend;
    storage << "}";
}

void writeCaptureConfigurationYaml(cv::FileStorage& storage, const char* name, const CaptureConfiguration& capture)
{
    storage << name << "{";
    storage << "width" << capture.width;
    storage << "height" << capture.height;
    storage << "fps" << capture.fps;
    storage << "fourcc" << capture.fourcc;
    storage << "backend" << capture.backend;
    storage << "}";
}

void writeRigConfigurationYaml(cv::FileStorage& storage, const char* name, const RigConfiguration& rig)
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

void writePatternYaml(cv::FileStorage& storage, const PatternConfig& pattern)
{
    storage << "pattern" << "{";
    storage << "columns" << pattern.columns;
    storage << "rows" << pattern.rows;
    storage << "square_size_mm" << pattern.squareSizeMm;
    storage << "unit" << "mm";
    storage << "}";
}

} // namespace

CaptureStorage::CaptureStorage(std::filesystem::path root)
    : root_(std::move(root))
    , leftDirectory_(root_ / "left")
    , rightDirectory_(root_ / "right")
    , metadataFile_(root_ / "metadata.csv")
{
}

bool CaptureStorage::initialize(std::string& error)
{
    initialized_ = false;
    history_.clear();
    pairCount_ = 0;

    try {
        std::error_code filesystemError;
        std::filesystem::create_directories(leftDirectory_, filesystemError);
        if (filesystemError) {
            error = "Could not create " + leftDirectory_.string() + ": " + filesystemError.message();
            return false;
        }

        filesystemError.clear();
        std::filesystem::create_directories(rightDirectory_, filesystemError);
        if (filesystemError) {
            error = "Could not create " + rightDirectory_.string() + ": " + filesystemError.message();
            return false;
        }

        if (!ensureMetadataFile(error)) {
            return false;
        }
        if (!loadHistory(error)) {
            return false;
        }

        pairCount_ = countStoredPairs();
        initialized_ = true;
        return true;
    } catch (const std::filesystem::filesystem_error& exception) {
        error = std::string("Filesystem error while preparing capture storage: ") + exception.what();
        return false;
    }
}

SaveResult CaptureStorage::savePair(const CaptureInput& input)
{
    SaveResult result;

    if (!initialized_) {
        result.error = "Capture storage is not initialized.";
        return result;
    }
    if (input.left.empty() || input.right.empty()) {
        result.error = "Cannot store an empty stereo pair.";
        return result;
    }

    try {
        std::vector<unsigned char> leftBytes;
        std::vector<unsigned char> rightBytes;

        try {
            if (!cv::imencode(".png", input.left, leftBytes)) {
                result.error = "OpenCV could not encode the left image as PNG.";
                return result;
            }
            if (!cv::imencode(".png", input.right, rightBytes)) {
                result.error = "OpenCV could not encode the right image as PNG.";
                return result;
            }
        } catch (const cv::Exception& exception) {
            result.error = std::string("Image encoding failed: ") + exception.what();
            return result;
        }

        const std::uint32_t id = findNextId();
        if (id == 0) {
            result.error = "Could not allocate a capture identifier.";
            return result;
        }

        const std::string idText = formatId(id);
        const std::string fileName = idText + ".png";
        const std::string leftRelative = "left/" + fileName;
        const std::string rightRelative = "right/" + fileName;

        const std::filesystem::path leftPath = leftDirectory_ / fileName;
        const std::filesystem::path rightPath = rightDirectory_ / fileName;

        if (std::filesystem::exists(leftPath) || std::filesystem::exists(rightPath)) {
            result.error = "Refusing to overwrite existing capture files for id " + idText + '.';
            return result;
        }

        if (!writeBytes(leftPath, leftBytes)) {
            removeFileQuietly(leftPath);
            result.error = "Could not write " + leftRelative + '.';
            return result;
        }
        if (!writeBytes(rightPath, rightBytes)) {
            removeFileQuietly(leftPath);
            removeFileQuietly(rightPath);
            result.error = "Could not write " + rightRelative + '.';
            return result;
        }

        auto capturedAt = input.capturedAt;
        if (capturedAt.time_since_epoch().count() == 0) {
            capturedAt = std::chrono::system_clock::now();
        }

        CaptureRecord record;
        record.id = id;
        record.leftPath = leftRelative;
        record.rightPath = rightRelative;
        record.capturedAtUtc = utcTimestamp(capturedAt);
        record.leftWidth = input.left.cols;
        record.leftHeight = input.left.rows;
        record.rightWidth = input.right.cols;
        record.rightHeight = input.right.rows;

        const std::string leftFourcc = input.leftFourcc.empty() ? "unknown" : input.leftFourcc;
        const std::string rightFourcc = input.rightFourcc.empty() ? "unknown" : input.rightFourcc;

        std::ostringstream row;
        row << idText << ','
            << csvEscape(record.capturedAtUtc) << ','
            << unixMilliseconds(capturedAt) << ','
            << csvEscape(record.leftPath) << ','
            << csvEscape(record.rightPath) << ','
            << formatDouble(input.leftTimestampMs, 3) << ','
            << formatDouble(input.rightTimestampMs, 3) << ','
            << record.leftWidth << ','
            << record.leftHeight << ','
            << record.rightWidth << ','
            << record.rightHeight << ','
            << formatDouble(input.leftReportedFps, 2) << ','
            << formatDouble(input.rightReportedFps, 2) << ','
            << csvEscape(leftFourcc) << ','
            << csvEscape(rightFourcc) << '\n';

        std::ofstream metadataOutput(metadataFile_, std::ios::binary | std::ios::app);
        if (metadataOutput) {
            metadataOutput << row.str();
            metadataOutput.close();
        }

        if (!metadataOutput) {
            removeFileQuietly(leftPath);
            removeFileQuietly(rightPath);
            result.error = "Could not append metadata to " + metadataFile_.string() + '.';
            return result;
        }

        history_.push_back(record);
        ++pairCount_;

        result.record = record;
        result.success = true;
        return result;
    } catch (const std::filesystem::filesystem_error& exception) {
        result.error = std::string("Filesystem error while storing a pair: ") + exception.what();
        return result;
    } catch (const std::exception& exception) {
        result.error = std::string("Unexpected error while storing a pair: ") + exception.what();
        return result;
    }
}

bool CaptureStorage::writeSessionMetadata(
    const CaptureSessionMetadata& metadata,
    std::string& error) const
{
    if (!initialized_) {
        error = "Capture storage is not initialized.";
        return false;
    }
    if (!metadata.pattern.valid()) {
        error = "Cannot record an invalid calibration pattern configuration.";
        return false;
    }

    const std::filesystem::path target = root_ / "session.yml";
    const std::filesystem::path temporary = root_ / "session.tmp.yml";
    removeFileQuietly(temporary);

    try {
        cv::FileStorage storage(
            temporary.string(),
            cv::FileStorage::WRITE | cv::FileStorage::FORMAT_YAML);
        if (!storage.isOpened()) {
            error = "Could not open temporary acquisition session metadata file.";
            return false;
        }
        storage << "format_version" << 1;
        storage << "session_kind" << "object_acquisition";
        storage << "updated_at_utc" << utcTimestamp(std::chrono::system_clock::now());
        storage << "left_profile_id" << metadata.leftProfileId;
        storage << "right_profile_id" << metadata.rightProfileId;
        storage << "stereo_calibration_status" << metadata.stereoCalibrationStatus;
        writeCameraIdentityYaml(storage, "left_camera", metadata.leftCamera);
        writeCameraIdentityYaml(storage, "right_camera", metadata.rightCamera);
        writeCaptureConfigurationYaml(storage, "left_capture", metadata.leftCapture);
        writeCaptureConfigurationYaml(storage, "right_capture", metadata.rightCapture);
        writePatternYaml(storage, metadata.pattern);
        writeRigConfigurationYaml(storage, "rig", metadata.rig);
        storage.release();
    } catch (const cv::Exception& exception) {
        removeFileQuietly(temporary);
        error = std::string("Could not serialize acquisition session metadata: ") + exception.what();
        return false;
    }

    std::error_code sizeError;
    const std::uintmax_t size = std::filesystem::file_size(temporary, sizeError);
    if (sizeError || size == 0) {
        removeFileQuietly(temporary);
        error = "Temporary acquisition session metadata file was not written correctly.";
        return false;
    }

    std::error_code renameError;
    std::filesystem::rename(temporary, target, renameError);
    if (renameError) {
        removeFileQuietly(temporary);
        error = "Could not update acquisition session metadata: " + renameError.message();
        return false;
    }
    return true;
}

std::string CaptureStorage::formatId(std::uint32_t id)
{
    std::ostringstream stream;
    stream << std::setw(6) << std::setfill('0') << id;
    return stream.str();
}

std::uint32_t CaptureStorage::maxExistingId() const
{
    std::uint32_t maximum = 0;

    auto inspect = [&maximum](const std::filesystem::path& directory) {
        std::error_code error;
        std::filesystem::directory_iterator iterator(directory, error);
        if (error) {
            return;
        }

        for (const auto& entry : iterator) {
            std::error_code entryError;
            if (!entry.is_regular_file(entryError) || entryError || !isPngPath(entry.path())) {
                continue;
            }

            std::uint32_t id = 0;
            if (numericStem(entry.path(), id)) {
                maximum = std::max(maximum, id);
            }
        }
    };

    inspect(leftDirectory_);
    inspect(rightDirectory_);

    for (const CaptureRecord& record : history_) {
        maximum = std::max(maximum, record.id);
    }

    return maximum;
}

std::uint32_t CaptureStorage::findNextId() const
{
    const std::uint32_t maximum = maxExistingId();
    if (maximum == std::numeric_limits<std::uint32_t>::max()) {
        return 0;
    }

    std::uint32_t candidate = maximum + 1;
    for (int attempt = 0; attempt < 1000; ++attempt) {
        const std::string fileName = formatId(candidate) + ".png";
        if (!std::filesystem::exists(leftDirectory_ / fileName) &&
            !std::filesystem::exists(rightDirectory_ / fileName)) {
            return candidate;
        }
        ++candidate;
    }

    return 0;
}

std::size_t CaptureStorage::countStoredPairs() const
{
    std::size_t count = 0;

    std::error_code error;
    std::filesystem::directory_iterator iterator(leftDirectory_, error);
    if (error) {
        return 0;
    }

    for (const auto& entry : iterator) {
        std::error_code entryError;
        if (!entry.is_regular_file(entryError) || entryError || !isPngPath(entry.path())) {
            continue;
        }

        std::uint32_t id = 0;
        if (!numericStem(entry.path(), id)) {
            continue;
        }

        std::error_code existsError;
        if (std::filesystem::exists(rightDirectory_ / entry.path().filename(), existsError) && !existsError) {
            ++count;
        }
    }

    return count;
}

bool CaptureStorage::ensureMetadataFile(std::string& error)
{
    std::error_code sizeError;
    const bool exists = std::filesystem::exists(metadataFile_, sizeError);
    if (sizeError) {
        error = "Could not inspect " + metadataFile_.string() + ": " + sizeError.message();
        return false;
    }

    if (!exists) {
        std::ofstream output(metadataFile_, std::ios::binary | std::ios::trunc);
        if (!output) {
            error = "Could not create " + metadataFile_.string() + '.';
            return false;
        }
        output << kMetadataHeader << '\n';
        output.close();
        if (!output) {
            error = "Could not write the metadata header to " + metadataFile_.string() + '.';
            return false;
        }
        return true;
    }

    const std::uintmax_t size = std::filesystem::file_size(metadataFile_, sizeError);
    if (sizeError) {
        error = "Could not determine the size of " + metadataFile_.string() + ": " + sizeError.message();
        return false;
    }

    if (size == 0) {
        std::ofstream output(metadataFile_, std::ios::binary | std::ios::trunc);
        if (!output) {
            error = "Could not create " + metadataFile_.string() + '.';
            return false;
        }
        output << kMetadataHeader << '\n';
        output.close();
        if (!output) {
            error = "Could not write the metadata header to " + metadataFile_.string() + '.';
            return false;
        }
        return true;
    }

    std::ifstream input(metadataFile_, std::ios::binary);
    if (!input) {
        error = "Could not read " + metadataFile_.string() + '.';
        return false;
    }

    std::string header;
    std::getline(input, header);
    header = trimCarriageReturn(header);

    if (header.size() >= 3 &&
        static_cast<unsigned char>(header[0]) == 0xEF &&
        static_cast<unsigned char>(header[1]) == 0xBB &&
        static_cast<unsigned char>(header[2]) == 0xBF) {
        header.erase(0, 3);
    }

    if (header != kMetadataHeader) {
        error = "metadata.csv has an unexpected header. Move or rename the existing file before starting.";
        return false;
    }

    return true;
}

bool CaptureStorage::loadHistory(std::string& error)
{
    std::ifstream input(metadataFile_, std::ios::binary);
    if (!input) {
        error = "Could not read " + metadataFile_.string() + '.';
        return false;
    }

    std::string line;
    bool headerSkipped = false;
    while (std::getline(input, line)) {
        if (!headerSkipped) {
            headerSkipped = true;
            continue;
        }

        line = trimCarriageReturn(line);
        if (line.empty()) {
            continue;
        }

        const std::vector<std::string> fields = parseCsvLine(line);
        if (fields.size() < 15) {
            continue;
        }

        CaptureRecord record;
        try {
            record.id = static_cast<std::uint32_t>(std::stoul(fields[0]));
            record.capturedAtUtc = fields[1];
            record.leftPath = fields[3];
            record.rightPath = fields[4];
            record.leftWidth = std::stoi(fields[7]);
            record.leftHeight = std::stoi(fields[8]);
            record.rightWidth = std::stoi(fields[9]);
            record.rightHeight = std::stoi(fields[10]);
        } catch (const std::exception&) {
            continue;
        }

        history_.push_back(std::move(record));
    }

    if (input.bad()) {
        error = "I/O error while reading " + metadataFile_.string() + '.';
        return false;
    }

    std::sort(history_.begin(), history_.end(), [](const CaptureRecord& a, const CaptureRecord& b) {
        return a.id < b.id;
    });
    return true;
}
