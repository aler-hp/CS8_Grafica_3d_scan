#include "CapturePanel.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cfloat>
#include <cmath>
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
            ImGui::TextWrapped("DirectShow reported no cameras.");
        } else {
            ImGui::TextDisabled(
                "%zu %s detected via DirectShow.",
                count,
                count == 1 ? "camera" : "cameras");
        }
    } else {
        ImGui::TextWrapped("Detects DirectShow devices and verifies availability.");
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
            if (view.patternDetected) {
                ImGui::TextColored(
                    kSuccess,
                    "Detected corners: %d / %d",
                    view.detectedCorners,
                    view.expectedCorners);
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

    ImGui::SeparatorText("Checkerboard pattern");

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
        ImGui::TextDisabled("%d corners expected per image.", currentPattern.cornerCount());
    }

    if (ImGui::SmallButton("Reset defaults (9 x 6, 25 mm)")) {
        if (patternColumns_ != 9 || patternRows_ != 6 || patternSquareSizeMm_ != 25.0) {
            patternColumns_ = 9;
            patternRows_ = 6;
            patternSquareSizeMm_ = 25.0;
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
            "Active session uses a different pattern. Create a new session to save with these settings.");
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

    ImGui::SeparatorText("Offline detection");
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
    ImGui::TextUnformatted("CALIBRATION DATASET");
    ImGui::PopStyleColor();
    ImGui::Separator();

    if (context.hasActiveCalibrationSession) {
        ImGui::Text("Active: %s", context.activeCalibrationSessionName.c_str());
        ImGui::TextDisabled(
            "Pattern %d x %d, %.2f mm | %s",
            context.activeCalibrationPattern.columns,
            context.activeCalibrationPattern.rows,
            context.activeCalibrationPattern.squareSizeMm,
            context.activeCalibrationSessionDirectory.c_str());
    } else {
        ImGui::TextDisabled("No active session. Saving creates one automatically.");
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
            label << session.name << "  (" << session.sampleCount << " samples";
            if (session.invalidCount > 0) {
                label << ", " << session.invalidCount << " invalid";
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
                ? "This session has no samples."
                : "Open or create a session to inspect saved samples.");
        return;
    }

    std::size_t validCount = 0;
    std::size_t invalidCount = 0;
    for (const CalibrationSample& sample : calibrationSamples_) {
        if (sample.valid) {
            ++validCount;
        } else {
            ++invalidCount;
        }
    }
    ImGui::TextDisabled("%zu valid, %zu invalid", validCount, invalidCount);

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
        ImGui::TableSetupColumn("Captured (UTC)", ImGuiTableColumnFlags_WidthStretch, 1.4f);
        ImGui::TableSetupColumn("Resolution", ImGuiTableColumnFlags_WidthStretch, 1.1f);
        ImGui::TableSetupColumn("Corners", ImGuiTableColumnFlags_WidthStretch, 0.8f);
        ImGui::TableSetupColumn("Status", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn("Actions", ImGuiTableColumnFlags_WidthFixed, 128.0f);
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
                ImGui::TextColored(kSuccess, "Valid");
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
            ImGui::BeginDisabled(sample.valid);
            if (ImGui::SmallButton("Delete")) {
                actions.deleteCalibrationSample = true;
                actions.calibrationSampleToDelete = sample.id;
            }
            ImGui::EndDisabled();
            if (sample.valid && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                ImGui::SetTooltip("Only invalid samples can be deleted.");
            }
            ImGui::PopID();
        }

        ImGui::EndTable();
    }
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
