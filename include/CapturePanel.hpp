#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <string>
#include <vector>

#include <opencv2/core.hpp>

#include "CalibrationDetector.hpp"
#include "CalibrationStorage.hpp"
#include "CaptureStorage.hpp"
#include "StereoCapture.hpp"

enum class LogLevel {
    Info,
    Success,
    Warning,
    Error
};

enum class AppTab {
    Capture,
    Calibration
};

enum class CalibrationSourceKind {
    Live,
    OfflinePair,
    SessionSample
};

struct LogEntry {
    std::string time;
    LogLevel level = LogLevel::Info;
    std::string message;
};

struct PanelCameraView {
    bool connected = false;
    bool hasFrame = false;
    unsigned int textureId = 0;
    int textureWidth = 0;
    int textureHeight = 0;
    int frameWidth = 0;
    int frameHeight = 0;
    double reportedFps = 0.0;
    std::string fourcc;
    std::string backend;
    int deviceIndex = -1;

    bool showDetection = false;
    bool patternDetected = false;
    int detectedCorners = 0;
    int expectedCorners = 0;
    int patternColumns = 0;
    int patternRows = 0;
    std::vector<cv::Point2f> corners;
};

struct PanelContext {
    bool running = false;
    bool streamStalled = false;
    bool storageReady = false;
    double measuredFps = 0.0;
    std::size_t storedPairs = 0;
    std::uint64_t droppedPairs = 0;
    PanelCameraView left;
    PanelCameraView right;

    CalibrationSourceKind calibrationSource = CalibrationSourceKind::Live;
    std::string calibrationSourceLabel;
    bool calibrationPending = false;
    bool calibrationCanSave = false;
    std::string calibrationSaveBlockReason;
    int calibrationExpectedCorners = 0;
    PanelCameraView calibrationLeft;
    PanelCameraView calibrationRight;

    bool hasActiveCalibrationSession = false;
    std::string activeCalibrationSessionName;
    std::string activeCalibrationSessionDirectory;
    PatternConfig activeCalibrationPattern;
};

struct PanelActions {
    bool startCameras = false;
    bool stopCameras = false;
    bool capturePair = false;
    bool scanDevices = false;

    bool saveCalibrationPair = false;
    bool loadOfflinePair = false;
    bool useLiveCalibrationSource = false;
    bool newCalibrationSession = false;
    bool openCalibrationSession = false;
    bool patternChanged = false;
    bool deleteCalibrationSample = false;
    std::uint32_t calibrationSampleToDelete = 0;
    bool inspectCalibrationSample = false;
    std::uint32_t calibrationSampleToInspect = 0;
};

// Builds the whole application UI and translates widget interaction into
// intents. It never opens cameras or writes files itself.
class CapturePanel {
public:
    CapturePanel() = default;

    void setDataRoot(const std::filesystem::path& root);
    void setDetectedDevices(std::vector<DeviceInfo> devices);
    void setHistory(const std::vector<CaptureRecord>& records);
    void addCapture(const CaptureRecord& record);
    void log(LogLevel level, std::string message);

    void setCalibrationSessions(std::vector<CalibrationSessionInfo> sessions);
    void setCalibrationSamples(const std::vector<CalibrationSample>& samples);
    void setPatternConfig(const PatternConfig& config);
    void setCalibrationNotice(LogLevel level, std::string message);

    PanelActions draw(const PanelContext& context);

    CameraRequest requestedSettings() const;
    const DeviceInfo* leftDevice() const;
    const DeviceInfo* rightDevice() const;
    bool hasValidCameraSelection() const;
    AppTab activeTab() const { return activeTab_; }
    PatternConfig patternConfig() const;
    std::string selectedCalibrationSessionPath() const { return selectedSessionDirectory_; }
    std::string offlineLeftPath() const { return std::string(offlineLeftPath_); }
    std::string offlineRightPath() const { return std::string(offlineRightPath_); }

private:
    void drawSidebar(const PanelContext& context, PanelActions& actions);
    void drawCaptureTab(const PanelContext& context, PanelActions& actions);
    void drawCalibrationTab(const PanelContext& context, PanelActions& actions);
    void drawViewers(const PanelContext& context, float height);
    void drawCameraView(
        const char* id,
        const char* label,
        const PanelCameraView& view,
        const PanelContext& context,
        bool calibrationMode);
    void drawCalibrationViewers(const PanelContext& context, float height);
    void drawCalibrationControls(const PanelContext& context, PanelActions& actions, float height);
    void drawCalibrationDataset(const PanelContext& context, PanelActions& actions, float height);
    void drawBottomPanels(const PanelContext& context, float height);
    void drawStatusBar(const PanelContext& context);
    std::string deviceLabel(int slot) const;
    int findDeviceSlot(const std::string& deviceId) const;

    int leftSlot_ = -1;
    int rightSlot_ = -1;
    int resolutionIndex_ = 0;
    int fpsIndex_ = 0;
    bool requestMjpeg_ = true;
    bool scanned_ = false;
    std::filesystem::path dataRoot_ = "data/captures";

    AppTab activeTab_ = AppTab::Capture;

    int patternColumns_ = 9;
    int patternRows_ = 6;
    double patternSquareSizeMm_ = 25.0;
    char offlineLeftPath_[512] = {};
    char offlineRightPath_[512] = {};

    std::vector<CalibrationSessionInfo> calibrationSessions_;
    std::vector<CalibrationSample> calibrationSamples_;
    std::string selectedSessionDirectory_;
    LogLevel calibrationNoticeLevel_ = LogLevel::Info;
    std::string calibrationNotice_;

    std::vector<DeviceInfo> detectedDevices_;
    std::deque<LogEntry> logs_;
    std::deque<CaptureRecord> history_;
};
