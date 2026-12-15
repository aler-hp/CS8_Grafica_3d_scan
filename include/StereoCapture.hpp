#pragma once

#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

#include <opencv2/core.hpp>
#include <opencv2/videoio.hpp>

struct CameraRequest {
    int width = 1920;
    int height = 1080;
    double fps = 30.0;
#ifdef _WIN32
    bool requestMjpeg = true;
#else
    // AVFoundation/V4L2 negotiate the pixel format themselves; FOURCC requests are ignored.
    bool requestMjpeg = false;
#endif
};

struct CameraStatus {
    int deviceIndex = -1;
    bool open = false;
    std::string backend;
    int width = 0;
    int height = 0;
    double reportedFps = 0.0;
    std::string fourcc;
    bool mjpegActive = false;
    int framesDelivered = 0;
};

struct DeviceInfo {
    int index = 0;          // Index passed to OpenCV for backendId (DirectShow index on Windows).
    int backendId = 0;      // OpenCV VideoCaptureAPIs value used to open this exact entry.
    std::string backend;    // Backend label ("DSHOW").
    std::string name;       // Friendly name reported by Windows ("USB Camera").
    std::string deviceId;   // Normalized hardware path; unique per physical device, even with equal names.
    std::string shortId;    // Short unique suffix for UI labels (for example "315A9F63").
    int width = 0;
    int height = 0;
    double reportedFps = 0.0;
    std::string fourcc;
    bool available = false; // True when the device opened and delivered a frame during enumeration.
};

struct StartReport {
    bool success = false;
    std::string error;
    std::vector<std::string> info;
    std::vector<std::string> warnings;
};

// Owns both video captures and produces complete, unmodified stereo pairs.
// The class performs no UI work and no synchronization beyond grab()/retrieve().
class StereoCapture {
public:
    StereoCapture() = default;
    ~StereoCapture();

    StereoCapture(const StereoCapture&) = delete;
    StereoCapture& operator=(const StereoCapture&) = delete;

    // Enumerates Windows DirectShow devices with their friendly name and unique
    // hardware path, then checks each entry by opening it and reading one frame.
    // Present devices that cannot be opened are still returned with available == false.
    static std::vector<DeviceInfo> enumerateDevices();

    // Human-readable name of the capture API used on this platform
    // ("DirectShow" on Windows, "AVFoundation" on macOS, "V4L2" on Linux).
    static const char* platformBackendName();

    // Compatibility helper: enumerates devices and filters by DirectShow index.
    static std::vector<DeviceInfo> probeDevices(int firstIndex, int lastIndex);

    // Opens the exact devices selected by the user, using each entry's backendId and
    // index. This avoids mixing backend-specific index spaces (DSHOW versus MSMF).
    StartReport start(const DeviceInfo& leftDevice, const DeviceInfo& rightDevice, const CameraRequest& request);
    void stop();

    // Grabs and retrieves both cameras. Frame members are only replaced when both
    // retrievals succeed, so an incomplete pair is never exposed or stored.
    bool grabPair();

    bool isRunning() const { return running_; }
    bool hasFrames() const { return hasFrames_; }

    const cv::Mat& leftFrame() const { return leftFrame_; }
    const cv::Mat& rightFrame() const { return rightFrame_; }

    const CameraStatus& leftStatus() const { return leftStatus_; }
    const CameraStatus& rightStatus() const { return rightStatus_; }

    double measuredFps() const { return measuredFps_; }
    std::uint64_t droppedPairs() const { return droppedPairs_; }

    std::chrono::system_clock::time_point frameHostTime() const { return frameHostTime_; }
    double leftTimestampMs() const { return leftTimestampMs_; }
    double rightTimestampMs() const { return rightTimestampMs_; }

    const std::string& lastError() const { return lastError_; }

private:
    static bool openCamera(
        const DeviceInfo& device,
        const CameraRequest& request,
        const char* sideName,
        cv::VideoCapture& capture,
        CameraStatus& status,
        std::string& error,
        std::vector<std::string>& info,
        std::vector<std::string>& warnings);

    void resetFrames();

    cv::VideoCapture leftCapture_;
    cv::VideoCapture rightCapture_;
    cv::Mat leftFrame_;
    cv::Mat rightFrame_;

    CameraStatus leftStatus_;
    CameraStatus rightStatus_;

    bool running_ = false;
    bool hasFrames_ = false;
    std::uint64_t droppedPairs_ = 0;

    std::chrono::steady_clock::time_point lastPairSteadyTime_{};
    std::chrono::system_clock::time_point frameHostTime_{};
    double leftTimestampMs_ = -1.0;
    double rightTimestampMs_ = -1.0;
    double measuredFps_ = 0.0;
    std::string lastError_;
};
