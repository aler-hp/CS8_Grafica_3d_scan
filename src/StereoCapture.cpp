#include "StereoCapture.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cctype>
#include <iomanip>
#include <sstream>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <dshow.h>
#include <wrl/client.h>
#endif

namespace {

std::string toLowerCopy(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return text;
}

#ifdef _WIN32
// Device-path helpers are only needed for DirectShow enumeration.
std::string toUpperCopy(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) {
        return static_cast<char>(std::toupper(c));
    });
    return text;
}

std::string normalizeDeviceId(const std::string& path)
{
    std::string id = toLowerCopy(path);
    const std::size_t interfaceSeparator = id.find("#{");
    if (interfaceSeparator != std::string::npos) {
        id.erase(interfaceSeparator);
    }
    if (id.rfind("\\\\?\\", 0) == 0) {
        id.erase(0, 4);
    }
    return id;
}

std::string shortDeviceId(const std::string& path)
{
    if (path.empty()) {
        return {};
    }

    std::string normalized = path;
    if (normalized.rfind("\\\\?\\", 0) == 0) {
        normalized.erase(0, 4);
    }

    std::vector<std::string> segments;
    std::size_t start = 0;
    while (start <= normalized.size()) {
        const std::size_t end = normalized.find('#', start);
        segments.push_back(normalized.substr(
            start,
            end == std::string::npos ? std::string::npos : end - start));
        if (end == std::string::npos) {
            break;
        }
        start = end + 1;
    }

    if (segments.size() < 3) {
        return {};
    }

    const std::string& instance = segments[2];
    if (instance.empty() || instance.front() == '{') {
        return {};
    }

    std::string token = instance;
    const std::size_t firstSeparator = instance.find('&');
    if (firstSeparator != std::string::npos) {
        const std::size_t secondSeparator = instance.find('&', firstSeparator + 1);
        token = instance.substr(
            firstSeparator + 1,
            secondSeparator == std::string::npos
                ? std::string::npos
                : secondSeparator - firstSeparator - 1);
    }

    token = toUpperCopy(token);
    if (token.size() > 12) {
        token.resize(12);
    }
    return token;
}
#endif // _WIN32

#ifdef _WIN32
struct DirectShowDeviceDescriptor {
    std::string name;
    std::string path;
};

class ComApartment {
public:
    ComApartment()
    {
        const HRESULT result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        initialized_ = SUCCEEDED(result);
    }

    ~ComApartment()
    {
        if (initialized_) {
            CoUninitialize();
        }
    }

    ComApartment(const ComApartment&) = delete;
    ComApartment& operator=(const ComApartment&) = delete;

private:
    bool initialized_ = false;
};

std::string wideToUtf8(const wchar_t* text)
{
    if (text == nullptr) {
        return {};
    }
    const int size = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (size <= 1) {
        return {};
    }
    std::string result(static_cast<std::size_t>(size - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, -1, result.data(), size, nullptr, nullptr);
    return result;
}

std::vector<DirectShowDeviceDescriptor> enumerateDirectShowDevices()
{
    std::vector<DirectShowDeviceDescriptor> descriptors;
    ComApartment com;

    Microsoft::WRL::ComPtr<ICreateDevEnum> deviceEnumerator;
    const HRESULT createResult = CoCreateInstance(
        CLSID_SystemDeviceEnum,
        nullptr,
        CLSCTX_INPROC_SERVER,
        __uuidof(ICreateDevEnum),
        reinterpret_cast<void**>(deviceEnumerator.GetAddressOf()));
    if (FAILED(createResult) || !deviceEnumerator) {
        return descriptors;
    }

    Microsoft::WRL::ComPtr<IEnumMoniker> enumerator;
    const HRESULT enumerateResult = deviceEnumerator->CreateClassEnumerator(
        CLSID_VideoInputDeviceCategory,
        enumerator.GetAddressOf(),
        0);
    if (enumerateResult != S_OK || !enumerator) {
        return descriptors;
    }

    Microsoft::WRL::ComPtr<IMoniker> moniker;
    while (enumerator->Next(1, moniker.GetAddressOf(), nullptr) == S_OK) {
        DirectShowDeviceDescriptor descriptor;

        Microsoft::WRL::ComPtr<IPropertyBag> properties;
        if (SUCCEEDED(moniker->BindToStorage(
                nullptr,
                nullptr,
                __uuidof(IPropertyBag),
                reinterpret_cast<void**>(properties.GetAddressOf()))) &&
            properties) {
            VARIANT value;
            VariantInit(&value);
            if (SUCCEEDED(properties->Read(L"FriendlyName", &value, nullptr)) &&
                value.vt == VT_BSTR) {
                descriptor.name = wideToUtf8(value.bstrVal);
            }
            VariantClear(&value);

            VariantInit(&value);
            if (SUCCEEDED(properties->Read(L"DevicePath", &value, nullptr)) &&
                value.vt == VT_BSTR) {
                descriptor.path = wideToUtf8(value.bstrVal);
            }
            VariantClear(&value);
        }

        descriptors.push_back(std::move(descriptor));
        moniker.Reset();
    }

    return descriptors;
}
#endif

std::string decodeFourcc(double value)
{
    const int code = static_cast<int>(std::lround(value));
    if (code == 0) {
        return "unknown";
    }

    char characters[5] = {
        static_cast<char>(code & 0xFF),
        static_cast<char>((code >> 8) & 0xFF),
        static_cast<char>((code >> 16) & 0xFF),
        static_cast<char>((code >> 24) & 0xFF),
        '\0'
    };

    for (int i = 0; i < 4; ++i) {
        const unsigned char c = static_cast<unsigned char>(characters[i]);
        if (c < 32 || c > 126) {
            return "unknown";
        }
    }
    return std::string(characters);
}

bool isMjpeg(const std::string& fourcc)
{
    if (fourcc.size() != 4) {
        return false;
    }

    std::string upper = fourcc;
    std::transform(upper.begin(), upper.end(), upper.begin(), [](unsigned char c) {
        return static_cast<char>(std::toupper(c));
    });
    return upper == "MJPG";
}

std::string formatFps(double fps)
{
    if (!std::isfinite(fps) || fps <= 0.0) {
        return "n/a";
    }

    std::ostringstream stream;
    stream << std::fixed << std::setprecision(1) << fps;
    return stream.str();
}

double normalizedFps(double fps)
{
    if (!std::isfinite(fps) || fps <= 0.0) {
        return 0.0;
    }
    return fps;
}

double readCameraTimestamp(cv::VideoCapture& capture)
{
    const double value = capture.get(cv::CAP_PROP_POS_MSEC);
    if (!std::isfinite(value) || value < 0.0) {
        return -1.0;
    }
    return value;
}

std::string acquisitionFailureMessage(bool leftGrab, bool rightGrab, bool leftRetrieve, bool rightRetrieve)
{
    std::ostringstream message;
    message << "Failed to acquire a complete stereo pair";

    std::vector<std::string> reasons;
    if (!leftGrab) {
        reasons.push_back("left grab failed");
    }
    if (!rightGrab) {
        reasons.push_back("right grab failed");
    }
    if (leftGrab && !leftRetrieve) {
        reasons.push_back("left retrieve failed");
    }
    if (rightGrab && !rightRetrieve) {
        reasons.push_back("right retrieve failed");
    }

    if (!reasons.empty()) {
        message << " (";
        for (std::size_t i = 0; i < reasons.size(); ++i) {
            if (i != 0) {
                message << ", ";
            }
            message << reasons[i];
        }
        message << ')';
    }
    message << '.';
    return message.str();
}

} // namespace

const char* StereoCapture::platformBackendName()
{
#if defined(_WIN32)
    return "DirectShow";
#elif defined(__APPLE__)
    return "AVFoundation";
#else
    return "V4L2";
#endif
}

StereoCapture::~StereoCapture()
{
    stop();
}

std::vector<DeviceInfo> StereoCapture::enumerateDevices()
{
    std::vector<DeviceInfo> devices;

#ifdef _WIN32
    const std::vector<DirectShowDeviceDescriptor> descriptors = enumerateDirectShowDevices();
    devices.reserve(descriptors.size());

    for (std::size_t entryIndex = 0; entryIndex < descriptors.size(); ++entryIndex) {
        const DirectShowDeviceDescriptor& descriptor = descriptors[entryIndex];

        DeviceInfo info;
        info.index = static_cast<int>(entryIndex);
        info.backendId = cv::CAP_DSHOW;
        info.backend = "DSHOW";
        info.name = descriptor.name.empty()
            ? ("Camera " + std::to_string(entryIndex))
            : descriptor.name;
        info.deviceId = normalizeDeviceId(descriptor.path);
        if (info.deviceId.empty()) {
            info.deviceId =
                "dshow:" + std::to_string(entryIndex) + ":" + toLowerCopy(info.name);
        }
        info.shortId = shortDeviceId(descriptor.path);

        cv::VideoCapture capture;
        bool opened = false;
        try {
            opened = capture.open(info.index, info.backendId);
        } catch (const cv::Exception&) {
            opened = false;
        }

        if (opened && capture.isOpened()) {
            cv::Mat probeFrame;
            bool frameReceived = false;
            try {
                frameReceived = capture.read(probeFrame) && !probeFrame.empty();
            } catch (const cv::Exception&) {
                frameReceived = false;
            }

            if (frameReceived) {
                info.available = true;
                info.width = probeFrame.cols;
                info.height = probeFrame.rows;
                info.reportedFps = normalizedFps(capture.get(cv::CAP_PROP_FPS));
                info.fourcc = decodeFourcc(capture.get(cv::CAP_PROP_FOURCC));
            }
        }

        capture.release();
        devices.push_back(std::move(info));
    }
#else
    for (int index = 0; index <= 9; ++index) {
        cv::VideoCapture capture;
        bool opened = false;
        try {
            opened = capture.open(index, cv::CAP_ANY);
        } catch (const cv::Exception&) {
            opened = false;
        }

        if (!opened || !capture.isOpened()) {
            capture.release();
            continue;
        }

        cv::Mat probeFrame;
        bool frameReceived = false;
        try {
            frameReceived = capture.read(probeFrame) && !probeFrame.empty();
        } catch (const cv::Exception&) {
            frameReceived = false;
        }

        if (frameReceived) {
            DeviceInfo info;
            info.index = index;
            info.backendId = cv::CAP_ANY;
            info.backend = capture.getBackendName();
            if (info.backend.empty()) {
                info.backend = "unknown";
            }
            info.name = "Camera " + std::to_string(index);
            info.deviceId = toLowerCopy(info.backend) + ":" + std::to_string(index);
            info.width = probeFrame.cols;
            info.height = probeFrame.rows;
            info.reportedFps = normalizedFps(capture.get(cv::CAP_PROP_FPS));
            info.fourcc = decodeFourcc(capture.get(cv::CAP_PROP_FOURCC));
            info.available = true;
            devices.push_back(std::move(info));
        }

        capture.release();
    }
#endif

    return devices;
}

std::vector<DeviceInfo> StereoCapture::probeDevices(int firstIndex, int lastIndex)
{
    std::vector<DeviceInfo> devices = enumerateDevices();
    if (firstIndex < 0) {
        firstIndex = 0;
    }
    devices.erase(
        std::remove_if(
            devices.begin(),
            devices.end(),
            [firstIndex, lastIndex](const DeviceInfo& device) {
                return device.index < firstIndex || device.index > lastIndex;
            }),
        devices.end());
    return devices;
}

StartReport StereoCapture::start(
    const DeviceInfo& leftDevice,
    const DeviceInfo& rightDevice,
    const CameraRequest& request)
{
    StartReport report;

    const bool samePhysicalDevice =
        (!leftDevice.deviceId.empty() && leftDevice.deviceId == rightDevice.deviceId) ||
        (leftDevice.backendId == rightDevice.backendId && leftDevice.index == rightDevice.index);
    if (samePhysicalDevice) {
        report.error = "Left and right cameras must use different physical devices.";
        return report;
    }
    if (leftDevice.index < 0 || rightDevice.index < 0) {
        report.error = "Camera indices must be non-negative.";
        return report;
    }

    stop();

    std::string error;
    if (!openCamera(leftDevice, request, "Left", leftCapture_, leftStatus_, error, report.info, report.warnings)) {
        report.error = error;
        stop();
        return report;
    }

    if (!openCamera(rightDevice, request, "Right", rightCapture_, rightStatus_, error, report.info, report.warnings)) {
        report.error = error;
        stop();
        return report;
    }

    running_ = true;
    report.success = true;
    return report;
}

void StereoCapture::stop()
{
    running_ = false;

    leftCapture_.release();
    rightCapture_.release();

    resetFrames();
    leftStatus_ = CameraStatus{};
    rightStatus_ = CameraStatus{};
}

void StereoCapture::resetFrames()
{
    leftFrame_.release();
    rightFrame_.release();

    hasFrames_ = false;
    droppedPairs_ = 0;
    lastPairSteadyTime_ = {};
    frameHostTime_ = {};
    leftTimestampMs_ = -1.0;
    rightTimestampMs_ = -1.0;
    measuredFps_ = 0.0;
    lastError_.clear();
}

bool StereoCapture::openCamera(
    const DeviceInfo& device,
    const CameraRequest& request,
    const char* sideName,
    cv::VideoCapture& capture,
    CameraStatus& status,
    std::string& error,
    std::vector<std::string>& info,
    std::vector<std::string>& warnings)
{
    status = CameraStatus{};
    status.deviceIndex = device.index;
    capture.release();

    std::string deviceLabel = "\"" + device.name + "\"";
    if (!device.shortId.empty()) {
        deviceLabel += " [" + device.shortId + "]";
    }

    bool opened = false;
    try {
        opened = capture.open(device.index, device.backendId);
    } catch (const cv::Exception&) {
        opened = false;
    }

    if (!opened || !capture.isOpened()) {
        capture.release();
        std::ostringstream message;
        message << "Could not open " << sideName << " camera " << deviceLabel
                << " (index " << device.index << ", " << device.backend << "). "
                << "It may be in use by another application, disconnected, or unable to provide a usable video mode. "
                << "Close other camera applications and rescan.";
        error = message.str();
        return false;
    }

    try {
        if (request.requestMjpeg) {
            capture.set(cv::CAP_PROP_FOURCC, cv::VideoWriter::fourcc('M', 'J', 'P', 'G'));
        }
        capture.set(cv::CAP_PROP_FRAME_WIDTH, request.width);
        capture.set(cv::CAP_PROP_FRAME_HEIGHT, request.height);
        capture.set(cv::CAP_PROP_FPS, request.fps);
        if (request.requestMjpeg) {
            capture.set(cv::CAP_PROP_FOURCC, cv::VideoWriter::fourcc('M', 'J', 'P', 'G'));
        }
        // Some DirectShow drivers reset the frame size when FPS is applied.
        capture.set(cv::CAP_PROP_FRAME_WIDTH, request.width);
        capture.set(cv::CAP_PROP_FRAME_HEIGHT, request.height);
    } catch (const cv::Exception&) {
        // Property failures are not fatal; the read below verifies usability.
    }

    cv::Mat probeFrame;
    bool frameReceived = false;
    try {
        frameReceived = capture.read(probeFrame) && !probeFrame.empty();
    } catch (const cv::Exception&) {
        frameReceived = false;
    }

    if (!frameReceived) {
        capture.release();
        std::ostringstream message;
        message << sideName << " camera " << deviceLabel
                << " opened but did not deliver a frame (index " << device.index
                << ", " << device.backend << "). It may be in use by another application or not responding.";
        error = message.str();
        return false;
    }

    status.open = true;
    status.backend = capture.getBackendName();
    if (status.backend.empty()) {
        status.backend = device.backend;
    }
    status.width = probeFrame.cols;
    status.height = probeFrame.rows;
    status.reportedFps = normalizedFps(capture.get(cv::CAP_PROP_FPS));
    status.fourcc = decodeFourcc(capture.get(cv::CAP_PROP_FOURCC));
    status.mjpegActive = isMjpeg(status.fourcc);

    std::ostringstream openedMessage;
    openedMessage << sideName << " camera " << deviceLabel << " (index " << device.index
                  << ") opened: " << status.width << " x " << status.height
                  << " @ " << formatFps(status.reportedFps) << " fps (reported), "
                  << status.fourcc << " via " << status.backend << '.';
    info.push_back(openedMessage.str());

    if (status.width != request.width || status.height != request.height) {
        std::ostringstream warning;
        warning << sideName << " camera " << deviceLabel << " accepted "
                << status.width << " x " << status.height
                << " instead of the requested " << request.width << " x " << request.height << '.';
        warnings.push_back(warning.str());
    }

    if (request.requestMjpeg && !status.mjpegActive) {
        std::ostringstream warning;
        warning << sideName << " camera " << deviceLabel
                << ": MJPEG was requested but the active format is "
                << status.fourcc << '.';
        warnings.push_back(warning.str());
    }

    if (status.reportedFps > 0.0 && std::abs(status.reportedFps - request.fps) > 1.0) {
        std::ostringstream warning;
        warning << sideName << " camera " << deviceLabel << " reported "
                << formatFps(status.reportedFps) << " fps instead of the requested "
                << formatFps(request.fps) << " fps.";
        warnings.push_back(warning.str());
    }

    return true;
}

bool StereoCapture::grabPair()
{
    if (!running_) {
        lastError_ = "Capture is not running.";
        return false;
    }

    bool leftGrabbed = false;
    bool rightGrabbed = false;
    try {
        leftGrabbed = leftCapture_.grab();
    } catch (const cv::Exception&) {
        leftGrabbed = false;
    }
    try {
        rightGrabbed = rightCapture_.grab();
    } catch (const cv::Exception&) {
        rightGrabbed = false;
    }

    if (!leftGrabbed || !rightGrabbed) {
        ++droppedPairs_;
        lastError_ = acquisitionFailureMessage(leftGrabbed, rightGrabbed, true, true);
        return false;
    }

    cv::Mat left;
    cv::Mat right;
    bool leftRetrieved = false;
    bool rightRetrieved = false;
    try {
        leftRetrieved = leftCapture_.retrieve(left) && !left.empty();
    } catch (const cv::Exception&) {
        leftRetrieved = false;
    }
    try {
        rightRetrieved = rightCapture_.retrieve(right) && !right.empty();
    } catch (const cv::Exception&) {
        rightRetrieved = false;
    }

    if (!leftRetrieved || !rightRetrieved) {
        ++droppedPairs_;
        lastError_ = acquisitionFailureMessage(leftGrabbed, rightGrabbed, leftRetrieved, rightRetrieved);
        return false;
    }

    // Replace both frames only after a complete pair was retrieved.
    leftFrame_ = std::move(left);
    rightFrame_ = std::move(right);
    hasFrames_ = true;

    leftStatus_.width = leftFrame_.cols;
    leftStatus_.height = leftFrame_.rows;
    rightStatus_.width = rightFrame_.cols;
    rightStatus_.height = rightFrame_.rows;
    ++leftStatus_.framesDelivered;
    ++rightStatus_.framesDelivered;

    leftTimestampMs_ = readCameraTimestamp(leftCapture_);
    rightTimestampMs_ = readCameraTimestamp(rightCapture_);
    frameHostTime_ = std::chrono::system_clock::now();

    const auto now = std::chrono::steady_clock::now();
    if (lastPairSteadyTime_ != std::chrono::steady_clock::time_point{}) {
        const double elapsed = std::chrono::duration<double>(now - lastPairSteadyTime_).count();
        if (elapsed > 1e-6) {
            const double instantFps = 1.0 / elapsed;
            measuredFps_ = measuredFps_ > 0.0
                ? (measuredFps_ * 0.85 + instantFps * 0.15)
                : instantFps;
        }
    }
    lastPairSteadyTime_ = now;

    lastError_.clear();
    return true;
}
