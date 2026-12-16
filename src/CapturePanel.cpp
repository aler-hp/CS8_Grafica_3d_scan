#include "CapturePanel.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <iomanip>
#include <sstream>
#include <string>
#include <utility>

#include <imgui.h>

namespace {

struct ResolutionPreset {
    int width;
    int height;
    const char* label;
};

constexpr std::array<ResolutionPreset, 5> kResolutions = { {
    { 1920, 1080, "1920 x 1080 (Full HD)" },
    { 1280, 720, "1280 x 720 (HD)" },
    { 1024, 768, "1024 x 768" },
    { 800, 600, "800 x 600" },
    { 640, 480, "640 x 480" },
} };

struct FpsPreset {
    double fps;
    const char* label;
};

constexpr std::array<FpsPreset, 6> kFrameRates = { {
    { 30.0, "30 fps" },
    { 25.0, "25 fps" },
    { 20.0, "20 fps" },
    { 15.0, "15 fps" },
    { 10.0, "10 fps" },
    { 5.0, "5 fps" },
} };

constexpr std::size_t kMaxLogEntries = 500;
constexpr std::size_t kMaxHistoryEntries = 200;

constexpr ImVec4 kAccent = ImVec4(0.47f, 0.70f, 0.62f, 1.0f);
constexpr ImVec4 kTextMuted = ImVec4(0.52f, 0.55f, 0.57f, 1.0f);
constexpr ImVec4 kSuccess = ImVec4(0.47f, 0.76f, 0.56f, 1.0f);
constexpr ImVec4 kWarning = ImVec4(0.88f, 0.70f, 0.36f, 1.0f);
constexpr ImVec4 kError = ImVec4(0.90f, 0.45f, 0.45f, 1.0f);

constexpr ImU32 kDotConnected = IM_COL32(120, 194, 143, 255);
constexpr ImU32 kDotWarning = IM_COL32(224, 178, 92, 255);
constexpr ImU32 kDotError = IM_COL32(229, 115, 115, 255);
constexpr ImU32 kDotIdle = IM_COL32(120, 126, 132, 255);

std::string formatFps(double fps)
{
    if (!std::isfinite(fps) || fps <= 0.0) {
        return "n/a";
    }

    std::ostringstream stream;
    stream << std::fixed << std::setprecision(1) << fps;
    return stream.str();
}

std::string formatLocalTimeNow()
{
    const std::time_t now = std::time(nullptr);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif

    char buffer[16] = {};
    std::strftime(buffer, sizeof(buffer), "%H:%M:%S", &local);
    return std::string(buffer);
}

std::string displayTimestamp(const std::string& isoTimestamp)
{
    if (isoTimestamp.size() < 19) {
        return isoTimestamp;
    }

    std::string result = isoTimestamp.substr(0, 19);
    result[10] = ' ';
    return result;
}

ImVec2 fitSize(const ImVec2& available, int imageWidth, int imageHeight)
{
    if (imageWidth <= 0 || imageHeight <= 0) {
        return available;
    }

    const float aspect = static_cast<float>(imageWidth) / static_cast<float>(imageHeight);
    float width = available.x;
    float height = width / aspect;
    if (height > available.y) {
        height = available.y;
        width = height * aspect;
    }

    return ImVec2(std::max(width, 1.0f), std::max(height, 1.0f));
}

void statusDot(ImU32 color)
{
    const float lineHeight = ImGui::GetTextLineHeight();
    const ImVec2 position = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddCircleFilled(
        ImVec2(position.x + 5.0f, position.y + lineHeight * 0.5f),
        4.0f,
        color,
        16);
    ImGui::Dummy(ImVec2(14.0f, lineHeight));
}

ImVec4 colorFromU32(ImU32 color)
{
    return ImGui::ColorConvertU32ToFloat4(color);
}

const char* streamStatusText(const PanelCameraView& view, const PanelContext& context)
{
    if (!context.running) {
        return "Stopped";
    }
    if (!view.connected) {
        return "Not connected";
    }
    if (!view.hasFrame) {
        return "Waiting for frames";
    }
    if (context.streamStalled) {
        return "No new frames";
    }
    return "Streaming";
}

ImU32 streamStatusColor(const PanelCameraView& view, const PanelContext& context)
{
    if (!context.running) {
        return kDotIdle;
    }
    if (!view.connected) {
        return kDotError;
    }
    if (!view.hasFrame || context.streamStalled) {
        return kDotWarning;
    }
    return kDotConnected;
}

bool samePhysicalDevice(const DeviceInfo& a, const DeviceInfo& b)
{
    if (!a.deviceId.empty() && !b.deviceId.empty()) {
        return a.deviceId == b.deviceId;
    }
    return a.backendId == b.backendId && a.index == b.index;
}

bool isLikelyVirtualCamera(const DeviceInfo& device)
{
    std::string name = device.name;
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return name.find("virtual") != std::string::npos;
}

void copyText(char* destination, std::size_t size, const std::string& text)
{
    if (destination == nullptr || size == 0) {
        return;
    }
    std::snprintf(destination, size, "%s", text.c_str());
}

std::string formatCameraMatrixText(const cv::Mat& matrix)
{
    if (matrix.rows != 3 || matrix.cols != 3 || matrix.type() != CV_64F) {
        return "n/a";
    }
    std::ostringstream stream;
    stream << std::fixed << std::setprecision(4);
    for (int row = 0; row < 3; ++row) {
        if (row != 0) {
            stream << '\n';
        }
        stream << "[ ";
        for (int column = 0; column < 3; ++column) {
            if (column != 0) {
                stream << ", ";
            }
            stream << matrix.at<double>(row, column);
        }
        stream << " ]";
    }
    return stream.str();
}

std::string formatDistortionText(const cv::Mat& distortion)
{
    if (distortion.empty() || distortion.type() != CV_64F) {
        return "n/a";
    }
    std::ostringstream stream;
    stream << std::fixed << std::setprecision(6);
    const int coefficientCount = static_cast<int>(distortion.total());
    for (int i = 0; i < coefficientCount; ++i) {
        if (i != 0) {
            stream << ", ";
        }
        stream << distortion.at<double>(i);
    }
    return stream.str();
}

const char* workflowModeLabel(CalibrationWorkflowMode mode)
{
    switch (mode) {
    case CalibrationWorkflowMode::QuickRecalibration:
        return "Quick Recalibration (preparation)";
    case CalibrationWorkflowMode::ValidationOnly:
        return "Validation Only";
    case CalibrationWorkflowMode::FullCalibration:
    default:
        return "Full Calibration";
    }
}

} // namespace

void CapturePanel::setDataRoot(const std::filesystem::path& root)
{
    dataRoot_ = root;
}

void CapturePanel::setDetectedDevices(std::vector<DeviceInfo> devices)
{
    std::string previousLeftId;
    std::string previousRightId;
    if (const DeviceInfo* previousLeft = leftDevice()) {
        previousLeftId = previousLeft->deviceId;
    }
    if (const DeviceInfo* previousRight = rightDevice()) {
        previousRightId = previousRight->deviceId;
    }

    detectedDevices_ = std::move(devices);
    scanned_ = true;

    leftSlot_ = findDeviceSlot(previousLeftId);
    rightSlot_ = findDeviceSlot(previousRightId);

    const bool preserved =
        leftSlot_ >= 0 && rightSlot_ >= 0 && leftSlot_ != rightSlot_ &&
        !samePhysicalDevice(
            detectedDevices_[static_cast<std::size_t>(leftSlot_)],
            detectedDevices_[static_cast<std::size_t>(rightSlot_)]);
    if (preserved) {
        return;
    }

    // Initial default: prefer physical cameras over virtual ones so that the two
    // real USB devices are preselected even when OBS/EShare virtual cameras exist.
    // This only affects default selection; every detected device stays visible.
    std::vector<int> preferredSlots;
    for (int slot = 0; slot < static_cast<int>(detectedDevices_.size()); ++slot) {
        if (!isLikelyVirtualCamera(detectedDevices_[static_cast<std::size_t>(slot)])) {
            preferredSlots.push_back(slot);
        }
    }
    if (preferredSlots.size() < 2) {
        preferredSlots.clear();
        for (int slot = 0; slot < static_cast<int>(detectedDevices_.size()); ++slot) {
            if (detectedDevices_[static_cast<std::size_t>(slot)].available) {
                preferredSlots.push_back(slot);
            }
        }
    }
    if (preferredSlots.size() < 2) {
        preferredSlots.clear();
        for (int slot = 0; slot < static_cast<int>(detectedDevices_.size()); ++slot) {
            preferredSlots.push_back(slot);
        }
    }

    leftSlot_ = preferredSlots.size() > 0 ? preferredSlots[0] : -1;
    rightSlot_ = preferredSlots.size() > 1 ? preferredSlots[1] : -1;
}

void CapturePanel::setHistory(const std::vector<CaptureRecord>& records)
{
    history_.clear();

    std::vector<CaptureRecord> sorted = records;
    std::sort(sorted.begin(), sorted.end(), [](const CaptureRecord& a, const CaptureRecord& b) {
        return a.id < b.id;
    });

    for (auto it = sorted.rbegin(); it != sorted.rend() && history_.size() < kMaxHistoryEntries; ++it) {
        history_.push_back(*it);
    }
}

void CapturePanel::addCapture(const CaptureRecord& record)
{
    history_.push_front(record);
    while (history_.size() > kMaxHistoryEntries) {
        history_.pop_back();
    }
}

void CapturePanel::log(LogLevel level, std::string message)
{
    logs_.push_back(LogEntry{ formatLocalTimeNow(), level, std::move(message) });
    while (logs_.size() > kMaxLogEntries) {
        logs_.pop_front();
    }
}

void CapturePanel::setCalibrationSessions(std::vector<CalibrationSessionInfo> sessions)
{
    calibrationSessions_ = std::move(sessions);

    if (!selectedSessionDirectory_.empty()) {
        const bool stillExists = std::any_of(
            calibrationSessions_.begin(),
            calibrationSessions_.end(),
            [this](const CalibrationSessionInfo& session) {
                return session.directory.generic_string() == selectedSessionDirectory_;
            });
        if (!stillExists) {
            selectedSessionDirectory_.clear();
        }
    }

    if (selectedSessionDirectory_.empty() && !calibrationSessions_.empty()) {
        selectedSessionDirectory_ = calibrationSessions_.back().directory.generic_string();
    }
}

void CapturePanel::setCalibrationSamples(const std::vector<CalibrationSample>& samples)
{
    calibrationSamples_ = samples;
}

void CapturePanel::setPatternConfig(const PatternConfig& config)
{
    patternColumns_ = config.columns;
    patternRows_ = config.rows;
    patternSquareSizeMm_ = config.squareSizeMm;
}

void CapturePanel::setCalibrationNotice(LogLevel level, std::string message)
{
    calibrationNoticeLevel_ = level;
    calibrationNotice_ = std::move(message);
}

void CapturePanel::setCameraProfiles(std::vector<CameraProfile> profiles)
{
    cameraProfiles_ = std::move(profiles);
    auto exists = [this](const std::string& id) {
        return std::any_of(
            cameraProfiles_.begin(),
            cameraProfiles_.end(),
            [&id](const CameraProfile& profile) { return profile.id == id; });
    };
    if (!leftProfileId_.empty() && !exists(leftProfileId_)) {
        leftProfileId_.clear();
    }
    if (!rightProfileId_.empty() && !exists(rightProfileId_)) {
        rightProfileId_.clear();
    }
    if (!selectedProfileDetailsId_.empty() && !exists(selectedProfileDetailsId_)) {
        selectedProfileDetailsId_.clear();
    }
    if (selectedProfileDetailsId_.empty() && !cameraProfiles_.empty()) {
        selectedProfileDetailsId_ = cameraProfiles_.front().id;
    }
}

void CapturePanel::setWorkflowMode(CalibrationWorkflowMode mode)
{
    if (workflowMode_ != mode) {
        workflowMode_ = mode;
        configurationConfirmed_ = false;
    }
}

void CapturePanel::setSelectedProfiles(
    const std::string& leftProfileId,
    const std::string& rightProfileId)
{
    if (leftProfileId_ != leftProfileId || rightProfileId_ != rightProfileId) {
        configurationConfirmed_ = false;
    }
    leftProfileId_ = leftProfileId;
    rightProfileId_ = rightProfileId;
    if (!leftProfileId_.empty() && findProfile(leftProfileId_) != nullptr) {
        selectedProfileDetailsId_ = leftProfileId_;
    } else if (!rightProfileId_.empty() && findProfile(rightProfileId_) != nullptr) {
        selectedProfileDetailsId_ = rightProfileId_;
    }
}

void CapturePanel::selectProfileForSide(bool left, const std::string& profileId)
{
    if (!profileId.empty() && findProfile(profileId) == nullptr) {
        return;
    }
    if (left) {
        leftProfileId_ = profileId;
    } else {
        rightProfileId_ = profileId;
    }
    configurationConfirmed_ = false;
    if (!profileId.empty()) {
        selectedProfileDetailsId_ = profileId;
    }
}

void CapturePanel::setRigConfiguration(const RigConfiguration& rig)
{
    rigHasBaseline_ = rig.hasBaseline;
    rigBaselineMm_ = std::isfinite(rig.baselineMm) ? std::max(rig.baselineMm, 0.0) : 0.0;
    rigHasWorkingDistance_ = rig.hasWorkingDistance;
    rigWorkingDistanceMm_ = std::isfinite(rig.workingDistanceMm)
        ? std::max(rig.workingDistanceMm, 0.0)
        : 0.0;
    copyText(rigPositioning_, sizeof(rigPositioning_), rig.cameraPositioning);
    copyText(rigNotes_, sizeof(rigNotes_), rig.notes);
}

RigConfiguration CapturePanel::rigConfiguration() const
{
    RigConfiguration rig;
    rig.hasBaseline = rigHasBaseline_ && std::isfinite(rigBaselineMm_) && rigBaselineMm_ > 0.0;
    rig.baselineMm = rig.hasBaseline ? rigBaselineMm_ : 0.0;
    rig.hasWorkingDistance =
        rigHasWorkingDistance_ && std::isfinite(rigWorkingDistanceMm_) && rigWorkingDistanceMm_ > 0.0;
    rig.workingDistanceMm = rig.hasWorkingDistance ? rigWorkingDistanceMm_ : 0.0;
    rig.cameraPositioning = rigPositioning_;
    rig.notes = rigNotes_;
    return rig;
}

std::string CapturePanel::profileLabel(bool left) const
{
    return left ? std::string(profileLabelLeft_) : std::string(profileLabelRight_);
}

std::string CapturePanel::profileOpticalConfiguration(bool left) const
{
    return left ? std::string(opticalLeft_) : std::string(opticalRight_);
}

std::string CapturePanel::profileFocusSetting(bool left) const
{
    return left ? std::string(focusLeft_) : std::string(focusRight_);
}

bool CapturePanel::replaceSelectedProfile(bool left) const
{
    return left ? replaceLeftProfile_ : replaceRightProfile_;
}

const CameraProfile* CapturePanel::findProfile(const std::string& profileId) const
{
    if (profileId.empty()) {
        return nullptr;
    }
    const auto found = std::find_if(
        cameraProfiles_.begin(),
        cameraProfiles_.end(),
        [&profileId](const CameraProfile& profile) { return profile.id == profileId; });
    return found == cameraProfiles_.end() ? nullptr : &(*found);
}

const ProfileCompatibility* CapturePanel::findCompatibility(
    const std::vector<ProfileCompatibilityEntry>& entries,
    const std::string& profileId) const
{
    if (profileId.empty()) {
        return nullptr;
    }
    const auto found = std::find_if(
        entries.begin(),
        entries.end(),
        [&profileId](const ProfileCompatibilityEntry& entry) {
            return entry.profileId == profileId;
        });
    return found == entries.end() ? nullptr : &found->compatibility;
}

PatternConfig CapturePanel::patternConfig() const
{
    PatternConfig config;
    config.columns = patternColumns_;
    config.rows = patternRows_;
    config.squareSizeMm = patternSquareSizeMm_;
    return config;
}

CameraRequest CapturePanel::requestedSettings() const
{
    const ResolutionPreset& resolution = kResolutions[resolutionIndex_];
    const FpsPreset& frameRate = kFrameRates[fpsIndex_];

    CameraRequest request;
    request.width = resolution.width;
    request.height = resolution.height;
    request.fps = frameRate.fps;
    request.requestMjpeg = requestMjpeg_;
    return request;
}

const DeviceInfo* CapturePanel::leftDevice() const
{
    if (leftSlot_ < 0 || leftSlot_ >= static_cast<int>(detectedDevices_.size())) {
        return nullptr;
    }
    return &detectedDevices_[static_cast<std::size_t>(leftSlot_)];
}

const DeviceInfo* CapturePanel::rightDevice() const
{
    if (rightSlot_ < 0 || rightSlot_ >= static_cast<int>(detectedDevices_.size())) {
        return nullptr;
    }
    return &detectedDevices_[static_cast<std::size_t>(rightSlot_)];
}

bool CapturePanel::hasValidCameraSelection() const
{
    const DeviceInfo* left = leftDevice();
    const DeviceInfo* right = rightDevice();
    if (left == nullptr || right == nullptr) {
        return false;
    }
    if (!left->available || !right->available) {
        return false;
    }
    return !samePhysicalDevice(*left, *right);
}

int CapturePanel::findDeviceSlot(const std::string& deviceId) const
{
    if (deviceId.empty()) {
        return -1;
    }
    for (int slot = 0; slot < static_cast<int>(detectedDevices_.size()); ++slot) {
        if (detectedDevices_[static_cast<std::size_t>(slot)].deviceId == deviceId) {
            return slot;
        }
    }
    return -1;
}

PanelActions CapturePanel::draw(const PanelContext& context)
{
    PanelActions actions;

    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    ImGui::Begin(
        "##StereoScannerRoot",
        nullptr,
        ImGuiWindowFlags_NoDecoration |
            ImGuiWindowFlags_NoMove |
            ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoBringToFrontOnFocus);

    const float sidebarWidth = ImGui::GetFontSize() * 22.0f;

    ImGui::BeginChild("##Sidebar", ImVec2(sidebarWidth, 0.0f), ImGuiChildFlags_Borders);
    drawSidebar(context, actions);
    ImGui::EndChild();

    ImGui::SameLine();

    ImGui::BeginChild(
        "##MainArea",
        ImVec2(0.0f, 0.0f),
        ImGuiChildFlags_None,
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    {
        const float spacing = ImGui::GetStyle().ItemSpacing.y;
        const float statusHeight =
            ImGui::GetTextLineHeight() + ImGui::GetStyle().ItemSpacing.y * 2.0f + 2.0f;
        const float contentHeight = -(statusHeight + spacing);

        if (ImGui::BeginTabBar("##MainTabs", ImGuiTabBarFlags_None)) {
            if (ImGui::BeginTabItem("Capture")) {
                activeTab_ = AppTab::Capture;
                ImGui::BeginChild(
                    "##CaptureTabContent",
                    ImVec2(0.0f, contentHeight),
                    ImGuiChildFlags_None,
                    ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
                drawCaptureTab(context, actions);
                ImGui::EndChild();
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Calibration")) {
                activeTab_ = AppTab::Calibration;
                ImGui::BeginChild(
                    "##CalibrationTabContent",
                    ImVec2(0.0f, contentHeight),
                    ImGuiChildFlags_None,
                    ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
                drawCalibrationTab(context, actions);
                ImGui::EndChild();
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }

        drawStatusBar(context);
    }
    ImGui::EndChild();

    const ImGuiIO& io = ImGui::GetIO();
    const bool canCapture =
        context.running &&
        context.storageReady &&
        context.left.hasFrame &&
        context.right.hasFrame;
    const bool popupOpen = ImGui::IsPopupOpen(
        nullptr,
        ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);

    if (activeTab_ == AppTab::Capture &&
        canCapture &&
        !popupOpen &&
        !io.WantTextInput &&
        !ImGui::IsAnyItemActive() &&
        ImGui::IsKeyPressed(ImGuiKey_Space, false)) {
        actions.capturePair = true;
    }

    ImGui::End();
    return actions;
}

void CapturePanel::drawCaptureTab(const PanelContext& context, PanelActions& /*actions*/)
{
    const ImVec2 available = ImGui::GetContentRegionAvail();
    const float spacing = ImGui::GetStyle().ItemSpacing.y;
    const float line = ImGui::GetTextLineHeightWithSpacing();
    const float bottomHeight = std::clamp(available.y * 0.29f, line * 9.0f, line * 16.0f);
    float viewerHeight = available.y - bottomHeight - spacing;
    viewerHeight = std::max(viewerHeight, line * 10.0f);

    drawViewers(context, viewerHeight);
    drawBottomPanels(context, bottomHeight);
}

void CapturePanel::drawCalibrationTab(const PanelContext& context, PanelActions& actions)
{
    const ImVec2 available = ImGui::GetContentRegionAvail();
    const float spacing = ImGui::GetStyle().ItemSpacing.y;
    const float line = ImGui::GetTextLineHeightWithSpacing();
    const float bottomHeight = std::clamp(available.y * 0.44f, line * 10.0f, line * 22.0f);
    float viewerHeight = available.y - bottomHeight - spacing;
    viewerHeight = std::max(viewerHeight, line * 10.0f);

    drawCalibrationViewers(context, viewerHeight);

    const float columnSpacing = ImGui::GetStyle().ItemSpacing.x;
    const float controlsWidth = std::max(
        (ImGui::GetContentRegionAvail().x - columnSpacing) * 0.43f,
        280.0f);

    ImGui::BeginChild("##CalibrationControls", ImVec2(controlsWidth, bottomHeight), ImGuiChildFlags_Borders);
    drawCalibrationControls(context, actions, bottomHeight);
    ImGui::EndChild();

    ImGui::SameLine();

    ImGui::BeginChild("##CalibrationDataset", ImVec2(0.0f, bottomHeight), ImGuiChildFlags_Borders);
    drawCalibrationDataset(context, actions, bottomHeight);
    ImGui::EndChild();
}

void CapturePanel::drawSidebar(const PanelContext& context, PanelActions& actions)
{
    ImGui::PushStyleVar(
        ImGuiStyleVar_ItemSpacing,
        ImVec2(ImGui::GetStyle().ItemSpacing.x, ImGui::GetFontSize() * 0.28f));

    ImGui::PushStyleColor(ImGuiCol_Text, kAccent);
    ImGui::TextUnformatted("STEREO SCANNER");
    ImGui::PopStyleColor();

    ImGui::SeparatorText("Cameras");

    auto drawCameraCombo = [&](const char* id, int& targetSlot, int otherSlot) {
        ImGui::SetNextItemWidth(-FLT_MIN);
        const std::string preview = deviceLabel(targetSlot);
        if (ImGui::BeginCombo(id, preview.c_str())) {
            if (detectedDevices_.empty()) {
                ImGui::BeginDisabled();
                ImGui::Selectable(scanned_ ? "No cameras detected" : "Press Rescan cameras");
                ImGui::EndDisabled();
            } else {
                const DeviceInfo* otherDevice =
                    (otherSlot >= 0 && otherSlot < static_cast<int>(detectedDevices_.size()))
                        ? &detectedDevices_[static_cast<std::size_t>(otherSlot)]
                        : nullptr;
                for (int slot = 0; slot < static_cast<int>(detectedDevices_.size()); ++slot) {
                    const DeviceInfo& device = detectedDevices_[static_cast<std::size_t>(slot)];
                    const bool sameAsOther =
                        otherDevice != nullptr &&
                        (slot == otherSlot || samePhysicalDevice(device, *otherDevice));
                    const bool disabled = sameAsOther || !device.available;
                    const std::string label = deviceLabel(slot);
                    if (ImGui::Selectable(
                            label.c_str(),
                            slot == targetSlot,
                            disabled ? ImGuiSelectableFlags_Disabled : 0)) {
                        targetSlot = slot;
                    }
                    if (disabled && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                        if (sameAsOther) {
                            ImGui::SetTooltip("This device is already assigned to the other position.");
                        } else {
                            ImGui::SetTooltip(
                                "Device unavailable (in use or not responding). "
                                "Close other camera applications and rescan.");
                        }
                    }
                }
            }
            ImGui::EndCombo();
        }
    };

    ImGui::BeginDisabled(context.running);
    ImGui::TextUnformatted("Left camera");
    drawCameraCombo("##LeftCamera", leftSlot_, rightSlot_);
    ImGui::TextUnformatted("Right camera");
    drawCameraCombo("##RightCamera", rightSlot_, leftSlot_);
    ImGui::EndDisabled();
    if (context.running) {
        ImGui::TextWrapped("Stop capture to change camera selection.");
    }

    if (scanned_ && detectedDevices_.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, kError);
        ImGui::TextWrapped("No cameras detected. Connect the cameras and rescan.");
        ImGui::PopStyleColor();
    } else if (!detectedDevices_.empty() && !hasValidCameraSelection()) {
        ImGui::PushStyleColor(ImGuiCol_Text, kError);
        ImGui::TextWrapped("Select two different available cameras.");
        ImGui::PopStyleColor();
    }

    auto drawAcceptedStatus = [&](const PanelCameraView& view, const char* side) {
        if (!context.running) {
            ImGui::TextDisabled("%s: not started", side);
            return;
        }

        const ImU32 dotColor = streamStatusColor(view, context);
        statusDot(dotColor);
        ImGui::SameLine(0.0f, 0.0f);
        ImGui::TextColored(
            colorFromU32(dotColor),
            "%s: %s",
            side,
            streamStatusText(view, context));

        if (view.connected) {
            ImGui::Indent(14.0f);
            ImGui::TextDisabled(
                "%d x %d | %s | %s",
                view.frameWidth,
                view.frameHeight,
                view.fourcc.c_str(),
                view.backend.c_str());
            ImGui::TextDisabled(
                "%s fps reported | %s fps live",
                formatFps(view.reportedFps).c_str(),
                formatFps(context.measuredFps).c_str());
            ImGui::Unindent(14.0f);
        }
    };

    ImGui::Spacing();
    drawAcceptedStatus(context.left, "Left");
    ImGui::Spacing();
    drawAcceptedStatus(context.right, "Right");

    ImGui::Spacing();
    ImGui::BeginDisabled(context.running);
    if (ImGui::Button("Rescan cameras", ImVec2(-FLT_MIN, 0.0f))) {
        actions.scanDevices = true;
    }
    ImGui::EndDisabled();
    if (context.running) {
        ImGui::TextWrapped("Stop capture before scanning.");
    } else if (scanned_) {
        const std::size_t count = detectedDevices_.size();
        if (count == 0) {
            ImGui::TextWrapped("%s reported no cameras.", StereoCapture::platformBackendName());
        } else {
            ImGui::TextDisabled(
                "%zu %s detected via %s.",
                count,
                count == 1 ? "camera" : "cameras",
                StereoCapture::platformBackendName());
        }
    } else {
        ImGui::TextWrapped("Detects %s devices and verifies availability.", StereoCapture::platformBackendName());
    }

    ImGui::SeparatorText("Capture settings");

    ImGui::BeginDisabled(context.running);

    ImGui::TextUnformatted("Resolution");
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::BeginCombo("##Resolution", kResolutions[resolutionIndex_].label)) {
        for (int index = 0; index < static_cast<int>(kResolutions.size()); ++index) {
            if (ImGui::Selectable(kResolutions[index].label, index == resolutionIndex_)) {
                resolutionIndex_ = index;
            }
        }
        ImGui::EndCombo();
    }

    ImGui::TextUnformatted("Frame rate");
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::BeginCombo("##FrameRate", kFrameRates[fpsIndex_].label)) {
        for (int index = 0; index < static_cast<int>(kFrameRates.size()); ++index) {
            if (ImGui::Selectable(kFrameRates[index].label, index == fpsIndex_)) {
                fpsIndex_ = index;
            }
        }
        ImGui::EndCombo();
    }

    ImGui::Checkbox("Request MJPEG", &requestMjpeg_);
    ImGui::EndDisabled();

    ImGui::TextWrapped("Accepted values are verified after starting.");

    ImGui::Spacing();
    const float buttonWidth =
        (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;

    ImGui::BeginDisabled(context.running || !hasValidCameraSelection());
    if (ImGui::Button("Start", ImVec2(buttonWidth, 0.0f))) {
        actions.startCameras = true;
    }
    ImGui::EndDisabled();

    ImGui::SameLine();

    ImGui::BeginDisabled(!context.running);
    if (ImGui::Button("Stop", ImVec2(buttonWidth, 0.0f))) {
        actions.stopCameras = true;
    }
    ImGui::EndDisabled();

    std::string captureBlockReason;
    if (!context.running) {
        captureBlockReason = "Start the cameras first.";
    } else if (!context.storageReady) {
        captureBlockReason = "Capture storage is not available.";
    } else if (!context.left.hasFrame || !context.right.hasFrame) {
        captureBlockReason = "Waiting for the first complete pair.";
    }
    const bool canCapture = captureBlockReason.empty();

    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.40f, 0.33f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.22f, 0.50f, 0.41f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.26f, 0.58f, 0.47f, 1.0f));
    ImGui::BeginDisabled(!canCapture);
    const char* captureLabel = activeTab_ == AppTab::Capture
        ? "Capture pair  (Space)"
        : "Capture pair";
    if (ImGui::Button(captureLabel, ImVec2(-FLT_MIN, ImGui::GetFrameHeight() * 1.6f))) {
        actions.capturePair = true;
    }
    ImGui::EndDisabled();
    ImGui::PopStyleColor(3);

    if (!canCapture) {
        ImGui::SetItemTooltip("%s", captureBlockReason.c_str());
    }

    ImGui::TextDisabled("Stored pairs");
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Text, kAccent);
    ImGui::Text("%zu", context.storedPairs);
    ImGui::PopStyleColor();

    if (context.storageReady) {
        ImGui::TextWrapped("%s", dataRoot_.generic_string().c_str());
        if (ImGui::IsItemHovered()) {
            std::error_code error;
            const std::filesystem::path absolute = std::filesystem::absolute(dataRoot_, error);
            ImGui::SetTooltip("%s", error ? dataRoot_.generic_string().c_str() : absolute.generic_string().c_str());
        }
    } else {
        ImGui::TextColored(kError, "Storage could not be initialized.");
        ImGui::TextDisabled("See the activity log for details.");
    }

    ImGui::PopStyleVar();
}

void CapturePanel::drawViewers(const PanelContext& context, float height)
{
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    const float width = (ImGui::GetContentRegionAvail().x - spacing) * 0.5f;

    ImGui::BeginChild(
        "##LeftViewer",
        ImVec2(width, height),
        ImGuiChildFlags_Borders,
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    drawCameraView("LeftViewer", "LEFT CAMERA", context.left, context, false);
    ImGui::EndChild();

    ImGui::SameLine();

    ImGui::BeginChild(
        "##RightViewer",
        ImVec2(0.0f, height),
        ImGuiChildFlags_Borders,
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    drawCameraView("RightViewer", "RIGHT CAMERA", context.right, context, false);
    ImGui::EndChild();
}

void CapturePanel::drawCalibrationViewers(const PanelContext& context, float height)
{
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    const float width = (ImGui::GetContentRegionAvail().x - spacing) * 0.5f;

    ImGui::BeginChild(
        "##CalibrationLeftViewer",
        ImVec2(width, height),
        ImGuiChildFlags_Borders,
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    drawCameraView("CalibrationLeftViewer", "LEFT CAMERA", context.calibrationLeft, context, true);
    ImGui::EndChild();

    ImGui::SameLine();

    ImGui::BeginChild(
        "##CalibrationRightViewer",
        ImVec2(0.0f, height),
        ImGuiChildFlags_Borders,
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    drawCameraView("CalibrationRightViewer", "RIGHT CAMERA", context.calibrationRight, context, true);
    ImGui::EndChild();
}

void CapturePanel::drawCameraView(
    const char* id,
    const char* label,
    const PanelCameraView& view,
    const PanelContext& context,
    bool calibrationMode)
{
    ImGui::PushID(id);

    ImU32 dotColor = kDotIdle;
    const char* statusText = "Idle";
    if (calibrationMode) {
        if (view.hasFrame && view.patternDetected) {
            dotColor = kDotConnected;
            statusText = "Pattern detected";
        } else if (context.calibrationPending) {
            dotColor = kDotWarning;
            statusText = "Detecting...";
        } else if (view.hasFrame) {
            dotColor = kDotError;
            statusText = "Pattern not detected";
        } else {
            dotColor = kDotIdle;
            statusText = "No image";
        }
    } else {
        dotColor = streamStatusColor(view, context);
        statusText = streamStatusText(view, context);
    }

    statusDot(dotColor);
    ImGui::SameLine(0.0f, 0.0f);

    ImGui::PushStyleColor(ImGuiCol_Text, kAccent);
    ImGui::TextUnformatted(label);
    ImGui::PopStyleColor();

    ImGui::SameLine();
    ImGui::TextColored(colorFromU32(dotColor), "%s", statusText);

    if (calibrationMode) {
        if (view.hasFrame) {
            ImGui::TextDisabled(
                "%d x %d  |  %s",
                view.frameWidth,
                view.frameHeight,
                context.calibrationSourceLabel.c_str());
            if (view.undistortedPreview) {
                ImGui::TextColored(kAccent, "Undistorted preview (original images preserved)");
            } else if (view.patternDetected) {
                ImGui::TextColored(
                    kSuccess,
                    "Detected corners: %d / %d",
                    view.detectedCorners,
                    view.expectedCorners);
                if (!view.reprojectedCorners.empty()) {
                    ImGui::TextDisabled("White/green: detected | Magenta crosses: reprojected");
                }
            } else if (context.calibrationPending) {
                ImGui::TextColored(kWarning, "Detection in progress...");
            } else {
                ImGui::TextColored(
                    kError,
                    "Detected corners: %d / %d",
                    view.detectedCorners,
                    view.expectedCorners);
            }
        } else {
            ImGui::TextDisabled(
                "%s",
                context.calibrationSourceLabel.empty()
                    ? "No calibration image"
                    : context.calibrationSourceLabel.c_str());
            ImGui::TextDisabled("Start the cameras or load an offline image pair.");
        }
    } else if (view.hasFrame) {
        ImGui::TextDisabled(
            "%d x %d  |  %s fps  |  %s",
            view.frameWidth,
            view.frameHeight,
            formatFps(context.measuredFps).c_str(),
            view.fourcc.c_str());
    } else if (context.running && view.connected) {
        ImGui::TextDisabled("Waiting for the first complete pair...");
    } else if (context.running) {
        ImGui::TextDisabled("Camera not connected.");
    } else {
        ImGui::TextDisabled("Capture stopped.");
    }

    ImGui::Separator();

    const ImVec2 available = ImGui::GetContentRegionAvail();
    const ImVec2 origin = ImGui::GetCursorScreenPos();

    if (view.hasFrame &&
        view.textureId != 0 &&
        view.textureWidth > 0 &&
        view.textureHeight > 0) {
        const ImVec2 imageSize = fitSize(available, view.textureWidth, view.textureHeight);
        const ImVec2 imagePosition = ImVec2(
            origin.x + (available.x - imageSize.x) * 0.5f,
            origin.y + (available.y - imageSize.y) * 0.5f);

        ImGui::SetCursorScreenPos(imagePosition);
        ImGui::Image(static_cast<ImTextureID>(view.textureId), imageSize);
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        drawList->AddRect(
            imagePosition,
            ImVec2(imagePosition.x + imageSize.x, imagePosition.y + imageSize.y),
            IM_COL32(64, 70, 74, 180));

        if (view.showDetection &&
            !view.corners.empty() &&
            view.frameWidth > 0 &&
            view.frameHeight > 0) {
            const float scaleX = imageSize.x / static_cast<float>(view.frameWidth);
            const float scaleY = imageSize.y / static_cast<float>(view.frameHeight);
            auto toScreen = [&](const cv::Point2f& point) {
                return ImVec2(
                    imagePosition.x + point.x * scaleX,
                    imagePosition.y + point.y * scaleY);
            };

            const ImU32 lineColor = view.patternDetected
                ? IM_COL32(96, 220, 150, 220)
                : IM_COL32(235, 190, 90, 220);

            const int columns = view.patternColumns;
            const int rows = view.patternRows;
            const int expected = columns * rows;
            if (columns >= 2 && rows >= 2 && static_cast<int>(view.corners.size()) == expected) {
                for (int row = 0; row < rows; ++row) {
                    for (int column = 0; column + 1 < columns; ++column) {
                        const int index = row * columns + column;
                        drawList->AddLine(
                            toScreen(view.corners[index]),
                            toScreen(view.corners[index + 1]),
                            lineColor,
                            1.5f);
                    }
                }
                for (int column = 0; column < columns; ++column) {
                    for (int row = 0; row + 1 < rows; ++row) {
                        const int index = row * columns + column;
                        drawList->AddLine(
                            toScreen(view.corners[index]),
                            toScreen(view.corners[index + columns]),
                            lineColor,
                            1.5f);
                    }
                }
            }

            for (std::size_t i = 0; i < view.corners.size(); ++i) {
                const ImVec2 point = toScreen(view.corners[i]);
                if (i == 0) {
                    drawList->AddCircleFilled(point, 5.5f, IM_COL32(255, 204, 72, 255), 16);
                    drawList->AddCircle(point, 6.5f, IM_COL32(30, 30, 30, 230), 16, 1.5f);
                } else {
                    drawList->AddCircleFilled(point, 3.2f, IM_COL32(250, 250, 250, 255), 12);
                    drawList->AddCircle(point, 4.4f, lineColor, 12, 1.5f);
                }
            }

            if (!view.corners.empty()) {
                const ImVec2 first = toScreen(view.corners.front());
                drawList->AddText(
                    ImVec2(first.x + 8.0f, first.y - 8.0f),
                    IM_COL32(255, 220, 110, 255),
                    "0");
            }
        }

        if (view.showDetection && !view.reprojectedCorners.empty() && view.frameWidth > 0 && view.frameHeight > 0) {
            const float scaleX = imageSize.x / static_cast<float>(view.frameWidth);
            const float scaleY = imageSize.y / static_cast<float>(view.frameHeight);
            for (const cv::Point2f& point : view.reprojectedCorners) {
                const ImVec2 screenPoint(
                    imagePosition.x + point.x * scaleX,
                    imagePosition.y + point.y * scaleY);
                const float half = 3.6f;
                drawList->AddLine(
                    ImVec2(screenPoint.x - half, screenPoint.y),
                    ImVec2(screenPoint.x + half, screenPoint.y),
                    IM_COL32(255, 96, 224, 245),
                    1.6f);
                drawList->AddLine(
                    ImVec2(screenPoint.x, screenPoint.y - half),
                    ImVec2(screenPoint.x, screenPoint.y + half),
                    IM_COL32(255, 96, 224, 245),
                    1.6f);
                drawList->AddCircle(
                    screenPoint,
                    4.8f,
                    IM_COL32(255, 96, 224, 190),
                    10,
                    1.2f);
            }
        }
    } else {
        const char* primary = "No signal";
        const char* secondary = "Start capture to see a preview.";

        if (calibrationMode) {
            primary = "No calibration image";
            secondary = context.calibrationPending
                ? "Detection is running in the background."
                : "Start the cameras or load an offline pair.";
        } else if (context.running && view.connected) {
            primary = "Waiting for frames";
            secondary = "The preview appears after a complete pair is retrieved.";
        } else if (context.running) {
            primary = "Camera not connected";
            secondary = "Check the device index and the activity log.";
        }

        const float primaryWidth = ImGui::CalcTextSize(primary).x;
        const float secondaryWidth = ImGui::CalcTextSize(secondary).x;
        const float lineHeight = ImGui::GetTextLineHeightWithSpacing();
        const float blockHeight = lineHeight * 2.0f;

        ImGui::SetCursorScreenPos(ImVec2(
            origin.x + std::max((available.x - primaryWidth) * 0.5f, 0.0f),
            origin.y + std::max((available.y - blockHeight) * 0.5f, 0.0f)));
        ImGui::TextDisabled("%s", primary);

        ImGui::SetCursorScreenPos(ImVec2(
            origin.x + std::max((available.x - secondaryWidth) * 0.5f, 0.0f),
            origin.y + std::max((available.y - blockHeight) * 0.5f + lineHeight, 0.0f)));
        ImGui::TextDisabled("%s", secondary);
    }

    ImGui::PopID();
}

namespace {

const char* compactSessionKindLabel(CalibrationSessionKind kind)
{
    switch (kind) {
    case CalibrationSessionKind::QuickStereoRecalibration:
        return "Quick prep";
    case CalibrationSessionKind::Validation:
        return "Validation";
    case CalibrationSessionKind::FullIntrinsic:
    default:
        return "Full";
    }
}

} // namespace

void CapturePanel::drawCalibrationControls(
    const PanelContext& context,
    PanelActions& actions,
    float /*height*/)
{
    if (!calibrationNotice_.empty()) {
        ImVec4 color = kTextMuted;
        switch (calibrationNoticeLevel_) {
        case LogLevel::Info:
            color = ImVec4(0.76f, 0.79f, 0.82f, 1.0f);
            break;
        case LogLevel::Success:
            color = kSuccess;
            break;
        case LogLevel::Warning:
            color = kWarning;
            break;
        case LogLevel::Error:
            color = kError;
            break;
        }
        ImGui::PushStyleColor(ImGuiCol_Text, color);
        ImGui::TextWrapped("%s", calibrationNotice_.c_str());
        ImGui::PopStyleColor();
        ImGui::Spacing();
    }

    ImGui::PushStyleColor(ImGuiCol_Text, kAccent);
    ImGui::TextUnformatted("CALIBRATION");
    ImGui::PopStyleColor();
    ImGui::Separator();

    ImGui::TextDisabled(
        "Source: %s",
        context.calibrationSourceLabel.empty() ? "none" : context.calibrationSourceLabel.c_str());
    if (context.calibrationPending) {
        ImGui::SameLine();
        ImGui::TextColored(kWarning, "| detection running");
    }

    drawWorkflowSection(context, actions);
    drawProfileSection(context, actions);

    ImGui::Spacing();
    bool undistorted = context.undistortedPreview;
    ImGui::BeginDisabled(!context.undistortedPreviewAvailable && !undistorted);
    if (ImGui::Checkbox("Undistorted preview (original vs corrected)", &undistorted)) {
        actions.setUndistortedPreview = true;
        actions.undistortedPreview = undistorted;
    }
    ImGui::EndDisabled();
    if (!context.undistortedPreviewAvailable) {
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            ImGui::SetTooltip("Select usable left and right camera profiles to preview undistortion.");
        }
    } else if (context.undistortedPreview) {
        ImGui::TextColored(kAccent, "Showing undistorted previews; overlays hidden; original captures are unchanged.");
    }

    switch (workflowMode_) {
    case CalibrationWorkflowMode::QuickRecalibration:
        drawQuickRecalibrationSection(context, actions);
        break;
    case CalibrationWorkflowMode::ValidationOnly:
        drawValidationSection(context, actions);
        break;
    case CalibrationWorkflowMode::FullCalibration:
    default:
        drawFullCalibrationSection(context, actions);
        break;
    }

    drawPatternSection(context, actions);
    drawOfflineSection(context, actions);
}

void CapturePanel::drawWorkflowSection(const PanelContext& context, PanelActions& /*actions*/)
{
    ImGui::SeparatorText("Workflow mode");
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::BeginCombo("##WorkflowMode", workflowModeLabel(workflowMode_))) {
        const CalibrationWorkflowMode modes[] = {
            CalibrationWorkflowMode::FullCalibration,
            CalibrationWorkflowMode::QuickRecalibration,
            CalibrationWorkflowMode::ValidationOnly
        };
        for (const CalibrationWorkflowMode mode : modes) {
            if (ImGui::Selectable(workflowModeLabel(mode), mode == workflowMode_)) {
                if (workflowMode_ != mode) {
                    workflowMode_ = mode;
                    configurationConfirmed_ = false;
                }
            }
        }
        ImGui::EndCombo();
    }

    if (context.hasActiveCalibrationSession) {
        ImGui::Text("Active dataset: %s", context.activeCalibrationSessionName.c_str());
        ImGui::TextDisabled(
            "%s | %s",
            CalibrationStorage::sessionKindText(context.activeCalibrationSessionKind),
            CalibrationStorage::sessionStatusText(context.activeCalibrationSessionStatus));
    } else {
        ImGui::TextDisabled("No active dataset. Saving a calibration pair creates one for the selected workflow.");
    }

    switch (workflowMode_) {
    case CalibrationWorkflowMode::QuickRecalibration:
        ImGui::TextWrapped(
            "Preparation after camera repositioning/remounting when compatible intrinsic profiles exist. "
            "Recommended reduced dataset: 5-10 diverse pairs initially, extending to 10-15 when necessary.");
        ImGui::TextColored(
            kWarning,
            "v0.3 scope: dataset preparation only. Stereo extrinsic calibration is PENDING and will be "
            "completed in v0.4 with cv::stereoCalibrate using fixed intrinsics.");
        if (context.hasActiveCalibrationSession &&
            context.activeCalibrationSessionKind == CalibrationSessionKind::QuickStereoRecalibration) {
            ImGui::TextColored(
                kAccent,
                "Active quick dataset: Pending extrinsic calibration (v0.4). Intrinsics preserved from profiles.");
        } else if (context.hasActiveCalibrationSession) {
            ImGui::TextColored(kWarning, "The active dataset is not a Quick Recalibration dataset.");
        }
        ImGui::TextDisabled(
            "Repositioning/remounting invalidates stereo extrinsics, not compatible intrinsics. "
            "Lighting changes alone do not invalidate intrinsics.");
        break;
    case CalibrationWorkflowMode::ValidationOnly:
        ImGui::TextWrapped(
            "Independent individual-camera validation with fixed selected profiles. "
            "Recommended: 2-3 independent pairs. Pose is estimated per image and reprojection errors are "
            "reported without modifying intrinsics.");
        ImGui::TextDisabled("Stereo geometry and epipolar validation are not part of v0.3.");
        if (context.hasActiveCalibrationSession &&
            context.activeCalibrationSessionKind == CalibrationSessionKind::Validation) {
            ImGui::TextColored(kAccent, "Active validation dataset selected.");
        } else if (context.hasActiveCalibrationSession) {
            ImGui::TextColored(kWarning, "The active dataset is not a Validation dataset.");
        }
        break;
    case CalibrationWorkflowMode::FullCalibration:
    default:
        ImGui::TextWrapped(
            "Use when intrinsic profiles are missing/incompatible, or a camera, resolution, focus or optical "
            "configuration changed. Recommended initial dataset: approximately 25-30 diverse pairs.");
        if (context.hasActiveCalibrationSession &&
            context.activeCalibrationSessionKind != CalibrationSessionKind::FullIntrinsic) {
            ImGui::TextColored(kWarning, "The active dataset is not a Full Calibration dataset.");
        }
        break;
    }
}

void CapturePanel::drawProfileSection(const PanelContext& context, PanelActions& /*actions*/)
{
    ImGui::SeparatorText("Camera profiles");
    if (cameraProfiles_.empty()) {
        ImGui::TextDisabled("No camera profiles saved. Run Full Calibration and create profiles.");
    }

    auto drawCombo = [&](const char* id, std::string& selected, const char* title) {
        ImGui::TextUnformatted(title);
        std::string preview = "None";
        if (const CameraProfile* profile = findProfile(selected)) {
            preview = profile->label + " [" + profile->id + "]";
        }
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::BeginCombo(id, preview.c_str())) {
            if (ImGui::Selectable("None", selected.empty())) {
                selected.clear();
                configurationConfirmed_ = false;
            }
            for (const CameraProfile& profile : cameraProfiles_) {
                std::ostringstream label;
                label << profile.label << " [" << profile.id << "]  "
                      << profile.imageWidth << "x" << profile.imageHeight << " | "
                      << profileValidationStatusText(profile.validationStatus);
                if (ImGui::Selectable(label.str().c_str(), selected == profile.id)) {
                    selected = profile.id;
                    configurationConfirmed_ = false;
                    selectedProfileDetailsId_ = profile.id;
                }
            }
            ImGui::EndCombo();
        }
    };

    drawCombo("##LeftProfileCombo", leftProfileId_, "Left camera profile");
    drawCombo("##RightProfileCombo", rightProfileId_, "Right camera profile");
    if (!leftProfileId_.empty() && leftProfileId_ == rightProfileId_) {
        ImGui::TextColored(kWarning, "Left and right profiles must be different.");
    }

    auto drawSelectedInfo = [&](const char* side,
                                const std::string& profileId,
                                const std::vector<ProfileCompatibilityEntry>& entries) {
        if (profileId.empty()) {
            ImGui::TextDisabled("%s: no profile selected.", side);
            return;
        }
        const CameraProfile* profile = findProfile(profileId);
        if (profile == nullptr) {
            ImGui::TextColored(kError, "%s: selected profile was not found.", side);
            return;
        }
        ImGui::Text("%s: %s", side, profile->label.c_str());
        ImGui::TextDisabled(
            "  %s | %d x %d | RMS %.3f px | %s",
            profile->id.c_str(),
            profile->imageWidth,
            profile->imageHeight,
            profile->rmsError,
            profileValidationStatusText(profile->validationStatus));
        const ProfileCompatibility* compatibility = findCompatibility(entries, profileId);
        if (compatibility == nullptr) {
            ImGui::TextDisabled("  Compatibility evaluation pending...");
            return;
        }
        if (compatibility->compatible) {
            ImGui::TextColored(kSuccess, "  Compatible with current configuration.");
            if (compatibility->hardwareIdentityMissing) {
                ImGui::TextColored(
                    kWarning,
                    "  No hardware ID recorded; accepted by explicit identity confirmation.");
            }
        } else {
            const bool onlyConfirmation = compatibility->confirmationRequired &&
                compatibility->issues.size() == 1;
            ImGui::TextColored(
                onlyConfirmation ? kWarning : kError,
                "  Not usable for this configuration:");
            for (const std::string& issue : compatibility->issues) {
                ImGui::TextWrapped("   - %s", issue.c_str());
            }
        }
    };
    drawSelectedInfo("Left", leftProfileId_, context.leftProfileCompatibility);
    drawSelectedInfo("Right", rightProfileId_, context.rightProfileCompatibility);

    ImGui::Spacing();
    ImGui::Checkbox(
        "Confirm camera identity, resolution, focus and optical setup match selected profiles",
        &configurationConfirmed_);
    ImGui::TextWrapped(
        "Required because the camera driver/OpenCV cannot verify focus or optical changes. "
        "Device indices alone are never treated as persistent hardware identifiers.");
}

void CapturePanel::drawRigSection()
{
    if (!ImGui::CollapsingHeader("Physical rig configuration (optional)")) {
        return;
    }

    ImGui::Checkbox("Baseline measured", &rigHasBaseline_);
    ImGui::BeginDisabled(!rigHasBaseline_);
    ImGui::TextUnformatted("Baseline (mm)");
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::InputDouble("##RigBaselineMm", &rigBaselineMm_, 1.0, 5.0, "%.1f")) {
        if (!std::isfinite(rigBaselineMm_)) {
            rigBaselineMm_ = 0.0;
        }
        rigBaselineMm_ = std::clamp(rigBaselineMm_, 0.0, 100000.0);
    }
    ImGui::EndDisabled();

    ImGui::Checkbox("Working distance measured", &rigHasWorkingDistance_);
    ImGui::BeginDisabled(!rigHasWorkingDistance_);
    ImGui::TextUnformatted("Working distance (mm)");
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::InputDouble("##RigWorkingDistanceMm", &rigWorkingDistanceMm_, 1.0, 5.0, "%.1f")) {
        if (!std::isfinite(rigWorkingDistanceMm_)) {
            rigWorkingDistanceMm_ = 0.0;
        }
        rigWorkingDistanceMm_ = std::clamp(rigWorkingDistanceMm_, 0.0, 100000.0);
    }
    ImGui::EndDisabled();

    ImGui::TextUnformatted("Camera positioning");
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputText("##RigPositioning", rigPositioning_, sizeof(rigPositioning_));
    ImGui::TextUnformatted("Rig notes");
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputText("##RigNotes", rigNotes_, sizeof(rigNotes_));
    ImGui::TextWrapped(
        "Recorded in quick recalibration, validation and normal acquisition session metadata. "
        "Marked mounting positions do not guarantee identical stereo geometry after remounting.");
}

void CapturePanel::drawFullCalibrationSection(const PanelContext& context, PanelActions& actions)
{
    ImGui::SeparatorText("Full Calibration");
    const bool fullDatasetActive = context.hasActiveCalibrationSession &&
        context.activeCalibrationSessionKind == CalibrationSessionKind::FullIntrinsic;

    std::size_t validIncluded = 0;
    std::size_t excluded = 0;
    std::size_t invalid = 0;
    for (const CalibrationSample& sample : calibrationSamples_) {
        if (!sample.valid) {
            ++invalid;
        } else if (sample.excluded) {
            ++excluded;
        } else {
            ++validIncluded;
        }
    }
    ImGui::TextDisabled(
        "Active dataset samples: %zu included, %zu excluded, %zu invalid.",
        validIncluded,
        excluded,
        invalid);

    ImGui::BeginDisabled(!fullDatasetActive || calibrationSamples_.empty());
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.40f, 0.33f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.22f, 0.50f, 0.41f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.26f, 0.58f, 0.47f, 1.0f));
    if (ImGui::Button("Calibrate intrinsics (left + right)", ImVec2(-FLT_MIN, ImGui::GetFrameHeight() * 1.5f))) {
        actions.calibrateIntrinsics = true;
    }
    ImGui::PopStyleColor(3);
    ImGui::EndDisabled();
    if (!fullDatasetActive) {
        ImGui::TextDisabled("Create or open a Full Calibration dataset to solve intrinsics.");
    } else if (calibrationSamples_.empty()) {
        ImGui::TextDisabled("Acquire calibration pairs before running the solver.");
    }

    auto showSummary = [](const char* side, const IntrinsicCalibrationResult* result) {
        if (result == nullptr) {
            return;
        }
        if (!result->success) {
            ImGui::TextColored(kError, "%s calibration failed: %s", side, result->error.c_str());
            return;
        }
        ImGui::Text(
            "%s: RMS %.4f px | mean %.4f px | max %.4f px | %zu included | %zu excluded",
            side,
            result->rms,
            result->meanError,
            result->maxError,
            result->includedSampleIds.size(),
            result->excludedSampleIds.size());
        int problematic = 0;
        for (const ImageReprojectionError& view : result->perViewErrors) {
            if (view.problematic) {
                ++problematic;
            }
        }
        if (problematic > 0) {
            ImGui::TextColored(
                kWarning,
                "%s: %d potentially problematic view(s); review the Results tab.",
                side,
                problematic);
        }
        if (!result->quality.warnings.empty()) {
            ImGui::TextColored(
                kWarning,
                "%s: %zu diagnostic warning(s); see Results tab.",
                side,
                result->quality.warnings.size());
        }
    };
    showSummary("Left", context.calibrationLeftResult);
    showSummary("Right", context.calibrationRightResult);

    const bool leftSuccessful = context.calibrationLeftResult != nullptr &&
        context.calibrationLeftResult->success;
    const bool rightSuccessful = context.calibrationRightResult != nullptr &&
        context.calibrationRightResult->success;
    const ImGuiTreeNodeFlags headerFlags =
        (leftSuccessful || rightSuccessful) ? ImGuiTreeNodeFlags_DefaultOpen : 0;
    if (ImGui::CollapsingHeader("Create camera profiles from calibration", headerFlags)) {
        if (!leftSuccessful && !rightSuccessful) {
            ImGui::TextDisabled("Run Full Calibration successfully for a camera to create its profile.");
        } else {
            ImGui::TextWrapped(
                "Each camera can create its profile independently. Profiles are saved as individual YAML files. "
                "Existing profiles are never overwritten unless explicit replacement is checked.");
            if (!leftSuccessful) {
                ImGui::TextColored(kWarning, "Left calibration did not succeed; left profile saving is disabled.");
            }
            ImGui::InputText("Left profile label", profileLabelLeft_, sizeof(profileLabelLeft_));
            ImGui::InputText("Left optical configuration (optional)", opticalLeft_, sizeof(opticalLeft_));
            ImGui::InputText("Left focus setting (optional)", focusLeft_, sizeof(focusLeft_));
            if (!rightSuccessful) {
                ImGui::TextColored(kWarning, "Right calibration did not succeed; right profile saving is disabled.");
            }
            ImGui::InputText("Right profile label", profileLabelRight_, sizeof(profileLabelRight_));
            ImGui::InputText("Right optical configuration (optional)", opticalRight_, sizeof(opticalRight_));
            ImGui::InputText("Right focus setting (optional)", focusRight_, sizeof(focusRight_));
            ImGui::Checkbox(
                "I confirm these profiles belong to the selected physical cameras and current setup",
                &profileCreationConfirmed_);
            ImGui::TextWrapped(
                "When reliable hardware identifiers are unavailable (legacy/offline datasets), your label and "
                "this explicit confirmation define the camera identity.");

            ImGui::BeginDisabled(leftProfileId_.empty() || !leftSuccessful);
            ImGui::Checkbox("Replace selected left profile (explicit overwrite)", &replaceLeftProfile_);
            ImGui::EndDisabled();
            ImGui::BeginDisabled(rightProfileId_.empty() || !rightSuccessful);
            ImGui::Checkbox("Replace selected right profile (explicit overwrite)", &replaceRightProfile_);
            ImGui::EndDisabled();

            const float spacing = ImGui::GetStyle().ItemSpacing.x;
            const float buttonWidth = (ImGui::GetContentRegionAvail().x - spacing) * 0.5f;
            ImGui::BeginDisabled(!profileCreationConfirmed_ || !leftSuccessful);
            if (ImGui::Button(
                    replaceLeftProfile_ ? "Replace left profile" : "Save left profile",
                    ImVec2(buttonWidth, 0.0f))) {
                actions.saveProfileLeft = true;
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::BeginDisabled(!profileCreationConfirmed_ || !rightSuccessful);
            if (ImGui::Button(
                    replaceRightProfile_ ? "Replace right profile" : "Save right profile",
                    ImVec2(buttonWidth, 0.0f))) {
                actions.saveProfileRight = true;
            }
            ImGui::EndDisabled();
            ImGui::TextDisabled("New profiles start with validation status Unvalidated.");
        }
    }
}

void CapturePanel::drawQuickRecalibrationSection(const PanelContext& context, PanelActions& actions)
{
    ImGui::SeparatorText("Quick Recalibration");

    auto profileReady = [&](const std::string& id,
                            const std::vector<ProfileCompatibilityEntry>& entries) {
        const CameraProfile* profile = findProfile(id);
        const ProfileCompatibility* compatibility = findCompatibility(entries, id);
        return profile != nullptr && profile->usable() &&
            compatibility != nullptr && compatibility->compatible;
    };
    const bool profilesReady =
        !leftProfileId_.empty() &&
        !rightProfileId_.empty() &&
        leftProfileId_ != rightProfileId_ &&
        profileReady(leftProfileId_, context.leftProfileCompatibility) &&
        profileReady(rightProfileId_, context.rightProfileCompatibility);

    if (!profilesReady) {
        ImGui::TextColored(
            kWarning,
            "Select two different compatible profiles and confirm the current camera configuration above.");
    }

    if (context.hasActiveCalibrationSession &&
        context.activeCalibrationSessionKind == CalibrationSessionKind::QuickStereoRecalibration) {
        ImGui::Text("Active quick dataset: %s", context.activeCalibrationSessionName.c_str());
        ImGui::TextColored(kAccent, "Status: Pending extrinsic calibration (v0.4). Stereo geometry is not solved in v0.3.");
        std::size_t usable = 0;
        std::size_t excluded = 0;
        for (const CalibrationSample& sample : calibrationSamples_) {
            if (sample.valid && !sample.excluded) {
                ++usable;
            } else if (sample.excluded) {
                ++excluded;
            }
        }
        ImGui::TextDisabled("Pairs: %zu usable, %zu excluded.", usable, excluded);
        if (usable < 5) {
            ImGui::TextColored(kWarning, "Acquire approximately 5-10 diverse pairs (currently fewer than 5).");
        } else if (usable <= 10) {
            ImGui::TextColored(kSuccess, "Reduced dataset size is within the recommended 5-10 pairs.");
        } else if (usable <= 15) {
            ImGui::TextDisabled("Extended reduced range (10-15 pairs). Add pairs only when necessary.");
        } else {
            ImGui::TextColored(kWarning, "More than 15 pairs; allowed, but quick recalibration is intended for a reduced dataset.");
        }
        if (!context.activeLeftProfileId.empty() || !context.activeRightProfileId.empty()) {
            ImGui::TextDisabled(
                "Referenced profiles: left %s | right %s",
                context.activeLeftProfileId.empty() ? "(none)" : context.activeLeftProfileId.c_str(),
                context.activeRightProfileId.empty() ? "(none)" : context.activeRightProfileId.c_str());
        }
        ImGui::TextWrapped(
            "Intrinsic matrices and distortion coefficients remain fixed. Acquire additional independent "
            "validation pairs in a Validation Only session.");
    }

    ImGui::BeginDisabled(!profilesReady);
    if (ImGui::Button(
            context.hasActiveCalibrationSession &&
                    context.activeCalibrationSessionKind == CalibrationSessionKind::QuickStereoRecalibration
                ? "Create another quick recalibration session"
                : "Create quick recalibration session",
            ImVec2(-FLT_MIN, ImGui::GetFrameHeight() * 1.4f))) {
        actions.newCalibrationSession = true;
    }
    ImGui::EndDisabled();
    ImGui::TextDisabled("Saving a calibration pair with no active dataset also creates one in this mode.");
    drawRigSection();
}

void CapturePanel::drawValidationSection(const PanelContext& context, PanelActions& actions)
{
    ImGui::SeparatorText("Validation Only");

    auto profileReady = [&](const std::string& id,
                            const std::vector<ProfileCompatibilityEntry>& entries) {
        const CameraProfile* profile = findProfile(id);
        const ProfileCompatibility* compatibility = findCompatibility(entries, id);
        return profile != nullptr && profile->usable() &&
            compatibility != nullptr && compatibility->compatible;
    };
    const bool profilesReady =
        !leftProfileId_.empty() &&
        !rightProfileId_.empty() &&
        leftProfileId_ != rightProfileId_ &&
        profileReady(leftProfileId_, context.leftProfileCompatibility) &&
        profileReady(rightProfileId_, context.rightProfileCompatibility);

    bool validSessionSample = false;
    std::size_t validCount = 0;
    if (context.hasActiveCalibrationSession &&
        context.activeCalibrationSessionKind == CalibrationSessionKind::Validation) {
        for (const CalibrationSample& sample : calibrationSamples_) {
            if (sample.valid && !sample.excluded) {
                validSessionSample = true;
                ++validCount;
            }
        }
    }
    const bool currentPairReady =
        context.calibrationSource != CalibrationSourceKind::SessionSample &&
        context.calibrationLeft.patternDetected &&
        context.calibrationRight.patternDetected;
    const bool sourceReady = validSessionSample || currentPairReady;

    if (!profilesReady) {
        ImGui::TextColored(
            kWarning,
            "Select two different compatible profiles and confirm the current camera configuration above.");
    }
    if (validSessionSample) {
        ImGui::Text("Validation source: active Validation dataset (%zu usable pairs).", validCount);
        if (validCount < 2) {
            ImGui::TextColored(kWarning, "Acquire 2-3 independent validation pairs for stronger guidance.");
        }
    } else if (currentPairReady) {
        ImGui::Text("Validation source: current detected image pair.");
        ImGui::TextDisabled("Load an offline independent pair or use the live calibration snapshot.");
    } else {
        ImGui::TextDisabled(
            "Validation source: none. Acquire/save 2-3 pairs into a Validation dataset, or load a "
            "complete independent pair and detect the checkerboard.");
    }

    ImGui::BeginDisabled(!profilesReady);
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    const float buttonWidth = (ImGui::GetContentRegionAvail().x - spacing) * 0.5f;
    if (ImGui::Button("Create validation session", ImVec2(buttonWidth, 0.0f))) {
        actions.newCalibrationSession = true;
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!sourceReady);
    if (ImGui::Button("Run validation", ImVec2(buttonWidth, 0.0f))) {
        actions.validateProfiles = true;
    }
    ImGui::EndDisabled();
    ImGui::EndDisabled();

    ImGui::TextWrapped(
        "Validation uses the selected profiles as fixed intrinsics, estimates pose with solvePnP, and reports "
        "reprojection errors. Intrinsic parameters are never modified. Save results explicitly from the Results tab.");
    drawRigSection();
}

void CapturePanel::drawPatternSection(const PanelContext& context, PanelActions& actions)
{
    if (!ImGui::CollapsingHeader("Checkerboard pattern and acquisition", ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }

    bool patternChanged = false;

    int columns = patternColumns_;
    ImGui::TextUnformatted("Inner corners per row (columns)");
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::InputInt("##PatternColumns", &columns, 1, 1)) {
        columns = std::clamp(columns, 0, 64);
        if (columns != patternColumns_) {
            patternColumns_ = columns;
            patternChanged = true;
        }
    }

    int rows = patternRows_;
    ImGui::TextUnformatted("Inner corner rows");
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::InputInt("##PatternRows", &rows, 1, 1)) {
        rows = std::clamp(rows, 0, 64);
        if (rows != patternRows_) {
            patternRows_ = rows;
            patternChanged = true;
        }
    }

    double squareSize = patternSquareSizeMm_;
    ImGui::TextUnformatted("Square size (mm)");
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::InputDouble("##SquareSize", &squareSize, 1.0, 5.0, "%.2f")) {
        if (!std::isfinite(squareSize)) {
            squareSize = 0.0;
        }
        squareSize = std::clamp(squareSize, 0.0, 100000.0);
        if (squareSize != patternSquareSizeMm_) {
            patternSquareSizeMm_ = squareSize;
            patternChanged = true;
        }
    }

    const PatternConfig currentPattern = patternConfig();
    if (!currentPattern.valid()) {
        ImGui::TextColored(kError, "Invalid pattern configuration.");
    } else {
        ImGui::TextDisabled(
            "%d corners expected per image; physical units: mm.",
            currentPattern.cornerCount());
    }

    if (ImGui::SmallButton("Reset defaults (9 x 6, 22.4 mm)")) {
        if (patternColumns_ != 9 || patternRows_ != 6 || patternSquareSizeMm_ != 22.4) {
            patternColumns_ = 9;
            patternRows_ = 6;
            patternSquareSizeMm_ = 22.4;
            patternChanged = true;
        }
    }

    if (patternChanged) {
        actions.patternChanged = true;
    }

    if (context.hasActiveCalibrationSession &&
        context.activeCalibrationPattern != currentPattern &&
        currentPattern.valid()) {
        ImGui::TextWrapped(
            "Active dataset uses a different pattern. Create a new session to acquire with these settings.");
    }

    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.40f, 0.33f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.22f, 0.50f, 0.41f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.26f, 0.58f, 0.47f, 1.0f));
    ImGui::BeginDisabled(!context.calibrationCanSave);
    if (ImGui::Button("Save calibration pair", ImVec2(-FLT_MIN, ImGui::GetFrameHeight() * 1.5f))) {
        actions.saveCalibrationPair = true;
    }
    ImGui::EndDisabled();
    ImGui::PopStyleColor(3);
    if (!context.calibrationCanSave && !context.calibrationSaveBlockReason.empty()) {
        ImGui::SetItemTooltip("%s", context.calibrationSaveBlockReason.c_str());
        ImGui::TextWrapped("%s", context.calibrationSaveBlockReason.c_str());
    }
    ImGui::TextDisabled(
        "Capture/save uses the current workflow mode. Full datasets are for intrinsic solving; Quick datasets "
        "are reduced stereo recalibration datasets; Validation datasets hold independent validation pairs.");
}

void CapturePanel::drawOfflineSection(const PanelContext& context, PanelActions& actions)
{
    if (!ImGui::CollapsingHeader("Offline detection")) {
        return;
    }
    ImGui::TextWrapped("Load a previously captured left/right image pair to detect corners without cameras.");
    ImGui::TextUnformatted("Left image path");
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputText("##OfflineLeft", offlineLeftPath_, sizeof(offlineLeftPath_));
    ImGui::TextUnformatted("Right image path");
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputText("##OfflineRight", offlineRightPath_, sizeof(offlineRightPath_));

    const bool hasPathInput = offlineLeftPath_[0] != '\0' || offlineRightPath_[0] != '\0';
    if (ImGui::Button("Load && detect pair", ImVec2(-FLT_MIN, 0.0f)) && hasPathInput) {
        actions.loadOfflinePair = true;
    }
    if (context.calibrationSource != CalibrationSourceKind::Live) {
        if (ImGui::Button("Return to live preview", ImVec2(-FLT_MIN, 0.0f))) {
            actions.useLiveCalibrationSource = true;
        }
    }
}

void CapturePanel::drawCalibrationDataset(
    const PanelContext& context,
    PanelActions& actions,
    float /*height*/)
{
    ImGui::PushStyleColor(ImGuiCol_Text, kAccent);
    ImGui::TextUnformatted("CALIBRATION WORKSPACE");
    ImGui::PopStyleColor();
    ImGui::Separator();

    if (ImGui::BeginTabBar("##CalibrationWorkspaceTabs", ImGuiTabBarFlags_None)) {
        if (ImGui::BeginTabItem("Dataset")) {
            drawDatasetTab(context, actions);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Profiles")) {
            drawProfilesTab(context, actions);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Results")) {
            drawResultsTab(context, actions);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
}

void CapturePanel::drawDatasetTab(const PanelContext& context, PanelActions& actions)
{
    if (context.hasActiveCalibrationSession) {
        ImGui::Text("Active: %s", context.activeCalibrationSessionName.c_str());
        ImGui::TextDisabled(
            "%s | %s",
            CalibrationStorage::sessionKindText(context.activeCalibrationSessionKind),
            CalibrationStorage::sessionStatusText(context.activeCalibrationSessionStatus));
        if (!context.activeLeftProfileId.empty() || !context.activeRightProfileId.empty()) {
            ImGui::TextDisabled(
                "Profiles: left %s | right %s",
                context.activeLeftProfileId.empty() ? "(none)" : context.activeLeftProfileId.c_str(),
                context.activeRightProfileId.empty() ? "(none)" : context.activeRightProfileId.c_str());
        }
        if (context.activeRig.hasBaseline || context.activeRig.hasWorkingDistance ||
            !context.activeRig.cameraPositioning.empty()) {
            std::ostringstream rigText;
            rigText << "Rig:";
            if (context.activeRig.hasBaseline) {
                rigText << " baseline " << std::fixed << std::setprecision(1) << context.activeRig.baselineMm << " mm";
            }
            if (context.activeRig.hasWorkingDistance) {
                rigText << " working distance " << std::fixed << std::setprecision(1)
                        << context.activeRig.workingDistanceMm << " mm";
            }
            if (!context.activeRig.cameraPositioning.empty()) {
                rigText << " | " << context.activeRig.cameraPositioning;
            }
            ImGui::TextDisabled("%s", rigText.str().c_str());
        }
        ImGui::TextDisabled(
            "Pattern %d x %d, %.2f mm | %s",
            context.activeCalibrationPattern.columns,
            context.activeCalibrationPattern.rows,
            context.activeCalibrationPattern.squareSizeMm,
            context.activeCalibrationSessionDirectory.c_str());
    } else {
        ImGui::TextDisabled("No active dataset. Saving a calibration pair creates one automatically.");
    }

    std::string selectedPreview = "Select session...";
    for (const CalibrationSessionInfo& session : calibrationSessions_) {
        if (session.directory.generic_string() == selectedSessionDirectory_) {
            selectedPreview = session.name;
            break;
        }
    }

    const float buttonsWidth = ImGui::CalcTextSize("New session").x +
        ImGui::CalcTextSize("Open").x +
        ImGui::GetStyle().FramePadding.x * 4.0f +
        ImGui::GetStyle().ItemSpacing.x * 2.0f;
    ImGui::SetNextItemWidth(std::max(ImGui::GetContentRegionAvail().x - buttonsWidth - 8.0f, 120.0f));
    if (ImGui::BeginCombo("##SessionCombo", selectedPreview.c_str())) {
        for (const CalibrationSessionInfo& session : calibrationSessions_) {
            const std::string directory = session.directory.generic_string();
            const bool selected = directory == selectedSessionDirectory_;
            std::ostringstream label;
            label << session.name << "  [" << compactSessionKindLabel(session.kind) << "] ("
                  << session.sampleCount << " samples";
            if (session.invalidCount > 0) {
                label << ", " << session.invalidCount << " invalid";
            }
            if (session.excludedCount > 0) {
                label << ", " << session.excludedCount << " excluded";
            }
            label << ')';
            if (ImGui::Selectable(label.str().c_str(), selected)) {
                selectedSessionDirectory_ = directory;
            }
        }
        ImGui::EndCombo();
    }

    ImGui::SameLine();
    ImGui::BeginDisabled(selectedSessionDirectory_.empty());
    if (ImGui::Button("Open")) {
        actions.openCalibrationSession = true;
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("New session")) {
        actions.newCalibrationSession = true;
    }

    if (calibrationSamples_.empty()) {
        ImGui::Spacing();
        ImGui::TextDisabled(
            context.hasActiveCalibrationSession
                ? "This dataset has no samples."
                : "Open or create a dataset to inspect saved samples.");
        return;
    }

    std::size_t validCount = 0;
    std::size_t invalidCount = 0;
    std::size_t excludedCount = 0;
    for (const CalibrationSample& sample : calibrationSamples_) {
        if (sample.valid) {
            ++validCount;
            if (sample.excluded) {
                ++excludedCount;
            }
        } else {
            ++invalidCount;
        }
    }
    ImGui::TextDisabled(
        "%zu valid, %zu excluded, %zu invalid. Exclusion is reversible; recalibrate after changing inclusion.",
        validCount,
        excludedCount,
        invalidCount);

    if (ImGui::BeginTable(
            "##CalibrationSamplesTable",
            6,
            ImGuiTableFlags_RowBg |
                ImGuiTableFlags_BordersInnerV |
                ImGuiTableFlags_BordersOuterH |
                ImGuiTableFlags_SizingStretchProp |
                ImGuiTableFlags_ScrollY,
            ImVec2(0.0f, std::max(ImGui::GetContentRegionAvail().y, 80.0f)))) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("ID", ImGuiTableColumnFlags_WidthFixed, 62.0f);
        ImGui::TableSetupColumn("Captured (UTC)", ImGuiTableColumnFlags_WidthStretch, 1.3f);
        ImGui::TableSetupColumn("Resolution", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn("Corners", ImGuiTableColumnFlags_WidthStretch, 0.7f);
        ImGui::TableSetupColumn("Status", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn("Actions", ImGuiTableColumnFlags_WidthFixed, 176.0f);
        ImGui::TableHeadersRow();

        for (const CalibrationSample& sample : calibrationSamples_) {
            ImGui::PushID(static_cast<int>(sample.id));
            ImGui::TableNextRow();

            ImGui::TableSetColumnIndex(0);
            ImGui::TextUnformatted(CalibrationStorage::formatId(sample.id).c_str());

            ImGui::TableSetColumnIndex(1);
            ImGui::TextUnformatted(displayTimestamp(sample.capturedAtUtc).c_str());

            ImGui::TableSetColumnIndex(2);
            if (sample.leftWidth == sample.rightWidth &&
                sample.leftHeight == sample.rightHeight) {
                ImGui::Text("%d x %d", sample.leftWidth, sample.leftHeight);
            } else {
                ImGui::Text(
                    "L %d x %d / R %d x %d",
                    sample.leftWidth,
                    sample.leftHeight,
                    sample.rightWidth,
                    sample.rightHeight);
            }

            ImGui::TableSetColumnIndex(3);
            ImGui::Text(
                "%zu / %zu",
                sample.leftCorners.size(),
                sample.rightCorners.size());

            ImGui::TableSetColumnIndex(4);
            if (sample.valid) {
                if (sample.excluded) {
                    ImGui::TextColored(kWarning, "Excluded");
                } else {
                    ImGui::TextColored(kSuccess, "Included");
                }
            } else {
                ImGui::TextColored(kError, "Invalid");
                if (ImGui::IsItemHovered() && !sample.validationError.empty()) {
                    ImGui::SetTooltip("%s", sample.validationError.c_str());
                }
            }

            ImGui::TableSetColumnIndex(5);
            if (ImGui::SmallButton("View")) {
                actions.inspectCalibrationSample = true;
                actions.calibrationSampleToInspect = sample.id;
            }
            ImGui::SameLine();
            if (sample.valid) {
                if (ImGui::SmallButton(sample.excluded ? "Include" : "Exclude")) {
                    actions.setSampleExcluded = true;
                    actions.calibrationSampleToToggleExclusion = sample.id;
                    actions.calibrationSampleExclude = !sample.excluded;
                }
            } else {
                if (ImGui::SmallButton("Delete")) {
                    actions.deleteCalibrationSample = true;
                    actions.calibrationSampleToDelete = sample.id;
                }
            }
            ImGui::PopID();
        }

        ImGui::EndTable();
    }
}

void CapturePanel::drawProfilesTab(const PanelContext& context, PanelActions& actions)
{
    ImGui::TextWrapped(
        "Persistent intrinsic profiles stored as individual YAML files. Profiles can be reused across "
        "Full, Quick (preparation) and Validation sessions.");
    if (!context.profileStorageReady) {
        ImGui::TextColored(kError, "Camera profile storage is not initialized.");
    }
    if (cameraProfiles_.empty()) {
        ImGui::TextDisabled("No profiles saved. Run Full Calibration and create profiles.");
        return;
    }

    const bool detailsStillExists = std::any_of(
        cameraProfiles_.begin(),
        cameraProfiles_.end(),
        [this](const CameraProfile& profile) { return profile.id == selectedProfileDetailsId_; });
    if (!detailsStillExists) {
        selectedProfileDetailsId_ = cameraProfiles_.front().id;
    }

    const ImVec2 tableSize(
        0.0f,
        std::clamp(ImGui::GetContentRegionAvail().y * 0.32f, 90.0f, 190.0f));
    if (ImGui::BeginTable(
            "##CameraProfilesTable",
            6,
            ImGuiTableFlags_RowBg |
                ImGuiTableFlags_BordersInnerV |
                ImGuiTableFlags_BordersOuterH |
                ImGuiTableFlags_SizingStretchProp |
                ImGuiTableFlags_ScrollY,
            tableSize)) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthStretch, 1.3f);
        ImGui::TableSetupColumn("Profile ID", ImGuiTableColumnFlags_WidthStretch, 1.4f);
        ImGui::TableSetupColumn("Resolution", ImGuiTableColumnFlags_WidthStretch, 0.9f);
        ImGui::TableSetupColumn("RMS (px)", ImGuiTableColumnFlags_WidthStretch, 0.7f);
        ImGui::TableSetupColumn("Validation", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn("Source", ImGuiTableColumnFlags_WidthStretch, 1.1f);
        ImGui::TableHeadersRow();

        for (const CameraProfile& profile : cameraProfiles_) {
            ImGui::PushID(profile.id.c_str());
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            if (ImGui::Selectable(
                    profile.label.c_str(),
                    profile.id == selectedProfileDetailsId_,
                    ImGuiSelectableFlags_SpanAllColumns)) {
                selectedProfileDetailsId_ = profile.id;
            }
            ImGui::TableSetColumnIndex(1);
            ImGui::TextDisabled("%s", profile.id.c_str());
            ImGui::TableSetColumnIndex(2);
            ImGui::Text("%d x %d", profile.imageWidth, profile.imageHeight);
            ImGui::TableSetColumnIndex(3);
            ImGui::Text("%.3f", profile.rmsError);
            ImGui::TableSetColumnIndex(4);
            const ImVec4 validationColor = profile.validationStatus == ProfileValidationStatus::Validated
                ? kSuccess
                : (profile.validationStatus == ProfileValidationStatus::Unvalidated ? kTextMuted : kError);
            ImGui::TextColored(
                validationColor,
                "%s",
                profileValidationStatusText(profile.validationStatus));
            ImGui::TableSetColumnIndex(5);
            ImGui::TextDisabled(
                "%s",
                profile.sourceSessionName.empty() ? "(unknown)" : profile.sourceSessionName.c_str());
            ImGui::PopID();
        }
        ImGui::EndTable();
    }

    const CameraProfile* selected = findProfile(selectedProfileDetailsId_);
    if (selected == nullptr) {
        return;
    }

    ImGui::SeparatorText("Profile details");
    ImGui::Text("Label: %s", selected->label.c_str());
    ImGui::TextDisabled("Profile ID: %s", selected->id.c_str());
    ImGui::TextDisabled(
        "Hardware: %s | %s [%s] | index %d | %s",
        selected->hardware.deviceId.empty() ? "(not recorded)" : selected->hardware.deviceId.c_str(),
        selected->hardware.name.empty() ? "(unknown)" : selected->hardware.name.c_str(),
        selected->hardware.shortId.empty() ? "-" : selected->hardware.shortId.c_str(),
        selected->hardware.deviceIndex,
        selected->hardware.backend.empty() ? "-" : selected->hardware.backend.c_str());
    ImGui::TextDisabled(
        "Image: %d x %d | Capture: %d x %d @ %.1f fps | %s | %s",
        selected->imageWidth,
        selected->imageHeight,
        selected->capture.width,
        selected->capture.height,
        selected->capture.fps,
        selected->capture.fourcc.empty() ? "(fourcc n/a)" : selected->capture.fourcc.c_str(),
        selected->capture.backend.empty() ? "(backend n/a)" : selected->capture.backend.c_str());
    ImGui::TextDisabled(
        "Optical configuration: %s",
        selected->opticalConfiguration.empty() ? "(not recorded)" : selected->opticalConfiguration.c_str());
    ImGui::TextDisabled(
        "Focus setting: %s",
        selected->focusSetting.empty() ? "(not recorded)" : selected->focusSetting.c_str());
    ImGui::TextDisabled(
        "Pattern: %d x %d, %.2f mm (mm) | Model: %s | Flags: %d",
        selected->pattern.columns,
        selected->pattern.rows,
        selected->pattern.squareSizeMm,
        selected->calibrationModel.c_str(),
        selected->calibrationFlags);
    ImGui::TextDisabled("Calibration date: %s", selected->calibrationDateUtc.c_str());
    ImGui::TextDisabled("Source dataset: %s", selected->sourceSessionName.empty()
            ? "(unknown)" : selected->sourceSessionName.c_str());
    if (!selected->sourceSessionDirectory.empty()) {
        ImGui::TextDisabled("Source directory: %s", selected->sourceSessionDirectory.c_str());
    }
    ImGui::TextDisabled(
        "Validation: %s | %s%s%s",
        profileValidationStatusText(selected->validationStatus),
        selected->validationDateUtc.empty() ? "no date" : selected->validationDateUtc.c_str(),
        selected->validationMessage.empty() ? "" : " | ",
        selected->validationMessage.c_str());
    ImGui::Text(
        "Reprojection error: RMS %.4f px | mean %.4f px | max %.4f px",
        selected->rmsError,
        selected->meanError,
        selected->maxError);
    const std::string includedText = CameraProfileStorage::formatSampleIdList(selected->includedSampleIds);
    const std::string excludedText = CameraProfileStorage::formatSampleIdList(selected->excludedSampleIds);
    ImGui::TextWrapped(
        "Included samples: %s",
        includedText.empty() ? "(none)" : includedText.c_str());
    ImGui::TextWrapped(
        "Excluded samples: %s",
        excludedText.empty() ? "(none)" : excludedText.c_str());
    ImGui::TextDisabled("Camera matrix:");
    ImGui::TextUnformatted(formatCameraMatrixText(selected->cameraMatrix).c_str());
    ImGui::TextWrapped(
        "Distortion [k1, k2, p1, p2, k3]: %s",
        formatDistortionText(selected->distortionCoefficients).c_str());

    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    const float buttonWidth = (ImGui::GetContentRegionAvail().x - spacing) * 0.5f;
    if (ImGui::Button("Use as left profile", ImVec2(buttonWidth, 0.0f))) {
        selectProfileForSide(true, selected->id);
    }
    ImGui::SameLine();
    if (ImGui::Button("Use as right profile", ImVec2(buttonWidth, 0.0f))) {
        selectProfileForSide(false, selected->id);
    }

    ImGui::Spacing();
    ImGui::TextWrapped(
        "Explicitly invalidate outdated profiles below. Intrinsics remain stored for inspection, but "
        "invalidated profiles are rejected for Quick Recalibration and Validation.");
    const float invalidLeftWidth = (ImGui::GetContentRegionAvail().x - spacing) * 0.5f;
    ImGui::BeginDisabled(leftProfileId_.empty());
    if (ImGui::Button("Invalidate selected left profile", ImVec2(invalidLeftWidth, 0.0f))) {
        actions.invalidateLeftProfile = true;
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(rightProfileId_.empty());
    if (ImGui::Button("Invalidate selected right profile", ImVec2(invalidLeftWidth, 0.0f))) {
        actions.invalidateRightProfile = true;
    }
    ImGui::EndDisabled();
}

void CapturePanel::drawResultsTab(const PanelContext& context, PanelActions& actions)
{
    const bool hasCalibration = context.calibrationLeftResult != nullptr ||
        context.calibrationRightResult != nullptr;
    const bool hasValidation = context.validationLeftReport != nullptr ||
        context.validationRightReport != nullptr;
    if (!hasCalibration && !hasValidation) {
        ImGui::TextDisabled("No intrinsic calibration or validation results yet.");
        ImGui::TextWrapped(
            "Run Full Calibration from a Full dataset, or run Validation Only with compatible selected profiles. "
            "Results, per-image errors, coverage and overlays appear here.");
        return;
    }

    auto sampleCanBeViewed = [&](std::uint32_t sampleId) {
        if (!context.hasActiveCalibrationSession || sampleId == 0) {
            return false;
        }
        return std::any_of(
            calibrationSamples_.begin(),
            calibrationSamples_.end(),
            [sampleId](const CalibrationSample& sample) { return sample.id == sampleId; });
    };

    if (hasCalibration) {
        ImGui::SeparatorText("Intrinsic calibration results");
        auto drawCalibrationSide = [&](const char* side,
                                       const char* tableId,
                                       const IntrinsicCalibrationResult* result) {
            if (result == nullptr) {
                return;
            }
            ImGui::TextColored(kAccent, "%s camera", side);
            if (!result->success) {
                ImGui::TextColored(kError, "Calibration failed: %s", result->error.c_str());
                return;
            }
            ImGui::Text(
                "RMS %.4f px | mean %.4f px | max %.4f px | %zu included | %zu excluded",
                result->rms,
                result->meanError,
                result->maxError,
                result->includedSampleIds.size(),
                result->excludedSampleIds.size());
            ImGui::TextDisabled(
                "Image %d x %d | pattern %d x %d, %.2f mm | model pinhole_radial_tangential_5 | flags 0",
                result->imageWidth,
                result->imageHeight,
                result->pattern.columns,
                result->pattern.rows,
                result->pattern.squareSizeMm);
            ImGui::TextDisabled("Camera matrix:");
            ImGui::TextUnformatted(formatCameraMatrixText(result->cameraMatrix).c_str());
            ImGui::TextWrapped(
                "Distortion [k1, k2, p1, p2, k3]: %s",
                formatDistortionText(result->distortionCoefficients).c_str());
            ImGui::TextDisabled(
                "Coverage: %.1f%% | grid cells: %d/9 | distinct orientations: %d | max normal angle: %.1f deg",
                result->quality.coverageFraction * 100.0,
                result->quality.gridCellsCovered,
                result->quality.distinctOrientationCount,
                result->quality.maxNormalAngleDeg);
            if (!result->quality.plausible) {
                ImGui::TextColored(kError, "Implausible calibration parameters were flagged (diagnostic).");
            }
            for (const std::string& warning : result->quality.warnings) {
                ImGui::TextColored(kWarning, "Warning: %s", warning.c_str());
            }
            ImGui::TextDisabled(
                "Per-image errors (projectPoints). Thresholds are diagnostic guidance; no sample was removed automatically.");

            if (ImGui::BeginTable(
                    tableId,
                    4,
                    ImGuiTableFlags_RowBg |
                        ImGuiTableFlags_BordersInnerV |
                        ImGuiTableFlags_BordersOuterH |
                        ImGuiTableFlags_SizingStretchProp |
                        ImGuiTableFlags_ScrollY,
                    ImVec2(0.0f, ImGui::GetTextLineHeightWithSpacing() * 5.5f))) {
                ImGui::TableSetupScrollFreeze(0, 1);
                ImGui::TableSetupColumn("Sample", ImGuiTableColumnFlags_WidthFixed, 64.0f);
                ImGui::TableSetupColumn("RMS (px)", ImGuiTableColumnFlags_WidthStretch, 0.8f);
                ImGui::TableSetupColumn("Diagnostic", ImGuiTableColumnFlags_WidthStretch, 1.1f);
                ImGui::TableSetupColumn("Overlay", ImGuiTableColumnFlags_WidthFixed, 58.0f);
                ImGui::TableHeadersRow();
                for (const ImageReprojectionError& view : result->perViewErrors) {
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::TextUnformatted(CalibrationStorage::formatId(view.sampleId).c_str());
                    ImGui::TableSetColumnIndex(1);
                    ImGui::Text("%.4f", view.rmsPx);
                    ImGui::TableSetColumnIndex(2);
                    if (view.problematic) {
                        ImGui::TextColored(kWarning, "Potentially problematic");
                    } else {
                        ImGui::TextDisabled("OK");
                    }
                    ImGui::TableSetColumnIndex(3);
                    ImGui::BeginDisabled(!sampleCanBeViewed(view.sampleId));
                    if (ImGui::SmallButton("View")) {
                        actions.inspectCalibrationSample = true;
                        actions.calibrationSampleToInspect = view.sampleId;
                    }
                    ImGui::EndDisabled();
                }
                ImGui::EndTable();
            }
            ImGui::TextDisabled(
                "Original-image overlays: detected corners are green/white; reprojected corners are magenta crosses.");
            ImGui::Spacing();
        };
        drawCalibrationSide("Left", "##CalibrationErrorTableLeft", context.calibrationLeftResult);
        drawCalibrationSide("Right", "##CalibrationErrorTableRight", context.calibrationRightResult);

        ImGui::SeparatorText("Spatial distribution of included corners");
        if (ImGui::BeginTable("##CoveragePlots", 2, ImGuiTableFlags_SizingStretchSame)) {
            ImGui::TableNextColumn();
            ImGui::TextDisabled("Left camera");
            if (context.calibrationLeftResult != nullptr && context.calibrationLeftResult->success &&
                !context.calibrationCoverageLeft.empty()) {
                drawCoveragePlot(
                    "##LeftCoveragePlot",
                    context.calibrationCoverageLeft,
                    context.calibrationLeftResult->imageWidth,
                    context.calibrationLeftResult->imageHeight);
            } else {
                ImGui::TextDisabled("No left coverage data.");
            }
            ImGui::TableNextColumn();
            ImGui::TextDisabled("Right camera");
            if (context.calibrationRightResult != nullptr && context.calibrationRightResult->success &&
                !context.calibrationCoverageRight.empty()) {
                drawCoveragePlot(
                    "##RightCoveragePlot",
                    context.calibrationCoverageRight,
                    context.calibrationRightResult->imageWidth,
                    context.calibrationRightResult->imageHeight);
            } else {
                ImGui::TextDisabled("No right coverage data.");
            }
            ImGui::EndTable();
        }
        ImGui::Spacing();
    }

    if (hasValidation) {
        ImGui::SeparatorText("Independent intrinsic validation results");
        auto drawValidationSide = [&](const char* side,
                                      bool isLeft,
                                      const char* tableId,
                                      const ValidationReport* report) {
            if (report == nullptr) {
                ImGui::TextDisabled("%s: no validation result.", side);
                return;
            }
            if (!report->success) {
                ImGui::TextColored(kError, "%s validation could not run: %s", side, report->error.c_str());
                return;
            }
            ImGui::TextColored(
                report->passed ? kSuccess : kError,
                "%s camera: %s (diagnostic thresholds: overall RMS <= 1.5 px, max view <= 2.5 px)",
                side,
                report->passed ? "PASSED" : "FAILED");
            ImGui::TextDisabled(
                "Profile: %s | Source: %s",
                report->profileId.c_str(),
                report->sourceLabel.empty() ? "(unknown)" : report->sourceLabel.c_str());
            ImGui::Text(
                "Overall RMS %.4f px | mean %.4f px | max %.4f px | %zu independent view(s)",
                report->overallRms,
                report->meanError,
                report->maxError,
                report->views.size());
            for (const std::string& warning : report->warnings) {
                ImGui::TextColored(kWarning, "Warning: %s", warning.c_str());
            }
            if (ImGui::BeginTable(
                    tableId,
                    4,
                    ImGuiTableFlags_RowBg |
                        ImGuiTableFlags_BordersInnerV |
                        ImGuiTableFlags_BordersOuterH |
                        ImGuiTableFlags_SizingStretchProp |
                        ImGuiTableFlags_ScrollY,
                    ImVec2(0.0f, ImGui::GetTextLineHeightWithSpacing() * 5.5f))) {
                ImGui::TableSetupScrollFreeze(0, 1);
                ImGui::TableSetupColumn("Sample", ImGuiTableColumnFlags_WidthFixed, 64.0f);
                ImGui::TableSetupColumn("RMS (px)", ImGuiTableColumnFlags_WidthStretch, 0.8f);
                ImGui::TableSetupColumn("Diagnostic", ImGuiTableColumnFlags_WidthStretch, 1.1f);
                ImGui::TableSetupColumn("Overlay", ImGuiTableColumnFlags_WidthFixed, 58.0f);
                ImGui::TableHeadersRow();
                for (const ValidationViewError& view : report->views) {
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::TextUnformatted(
                        view.sampleId == 0 ? "current" : CalibrationStorage::formatId(view.sampleId).c_str());
                    ImGui::TableSetColumnIndex(1);
                    ImGui::Text("%.4f", view.rmsPx);
                    ImGui::TableSetColumnIndex(2);
                    if (view.problematic) {
                        ImGui::TextColored(kWarning, "Potentially problematic");
                    } else {
                        ImGui::TextDisabled("OK");
                    }
                    ImGui::TableSetColumnIndex(3);
                    ImGui::BeginDisabled(!sampleCanBeViewed(view.sampleId));
                    if (ImGui::SmallButton("View")) {
                        actions.inspectCalibrationSample = true;
                        actions.calibrationSampleToInspect = view.sampleId;
                    }
                    ImGui::EndDisabled();
                }
                ImGui::EndTable();
            }
            ImGui::BeginDisabled(report->profileId.empty());
            if (ImGui::Button(isLeft
                    ? "Record left validation result in profile (explicit)"
                    : "Record right validation result in profile (explicit)")) {
                if (isLeft) {
                    actions.recordValidationLeft = true;
                } else {
                    actions.recordValidationRight = true;
                }
            }
            ImGui::EndDisabled();
            ImGui::TextDisabled(
                "Explicit action: updates only validation status/date/message of profile %s; intrinsics are not modified.",
                report->profileId.c_str());
            ImGui::Spacing();
        };
        drawValidationSide("Left", true, "##ValidationErrorTableLeft", context.validationLeftReport);
        drawValidationSide("Right", false, "##ValidationErrorTableRight", context.validationRightReport);
    }
}

void CapturePanel::drawCoveragePlot(
    const char* id,
    const std::vector<cv::Point2f>& points,
    int imageWidth,
    int imageHeight)
{
    if (imageWidth <= 0 || imageHeight <= 0) {
        return;
    }
    ImGui::PushID(id);
    const float maxHeight = ImGui::GetTextLineHeightWithSpacing() * 6.0f;
    const float width = std::max(ImGui::GetContentRegionAvail().x, 80.0f);
    const ImVec2 available(width, maxHeight);
    const ImVec2 size = fitSize(available, imageWidth, imageHeight);
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    ImGui::Dummy(available);

    const ImVec2 topLeft(origin.x + (available.x - size.x) * 0.5f, origin.y);
    const ImVec2 bottomRight(topLeft.x + size.x, topLeft.y + size.y);
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    drawList->AddRectFilled(topLeft, bottomRight, IM_COL32(14, 18, 22, 255));
    drawList->AddRect(topLeft, bottomRight, IM_COL32(70, 78, 84, 255));
    for (int i = 1; i < 3; ++i) {
        const float x = topLeft.x + size.x * static_cast<float>(i) / 3.0f;
        const float y = topLeft.y + size.y * static_cast<float>(i) / 3.0f;
        drawList->AddLine(ImVec2(x, topLeft.y), ImVec2(x, bottomRight.y), IM_COL32(48, 54, 60, 190));
        drawList->AddLine(ImVec2(topLeft.x, y), ImVec2(bottomRight.x, y), IM_COL32(48, 54, 60, 190));
    }
    if (points.empty()) {
        drawList->AddText(ImVec2(topLeft.x + 6.0f, topLeft.y + 6.0f), IM_COL32(120, 126, 132, 255), "No included corners");
    } else {
        for (const cv::Point2f& point : points) {
            if (!std::isfinite(point.x) || !std::isfinite(point.y)) {
                continue;
            }
            const float px = std::clamp(point.x, 0.0f, 1.0f);
            const float py = std::clamp(point.y, 0.0f, 1.0f);
            drawList->AddCircleFilled(
                ImVec2(topLeft.x + px * size.x, topLeft.y + py * size.y),
                1.9f,
                IM_COL32(96, 220, 150, 195),
                8);
        }
    }
    ImGui::PopID();
}


void CapturePanel::drawBottomPanels(const PanelContext& context, float height)
{
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    const float activityWidth = (ImGui::GetContentRegionAvail().x - spacing) * 0.58f;

    ImGui::BeginChild("##ActivityPanel", ImVec2(activityWidth, height), ImGuiChildFlags_Borders);
    {
        ImGui::PushStyleColor(ImGuiCol_Text, kAccent);
        ImGui::TextUnformatted("ACTIVITY");
        ImGui::PopStyleColor();

        const float clearWidth =
            ImGui::CalcTextSize("Clear").x + ImGui::GetStyle().FramePadding.x * 2.0f;
        ImGui::SameLine(ImGui::GetContentRegionMax().x - clearWidth);
        if (ImGui::SmallButton("Clear")) {
            logs_.clear();
        }

        ImGui::Separator();
        ImGui::BeginChild("##ActivityScroll");
        {
            if (logs_.empty()) {
                ImGui::TextDisabled("No activity yet.");
            } else {
                const bool wasAtBottom =
                    ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 2.0f;

                for (const LogEntry& entry : logs_) {
                    ImVec4 color = kTextMuted;
                    switch (entry.level) {
                    case LogLevel::Info:
                        color = ImVec4(0.75f, 0.77f, 0.79f, 1.0f);
                        break;
                    case LogLevel::Success:
                        color = kSuccess;
                        break;
                    case LogLevel::Warning:
                        color = kWarning;
                        break;
                    case LogLevel::Error:
                        color = kError;
                        break;
                    }

                    ImGui::PushStyleColor(ImGuiCol_Text, color);
                    ImGui::TextWrapped("[%s] %s", entry.time.c_str(), entry.message.c_str());
                    ImGui::PopStyleColor();
                }

                if (wasAtBottom) {
                    ImGui::SetScrollHereY(1.0f);
                }
            }
        }
        ImGui::EndChild();
    }
    ImGui::EndChild();

    ImGui::SameLine();

    ImGui::BeginChild("##HistoryPanel", ImVec2(0.0f, height), ImGuiChildFlags_Borders);
    {
        ImGui::PushStyleColor(ImGuiCol_Text, kAccent);
        ImGui::TextUnformatted("CAPTURE HISTORY");
        ImGui::PopStyleColor();
        ImGui::SameLine();
        ImGui::TextDisabled("(%zu pairs stored)", context.storedPairs);
        ImGui::Separator();

        if (history_.empty()) {
            ImGui::TextDisabled("No captures recorded yet.");
        } else if (ImGui::BeginTable(
                       "##HistoryTable",
                       4,
                       ImGuiTableFlags_RowBg |
                           ImGuiTableFlags_BordersInnerV |
                           ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("ID", ImGuiTableColumnFlags_WidthFixed, 56.0f);
            ImGui::TableSetupColumn("Captured (UTC)", ImGuiTableColumnFlags_WidthStretch, 1.55f);
            ImGui::TableSetupColumn("Resolution", ImGuiTableColumnFlags_WidthStretch, 1.15f);
            ImGui::TableSetupColumn("Files", ImGuiTableColumnFlags_WidthStretch, 1.55f);
            ImGui::TableHeadersRow();

            for (const CaptureRecord& record : history_) {
                ImGui::TableNextRow();

                ImGui::TableSetColumnIndex(0);
                ImGui::TextUnformatted(CaptureStorage::formatId(record.id).c_str());

                ImGui::TableSetColumnIndex(1);
                ImGui::TextUnformatted(displayTimestamp(record.capturedAtUtc).c_str());

                ImGui::TableSetColumnIndex(2);
                if (record.leftWidth == record.rightWidth &&
                    record.leftHeight == record.rightHeight) {
                    ImGui::Text("%d x %d", record.leftWidth, record.leftHeight);
                } else {
                    ImGui::Text(
                        "L %d x %d / R %d x %d",
                        record.leftWidth,
                        record.leftHeight,
                        record.rightWidth,
                        record.rightHeight);
                }

                ImGui::TableSetColumnIndex(3);
                ImGui::TextDisabled("%s", record.leftPath.c_str());
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip(
                        "%s\n%s\n%s\nLeft %d x %d | Right %d x %d",
                        record.leftPath.c_str(),
                        record.rightPath.c_str(),
                        record.capturedAtUtc.c_str(),
                        record.leftWidth,
                        record.leftHeight,
                        record.rightWidth,
                        record.rightHeight);
                }
            }

            ImGui::EndTable();
        }
    }
    ImGui::EndChild();
}

void CapturePanel::drawStatusBar(const PanelContext& context)
{
    ImGui::Separator();

    const ImU32 dotColor = !context.running
        ? kDotIdle
        : (context.streamStalled ? kDotWarning : kDotConnected);
    statusDot(dotColor);
    ImGui::SameLine(0.0f, 0.0f);

    const char* statusText = !context.running
        ? "Idle"
        : (context.streamStalled ? "Stream stalled" : "Capturing");
    ImGui::TextColored(colorFromU32(dotColor), "%s", statusText);

    ImGui::SameLine();
    ImGui::TextDisabled("| Stored pairs: %zu", context.storedPairs);

    if (context.running) {
        ImGui::SameLine();
        ImGui::TextDisabled("| Preview: %s fps", formatFps(context.measuredFps).c_str());
        ImGui::SameLine();
        ImGui::TextDisabled(
            "| Dropped pairs: %llu",
            static_cast<unsigned long long>(context.droppedPairs));
    }

    if (activeTab_ == AppTab::Calibration) {
        ImGui::SameLine();
        ImGui::TextDisabled(
            "| Calibration: %s",
            context.calibrationSourceLabel.empty() ? "none" : context.calibrationSourceLabel.c_str());
        if (context.hasActiveCalibrationSession) {
            ImGui::SameLine();
            ImGui::TextDisabled("| Session: %s", context.activeCalibrationSessionName.c_str());
        }
    }
}

std::string CapturePanel::deviceLabel(int slot) const
{
    if (slot < 0 || slot >= static_cast<int>(detectedDevices_.size())) {
        if (detectedDevices_.empty()) {
            return scanned_ ? "No cameras detected" : "Press Rescan cameras";
        }
        return "Select camera";
    }

    const DeviceInfo& device = detectedDevices_[static_cast<std::size_t>(slot)];
    std::ostringstream label;
    label << device.index << ": " << (device.name.empty() ? "Camera" : device.name);
    if (!device.shortId.empty()) {
        label << " [" << device.shortId << ']';
    }
    if (!device.available) {
        label << " (unavailable)";
    }
    return label.str();
}
