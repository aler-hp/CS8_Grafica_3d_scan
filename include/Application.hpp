#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <future>
#include <string>
#include <vector>

#include "CalibrationDetector.hpp"
#include "CalibrationStorage.hpp"
#include "CameraProfiles.hpp"
#include "CapturePanel.hpp"
#include "CaptureStorage.hpp"
#include "IntrinsicCalibration.hpp"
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
    std::vector<cv::Point2f> leftReprojectedCorners;
    std::vector<cv::Point2f> rightReprojectedCorners;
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
    struct CameraConfigurationSnapshot {
        CameraIdentity identity;
        int width = 0;
        int height = 0;
    };

    bool initialize();
    void shutdown();
    bool failInitialization(const std::string& message);

    void applyTheme();
    void loadFonts();

    PanelContext buildPanelContext() const;
    void handlePanelActions(const PanelActions& actions);
    void startCapture();
    void stopCapture();
    void resetLiveCalibrationDisplay();
    void scanCameras();
    void updateCapture(bool captureRequested);
    void saveCurrentPair();
    void handleAcquisitionFailure();
    void renderFrame();

    void refreshCalibrationSessions();
    void refreshCameraProfiles();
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
    bool createWorkflowSession(CalibrationSessionInfo& created, std::string& error);
    void openCalibrationSession(const std::string& directory);
    void saveCalibrationPair();
    void deleteCalibrationSample(std::uint32_t sampleId);
    void setCalibrationSampleExcluded(std::uint32_t sampleId, bool excluded);
    void inspectCalibrationSample(std::uint32_t sampleId);
    void setCalibrationNotice(LogLevel level, const std::string& message);

    void runIntrinsicCalibration();
    void runValidation();
    void saveCalibrationProfile(bool left);
    void recordValidationStatus(bool left);
    void invalidateSelectedProfile(bool left);
    void resetLatestCalibrationResults();
    void updateSampleCounts(CalibrationSessionInfo& info) const;
    void updateDisplayReprojectedCorners(std::uint32_t sampleId);
    void refreshCalibrationPreviewTextures();
    void syncCalibrationPreviewForProfileChanges();
    void writeCaptureSessionMetadata();

    CameraIdentity cameraIdentityFromDevice(const DeviceInfo* device) const;
    CameraConfigurationSnapshot cameraConfigurationSnapshot(bool left) const;
    CaptureConfiguration currentCaptureConfiguration(bool left) const;
    bool selectedProfilesCompatible(std::string& reason) const;
    const CameraProfile* findProfileById(const std::string& profileId) const;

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
    CameraProfileStorage profileStorage_;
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

    std::vector<CameraProfile> cameraProfiles_;
    bool hasLastCalibrationResults_ = false;
    IntrinsicCalibrationResult lastCalibrationLeft_;
    IntrinsicCalibrationResult lastCalibrationRight_;
    std::string lastCalibrationSessionDirectory_;
    std::vector<cv::Point2f> calibrationCoverageLeft_;
    std::vector<cv::Point2f> calibrationCoverageRight_;

    bool hasValidationResults_ = false;
    ValidationReport validationLeft_;
    ValidationReport validationRight_;
    std::string validationSessionDirectory_;

    bool calibrationUndistortedPreview_ = false;
    bool calibrationPreviewUndistorted_ = false;
    std::string previewTexturesLeftProfileId_;
    std::string previewTexturesRightProfileId_;
};
