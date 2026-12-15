#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <future>
#include <string>

#include "CalibrationDetector.hpp"
#include "CalibrationStorage.hpp"
#include "CapturePanel.hpp"
#include "CaptureStorage.hpp"
#include "StereoCapture.hpp"
#include "Texture2D.hpp"

struct GLFWwindow;

struct PendingCalibrationDetection {
    std::future<StereoDetection> future;
    cv::Mat left;
    cv::Mat right;
    PatternConfig pattern;
    std::uint64_t generation = 0;
    std::chrono::system_clock::time_point capturedAt{};
};

struct CalibrationDisplayState {
    bool hasImage = false;
    cv::Mat leftImage;
    cv::Mat rightImage;
    StereoDetection detection;
    PatternConfig pattern;
};

class Application {
public:
    explicit Application(std::filesystem::path captureRoot);
    ~Application();

    Application(const Application&) = delete;
    Application& operator=(const Application&) = delete;

    int run();

    const std::string& fatalError() const { return fatalError_; }

private:
    bool initialize();
    void shutdown();
    bool failInitialization(const std::string& message);

    void applyTheme();
    void loadFonts();

    PanelContext buildPanelContext() const;
    void handlePanelActions(const PanelActions& actions);
    void startCapture();
    void stopCapture();
    void scanCameras();
    void updateCapture(bool captureRequested);
    void saveCurrentPair();
    void handleAcquisitionFailure();
    void renderFrame();

    void refreshCalibrationSessions();
    void pollCalibrationDetection();
    void maybeStartCalibrationDetection();
    void launchCalibrationDetection(
        const cv::Mat& left,
        const cv::Mat& right,
        const PatternConfig& pattern,
        std::uint64_t generation,
        std::chrono::system_clock::time_point capturedAt);
    bool hasCurrentPendingDetection() const;
    void invalidateCalibrationDisplayForPattern();
    void loadOfflineCalibrationPair(const std::string& leftPath, const std::string& rightPath);
    void useLiveCalibrationSource();
    void newCalibrationSession();
    void openCalibrationSession(const std::string& directory);
    void saveCalibrationPair();
    void deleteCalibrationSample(std::uint32_t sampleId);
    void inspectCalibrationSample(std::uint32_t sampleId);
    void setCalibrationNotice(LogLevel level, const std::string& message);

    static void glfwErrorCallback(int error, const char* description);
    std::string glString(unsigned int name) const;

    std::filesystem::path captureRoot_;

    GLFWwindow* window_ = nullptr;
    bool glfwInitialized_ = false;
    bool imguiContextCreated_ = false;
    bool imguiGlfwBackendInitialized_ = false;
    bool imguiOpenGlBackendInitialized_ = false;

    StereoCapture capture_;
    CaptureStorage storage_;
    CalibrationStorage calibrationStorage_;
    CapturePanel panel_;
    Texture2D leftTexture_;
    Texture2D rightTexture_;
    Texture2D calibrationLeftTexture_;
    Texture2D calibrationRightTexture_;

    bool storageReady_ = false;
    std::uint32_t consecutiveFailures_ = 0;
    double lastSuccessfulFrameTime_ = 0.0;
    float dpiScale_ = 1.0f;
    std::string fatalError_;

    CalibrationSourceKind calibrationSource_ = CalibrationSourceKind::Live;
    std::uint64_t calibrationGeneration_ = 0;
    PendingCalibrationDetection pendingCalibration_;
    CalibrationDisplayState calibrationDisplay_;
    std::chrono::system_clock::time_point calibrationCapturedAt_{};
    bool offlineDetectionNeeded_ = false;

    std::vector<CalibrationSessionInfo> calibrationSessions_;
    bool hasActiveCalibrationSession_ = false;
    CalibrationSessionInfo activeCalibrationSession_;
    std::vector<CalibrationSample> activeCalibrationSamples_;
    std::uint32_t inspectedCalibrationSampleId_ = 0;
};
