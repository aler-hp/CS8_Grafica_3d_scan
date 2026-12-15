#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include <opencv2/core.hpp>

#include "CalibrationStorage.hpp"

enum class ProfileValidationStatus {
    Unvalidated,
    Validated,
    Failed,
    Invalidated
};

const char* profileValidationStatusText(ProfileValidationStatus status);

// Persistent intrinsic calibration of one physical camera. The profile is
// intentionally independent from left/right position so it can be reused
// across acquisition sessions and selected for either side.
struct CameraProfile {
    std::string id;
    std::string label;
    CameraIdentity hardware;

    int imageWidth = 0;
    int imageHeight = 0;
    CaptureConfiguration capture;

    std::string opticalConfiguration;
    std::string focusSetting;

    cv::Mat cameraMatrix;             // 3x3 CV_64F
    cv::Mat distortionCoefficients;   // 1x5 CV_64F: k1, k2, p1, p2, k3
    std::string calibrationModel = "pinhole_radial_tangential_5";
    int calibrationFlags = 0;

    std::string sourceSessionName;
    std::string sourceSessionDirectory;
    PatternConfig pattern;

    double rmsError = 0.0;
    double meanError = 0.0;
    double maxError = 0.0;
    std::vector<std::uint32_t> includedSampleIds;
    std::vector<std::uint32_t> excludedSampleIds;

    std::string calibrationDateUtc;
    ProfileValidationStatus validationStatus = ProfileValidationStatus::Unvalidated;
    std::string validationDateUtc;
    std::string validationMessage;

    // True when the intrinsics are structurally valid and have not been
    // invalidated or failed by independent validation.
    bool intrinsicsValid() const;
    bool usable() const;
};

struct ProfileCompatibility {
    bool compatible = false;
    bool intrinsicsUsable = false;
    bool hardwareIdentityMatches = false;
    bool hardwareIdentityMissing = false;
    bool resolutionMatches = false;
    bool confirmationRequired = false;
    std::vector<std::string> issues;

    bool hasIssues() const { return !issues.empty(); }
};

// Checks whether a profile can be reused for the current camera configuration.
// Hardware IDs and resolution are verified when available. Explicit user
// confirmation is required because optical/focus configuration cannot be read
// reliably from DirectShow/OpenCV; device indices are never used as identity.
ProfileCompatibility checkProfileCompatibility(
    const CameraProfile& profile,
    const CameraIdentity& currentIdentity,
    int expectedWidth,
    int expectedHeight,
    bool configurationConfirmed);

// Stores profiles as individual YAML files using OpenCV FileStorage. Existing
// profiles are never overwritten by saveNewProfile(); replaceProfile() is an
// explicit operation for invalidation/update workflows.
class CameraProfileStorage {
public:
    explicit CameraProfileStorage(std::filesystem::path root);

    CameraProfileStorage(const CameraProfileStorage&) = delete;
    CameraProfileStorage& operator=(const CameraProfileStorage&) = delete;

    bool initialize(std::string& error);
    const std::filesystem::path& root() const { return root_; }
    bool initialized() const { return initialized_; }

    std::vector<CameraProfile> listProfiles() const;

    bool loadProfile(
        const std::string& profileId,
        CameraProfile& profile,
        std::string& error) const;

    // Generates a unique profile id when profile.id is empty. Refuses to
    // overwrite an existing profile file.
    bool saveNewProfile(CameraProfile& profile, std::string& error) const;

    // Explicit overwrite of an existing profile (invalidate/replace workflow).
    bool replaceProfile(const CameraProfile& profile, std::string& error) const;

    static std::string formatSampleIdList(const std::vector<std::uint32_t>& ids);

private:
    bool profilePath(const std::string& profileId, std::filesystem::path& path) const;
    bool generateUniqueId(std::string& id) const;
    bool readProfileFile(
        const std::filesystem::path& file,
        CameraProfile& profile,
        std::string& error) const;
    bool writeProfileFile(
        const std::filesystem::path& target,
        const CameraProfile& profile,
        bool replaceExisting,
        std::string& error) const;

    std::filesystem::path root_;
    bool initialized_ = false;
};
