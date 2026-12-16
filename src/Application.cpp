#include "Application.hpp"

#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <exception>
#include <iomanip>
#include <sstream>
#include <string>
#include <utility>

#include <opencv2/imgcodecs.hpp>

namespace {

constexpr const char* kWindowTitle = "Stereo Scanner - Passive Stereo Capture";
constexpr const char* kGlslVersion = "#version 330 core";

void applyDarkTheme(float scale)
{
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();

    style.WindowPadding = ImVec2(10.0f, 10.0f);
    style.FramePadding = ImVec2(8.0f, 4.0f);
    style.ItemSpacing = ImVec2(8.0f, 6.0f);
    style.ItemInnerSpacing = ImVec2(6.0f, 4.0f);
    style.IndentSpacing = 16.0f;
    style.ScrollbarSize = 12.0f;
    style.GrabMinSize = 10.0f;

    style.WindowRounding = 0.0f;
    style.ChildRounding = 4.0f;
    style.FrameRounding = 3.0f;
    style.PopupRounding = 4.0f;
    style.ScrollbarRounding = 3.0f;
    style.GrabRounding = 3.0f;
    style.TabRounding = 3.0f;

    style.WindowBorderSize = 0.0f;
    style.ChildBorderSize = 1.0f;
    style.PopupBorderSize = 1.0f;
    style.FrameBorderSize = 0.0f;
    style.TabBorderSize = 0.0f;

    ImVec4* colors = style.Colors;
    colors[ImGuiCol_Text] = ImVec4(0.86f, 0.87f, 0.88f, 1.00f);
    colors[ImGuiCol_TextDisabled] = ImVec4(0.47f, 0.49f, 0.51f, 1.00f);
    colors[ImGuiCol_WindowBg] = ImVec4(0.075f, 0.082f, 0.090f, 1.00f);
    colors[ImGuiCol_ChildBg] = ImVec4(0.095f, 0.102f, 0.110f, 1.00f);
    colors[ImGuiCol_PopupBg] = ImVec4(0.110f, 0.118f, 0.128f, 0.98f);
    colors[ImGuiCol_Border] = ImVec4(0.200f, 0.220f, 0.240f, 1.00f);
    colors[ImGuiCol_BorderShadow] = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);
    colors[ImGuiCol_FrameBg] = ImVec4(0.140f, 0.150f, 0.160f, 1.00f);
    colors[ImGuiCol_FrameBgHovered] = ImVec4(0.200f, 0.220f, 0.240f, 1.00f);
    colors[ImGuiCol_FrameBgActive] = ImVec4(0.240f, 0.270f, 0.300f, 1.00f);
    colors[ImGuiCol_TitleBg] = ImVec4(0.075f, 0.082f, 0.090f, 1.00f);
    colors[ImGuiCol_TitleBgActive] = ImVec4(0.075f, 0.082f, 0.090f, 1.00f);
    colors[ImGuiCol_TitleBgCollapsed] = ImVec4(0.075f, 0.082f, 0.090f, 1.00f);
    colors[ImGuiCol_MenuBarBg] = ImVec4(0.090f, 0.098f, 0.105f, 1.00f);
    colors[ImGuiCol_ScrollbarBg] = ImVec4(0.060f, 0.065f, 0.070f, 1.00f);
    colors[ImGuiCol_ScrollbarGrab] = ImVec4(0.240f, 0.260f, 0.280f, 1.00f);
    colors[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.320f, 0.350f, 0.370f, 1.00f);
    colors[ImGuiCol_ScrollbarGrabActive] = ImVec4(0.380f, 0.420f, 0.440f, 1.00f);
    colors[ImGuiCol_CheckMark] = ImVec4(0.47f, 0.70f, 0.62f, 1.00f);
    colors[ImGuiCol_SliderGrab] = ImVec4(0.45f, 0.62f, 0.55f, 1.00f);
    colors[ImGuiCol_SliderGrabActive] = ImVec4(0.55f, 0.75f, 0.65f, 1.00f);
    colors[ImGuiCol_Button] = ImVec4(0.170f, 0.200f, 0.230f, 1.00f);
    colors[ImGuiCol_ButtonHovered] = ImVec4(0.230f, 0.280f, 0.320f, 1.00f);
    colors[ImGuiCol_ButtonActive] = ImVec4(0.290f, 0.360f, 0.410f, 1.00f);
    colors[ImGuiCol_Header] = ImVec4(0.200f, 0.270f, 0.300f, 1.00f);
    colors[ImGuiCol_HeaderHovered] = ImVec4(0.250f, 0.340f, 0.380f, 1.00f);
    colors[ImGuiCol_HeaderActive] = ImVec4(0.310f, 0.420f, 0.460f, 1.00f);
    colors[ImGuiCol_Separator] = ImVec4(0.240f, 0.260f, 0.280f, 1.00f);
    colors[ImGuiCol_SeparatorHovered] = ImVec4(0.350f, 0.400f, 0.430f, 1.00f);
    colors[ImGuiCol_SeparatorActive] = ImVec4(0.450f, 0.560f, 0.520f, 1.00f);
    colors[ImGuiCol_ResizeGrip] = ImVec4(0.250f, 0.280f, 0.300f, 0.40f);
    colors[ImGuiCol_ResizeGripHovered] = ImVec4(0.350f, 0.420f, 0.400f, 0.70f);
    colors[ImGuiCol_ResizeGripActive] = ImVec4(0.450f, 0.560f, 0.520f, 0.90f);
    colors[ImGuiCol_Tab] = ImVec4(0.120f, 0.135f, 0.145f, 1.00f);
    colors[ImGuiCol_TabHovered] = ImVec4(0.230f, 0.300f, 0.320f, 1.00f);
    colors[ImGuiCol_TabSelected] = ImVec4(0.180f, 0.230f, 0.250f, 1.00f);
    colors[ImGuiCol_TabSelectedOverline] = ImVec4(0.450f, 0.650f, 0.570f, 1.00f);
    colors[ImGuiCol_TabDimmed] = ImVec4(0.100f, 0.110f, 0.120f, 1.00f);
    colors[ImGuiCol_TabDimmedSelected] = ImVec4(0.150f, 0.180f, 0.190f, 1.00f);
    colors[ImGuiCol_TabDimmedSelectedOverline] = ImVec4(0.300f, 0.400f, 0.370f, 1.00f);
    colors[ImGuiCol_PlotLines] = ImVec4(0.55f, 0.65f, 0.62f, 1.00f);
    colors[ImGuiCol_PlotLinesHovered] = ImVec4(0.65f, 0.80f, 0.72f, 1.00f);
    colors[ImGuiCol_PlotHistogram] = ImVec4(0.45f, 0.65f, 0.57f, 1.00f);
    colors[ImGuiCol_PlotHistogramHovered] = ImVec4(0.55f, 0.78f, 0.68f, 1.00f);
    colors[ImGuiCol_TableHeaderBg] = ImVec4(0.140f, 0.160f, 0.180f, 1.00f);
    colors[ImGuiCol_TableBorderStrong] = ImVec4(0.220f, 0.240f, 0.260f, 1.00f);
    colors[ImGuiCol_TableBorderLight] = ImVec4(0.170f, 0.185f, 0.200f, 1.00f);
    colors[ImGuiCol_TableRowBg] = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);
    colors[ImGuiCol_TableRowBgAlt] = ImVec4(1.00f, 1.00f, 1.00f, 0.025f);
    colors[ImGuiCol_TextSelectedBg] = ImVec4(0.35f, 0.55f, 0.48f, 0.35f);
    colors[ImGuiCol_DragDropTarget] = ImVec4(0.55f, 0.78f, 0.68f, 1.00f);
    colors[ImGuiCol_NavCursor] = ImVec4(0.47f, 0.70f, 0.62f, 1.00f);
    colors[ImGuiCol_NavWindowingHighlight] = ImVec4(0.70f, 0.70f, 0.70f, 0.70f);
    colors[ImGuiCol_NavWindowingDimBg] = ImVec4(0.10f, 0.10f, 0.10f, 0.35f);
    colors[ImGuiCol_ModalWindowDimBg] = ImVec4(0.05f, 0.05f, 0.05f, 0.55f);

    style.DisabledAlpha = 0.45f;
    style.ScaleAllSizes(scale);
}

std::filesystem::path preferredFontPath()
{
#ifdef _WIN32
    char* windowsDirectory = nullptr;
    std::size_t length = 0;
    if (_dupenv_s(&windowsDirectory, &length, "WINDIR") == 0 && windowsDirectory != nullptr) {
        const std::filesystem::path path =
            std::filesystem::path(windowsDirectory) / "Fonts" / "segoeui.ttf";
        std::free(windowsDirectory);
        return path;
    }
    std::free(windowsDirectory);
#else
    const char* windowsDirectory = std::getenv("WINDIR");
    if (windowsDirectory != nullptr) {
        return std::filesystem::path(windowsDirectory) / "Fonts" / "segoeui.ttf";
    }
#endif
    return std::filesystem::path("C:/Windows/Fonts/segoeui.ttf");
}

std::string describePairCount(std::size_t count)
{
    std::ostringstream stream;
    stream << count << (count == 1 ? " pair" : " pairs");
    return stream.str();
}

std::string trimWhitespace(std::string value)
{
    const auto isSpace = [](unsigned char c) { return std::isspace(c) != 0; };
    value.erase(value.begin(), std::find_if(value.begin(), value.end(), [&](char c) {
        return !isSpace(static_cast<unsigned char>(c));
    }));
    value.erase(std::find_if(value.rbegin(), value.rend(), [&](char c) {
        return !isSpace(static_cast<unsigned char>(c));
    }).base(), value.end());
    if (value.size() >= 2 &&
        ((value.front() == '"' && value.back() == '"') ||
            (value.front() == '\'' && value.back() == '\''))) {
        value = value.substr(1, value.size() - 2);
    }
    return value;
}

bool safeRelativePath(
    const std::filesystem::path& sessionDirectory,
    const std::string& relative,
    std::filesystem::path& result)
{
    if (relative.empty()) {
        return false;
    }
    const std::filesystem::path relativePath(relative);
    if (relativePath.is_absolute()) {
        return false;
    }
    for (const auto& component : relativePath) {
        if (component == "..") {
            return false;
        }
    }
    result = sessionDirectory / relativePath;
    return true;
}

std::string utcNowText()
{
    const std::time_t now = std::time(nullptr);
    std::tm utc{};
#ifdef _WIN32
    gmtime_s(&utc, &now);
#else
    gmtime_r(&now, &utc);
#endif
    char buffer[32] = {};
    std::strftime(buffer, sizeof(buffer), "%Y-%m-%dT%H:%M:%SZ", &utc);
    return std::string(buffer);
}

bool sameFilesystemPath(const std::string& a, const std::string& b)
{
    if (a.empty() || b.empty()) {
        return false;
    }
    const std::filesystem::path left = std::filesystem::path(a).lexically_normal();
    const std::filesystem::path right = std::filesystem::path(b).lexically_normal();
    return left.generic_string() == right.generic_string();
}

} // namespace

Application::Application(std::filesystem::path captureRoot)
    : captureRoot_(std::move(captureRoot))
    , storage_(captureRoot_)
    , calibrationStorage_(captureRoot_ / "calibration")
    , profileStorage_(captureRoot_ / "calibration" / "profiles")
{
}

Application::~Application()
{
    shutdown();
}

int Application::run()
{
    if (!initialize()) {
        shutdown();
        return 1;
    }

    while (!glfwWindowShouldClose(window_)) {
        glfwPollEvents();

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

        pollCalibrationDetection();

        const PanelContext context = buildPanelContext();
        const PanelActions actions = panel_.draw(context);

        // Render and present before potentially blocking camera operations.
        renderFrame();

        handlePanelActions(actions);
        updateCapture(actions.capturePair);
        maybeStartCalibrationDetection();
    }

    shutdown();
    return 0;
}

bool Application::initialize()
{
    fatalError_.clear();

    std::string storageError;
    storageReady_ = storage_.initialize(storageError);
    panel_.setDataRoot(captureRoot_);
    if (storageReady_) {
        panel_.setHistory(storage_.history());
    }

    std::string calibrationError;
    const bool calibrationStorageReady = calibrationStorage_.initialize(calibrationError);
    if (calibrationStorageReady) {
        refreshCalibrationSessions();
    } else {
        panel_.setCalibrationNotice(
            LogLevel::Error,
            "Calibration storage initialization failed: " + calibrationError);
    }

    std::string profileError;
    const bool profileStorageReady = profileStorage_.initialize(profileError);
    if (profileStorageReady) {
        refreshCameraProfiles();
    } else {
        panel_.log(
            LogLevel::Error,
            "Camera profile storage initialization failed: " + profileError);
        panel_.setCalibrationNotice(
            LogLevel::Error,
            "Camera profile storage initialization failed: " + profileError);
    }

    glfwSetErrorCallback(&Application::glfwErrorCallback);
    if (!glfwInit()) {
        return failInitialization("Failed to initialize GLFW.");
    }
    glfwInitialized_ = true;

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
#ifdef __APPLE__
    // macOS only provides 3.2+ core contexts when forward compatibility is requested.
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
#endif
    glfwWindowHint(GLFW_DOUBLEBUFFER, GLFW_TRUE);
    glfwWindowHint(GLFW_DEPTH_BITS, 0);
    glfwWindowHint(GLFW_STENCIL_BITS, 0);
    glfwWindowHint(GLFW_SAMPLES, 0);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);

    int monitorX = 0;
    int monitorY = 0;
    int monitorWidth = 1600;
    int monitorHeight = 900;
    GLFWmonitor* primaryMonitor = glfwGetPrimaryMonitor();
    if (primaryMonitor != nullptr) {
        glfwGetMonitorWorkarea(
            primaryMonitor,
            &monitorX,
            &monitorY,
            &monitorWidth,
            &monitorHeight);
    }

    int windowWidth = std::max(1000, static_cast<int>(monitorWidth * 0.90f));
    int windowHeight = std::max(650, static_cast<int>(monitorHeight * 0.90f));
    windowWidth = std::min(windowWidth, monitorWidth);
    windowHeight = std::min(windowHeight, monitorHeight);

    window_ = glfwCreateWindow(windowWidth, windowHeight, kWindowTitle, nullptr, nullptr);
    if (window_ == nullptr) {
        return failInitialization(
            "Failed to create an OpenGL 3.3 window. "
            "Update the graphics driver and run the application in a local session with OpenGL 3.3 support.");
    }

    glfwSetWindowSizeLimits(window_, 1000, 650, GLFW_DONT_CARE, GLFW_DONT_CARE);

    glfwMakeContextCurrent(window_);
    if (gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress)) == 0) {
        return failInitialization("Failed to load OpenGL functions with GLAD.");
    }
    glfwSwapInterval(1);

    float xScale = 1.0f;
    float yScale = 1.0f;
    glfwGetWindowContentScale(window_, &xScale, &yScale);
    dpiScale_ = std::clamp(std::max(xScale, yScale), 1.0f, 2.0f);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    imguiContextCreated_ = true;

    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigWindowsMoveFromTitleBarOnly = true;

    loadFonts();
    applyTheme();

    if (!ImGui_ImplGlfw_InitForOpenGL(window_, true)) {
        return failInitialization("Failed to initialize the Dear ImGui GLFW backend.");
    }
    imguiGlfwBackendInitialized_ = true;

    if (!ImGui_ImplOpenGL3_Init(kGlslVersion)) {
        return failInitialization("Failed to initialize the Dear ImGui OpenGL 3 backend.");
    }
    imguiOpenGlBackendInitialized_ = true;

    // Enumerate cameras before showing the window so the camera
    // selectors are already populated on the first frame.
    scanCameras();

    glfwShowWindow(window_);

    // Center the restore position, then maximize so the fixed tool layout has
    // the full work area (excluding the taskbar).
    int frameLeft = 0;
    int frameTop = 0;
    int frameRight = 0;
    int frameBottom = 0;
    glfwGetWindowFrameSize(window_, &frameLeft, &frameTop, &frameRight, &frameBottom);
    const int frameWidth = windowWidth + frameLeft + frameRight;
    const int frameHeight = windowHeight + frameTop + frameBottom;
    if (frameWidth <= monitorWidth && frameHeight <= monitorHeight) {
        glfwSetWindowPos(
            window_,
            monitorX + (monitorWidth - frameWidth) / 2 + frameLeft,
            monitorY + (monitorHeight - frameHeight) / 2 + frameTop);
    }
    glfwMaximizeWindow(window_);
    glfwFocusWindow(window_);

    if (storageReady_) {
        std::error_code error;
        const std::filesystem::path absoluteRoot = std::filesystem::absolute(captureRoot_, error);
        const std::string rootText = error ? captureRoot_.generic_string() : absoluteRoot.generic_string();
        panel_.log(
            LogLevel::Info,
            "Storage ready at " + rootText + " (" + describePairCount(storage_.pairCount()) + ").");
    } else {
        panel_.log(
            LogLevel::Error,
            "Capture storage initialization failed: " + storageError);
    }

    if (calibrationStorageReady) {
        std::error_code error;
        const std::filesystem::path calibrationRoot = calibrationStorage_.root();
        const std::filesystem::path absoluteRoot = std::filesystem::absolute(calibrationRoot, error);
        const std::string rootText = error ? calibrationRoot.generic_string() : absoluteRoot.generic_string();
        panel_.log(
            LogLevel::Info,
            "Calibration storage ready at " + rootText + " (" +
                std::to_string(calibrationSessions_.size()) + " sessions).");
    } else {
        panel_.log(
            LogLevel::Error,
            "Calibration storage initialization failed: " + calibrationError);
    }

    if (profileStorageReady) {
        std::error_code error;
        const std::filesystem::path profileRoot = profileStorage_.root();
        const std::filesystem::path absoluteRoot = std::filesystem::absolute(profileRoot, error);
        const std::string rootText = error ? profileRoot.generic_string() : absoluteRoot.generic_string();
        panel_.log(
            LogLevel::Info,
            "Camera profile storage ready at " + rootText + " (" +
                std::to_string(cameraProfiles_.size()) + " profiles).");
    }

    panel_.log(
        LogLevel::Info,
        "OpenGL " + glString(GL_VERSION) + " | " + glString(GL_RENDERER));
    panel_.log(
        LogLevel::Info,
        "Ready. Verify the selected cameras, then press Start. Space captures a pair while running in the Capture tab.");

    std::printf(
        "Stereo Scanner\nOpenGL: %s\nRenderer: %s\nStorage: %s\n",
        glString(GL_VERSION).c_str(),
        glString(GL_RENDERER).c_str(),
        captureRoot_.generic_string().c_str());

    return true;
}

bool Application::failInitialization(const std::string& message)
{
    fatalError_ = message;
    std::fprintf(stderr, "%s\n", message.c_str());
    return false;
}

void Application::shutdown()
{
    ++calibrationGeneration_;
    pendingCalibration_ = PendingCalibrationDetection{};

    if (window_ != nullptr) {
        glfwMakeContextCurrent(window_);

        leftTexture_.release();
        rightTexture_.release();
        calibrationLeftTexture_.release();
        calibrationRightTexture_.release();
        capture_.stop();

        if (imguiOpenGlBackendInitialized_) {
            ImGui_ImplOpenGL3_Shutdown();
            imguiOpenGlBackendInitialized_ = false;
        }
        if (imguiGlfwBackendInitialized_) {
            ImGui_ImplGlfw_Shutdown();
            imguiGlfwBackendInitialized_ = false;
        }
        if (imguiContextCreated_) {
            ImGui::DestroyContext();
            imguiContextCreated_ = false;
        }

        glfwDestroyWindow(window_);
        window_ = nullptr;
    }

    if (glfwInitialized_) {
        glfwTerminate();
        glfwInitialized_ = false;
    }
}

void Application::loadFonts()
{
    ImGuiIO& io = ImGui::GetIO();
    ImFontConfig fontConfig;
    fontConfig.OversampleH = 2;
    fontConfig.OversampleV = 2;

    const float fontSize = 16.0f * dpiScale_;
    std::filesystem::path fontPath = preferredFontPath();

    std::error_code error;
    if (std::filesystem::exists(fontPath, error) && !error) {
        ImFont* font = io.Fonts->AddFontFromFileTTF(fontPath.string().c_str(), fontSize, &fontConfig);
        if (font != nullptr) {
            return;
        }
    }

    fontConfig.SizePixels = 13.0f * dpiScale_;
    io.Fonts->AddFontDefault(&fontConfig);
    panel_.log(LogLevel::Warning, "Segoe UI was not available; using the default ImGui font.");
}

void Application::applyTheme()
{
    applyDarkTheme(dpiScale_);
}

PanelContext Application::buildPanelContext() const
{
    PanelContext context;
    context.running = capture_.isRunning();
    context.storageReady = storageReady_;
    context.measuredFps = capture_.measuredFps();
    context.storedPairs = storage_.pairCount();
    context.droppedPairs = capture_.droppedPairs();
    context.streamStalled =
        context.running &&
        lastSuccessfulFrameTime_ > 0.0 &&
        (glfwGetTime() - lastSuccessfulFrameTime_) > 1.5;

    auto makeView = [&](const CameraStatus& status, const Texture2D& texture) {
        PanelCameraView view;
        view.connected = context.running && status.open;
        view.hasFrame = context.running && capture_.hasFrames() && texture.valid();
        view.textureId = texture.id();
        view.textureWidth = texture.width();
        view.textureHeight = texture.height();
        view.frameWidth = status.width;
        view.frameHeight = status.height;
        view.reportedFps = status.reportedFps;
        view.fourcc = status.fourcc;
        view.backend = status.backend;
        view.deviceIndex = status.deviceIndex;
        return view;
    };

    context.left = makeView(capture_.leftStatus(), leftTexture_);
    context.right = makeView(capture_.rightStatus(), rightTexture_);

    context.calibrationSource = calibrationSource_;
    if (calibrationSource_ == CalibrationSourceKind::Live) {
        context.calibrationSourceLabel = context.running
            ? "Live cameras"
            : "Live cameras (stopped)";
    } else if (calibrationSource_ == CalibrationSourceKind::OfflinePair) {
        context.calibrationSourceLabel = "Offline image pair";
    } else {
        context.calibrationSourceLabel =
            "Stored sample " + CalibrationStorage::formatId(inspectedCalibrationSampleId_);
    }

    const PatternConfig currentPattern = panel_.patternConfig();
    const PatternConfig expectedPattern =
        (calibrationSource_ == CalibrationSourceKind::SessionSample && hasActiveCalibrationSession_)
        ? activeCalibrationSession_.pattern
        : currentPattern;
    const int expectedCorners = expectedPattern.valid() ? expectedPattern.cornerCount() : 0;

    auto makeCalibrationView = [&](const DetectionResult& detection,
                                   const Texture2D& texture,
                                   const cv::Mat& image,
                                   const std::vector<cv::Point2f>& reprojectedCorners) {
        PanelCameraView view;
        view.hasFrame = calibrationDisplay_.hasImage && !image.empty() && texture.valid();
        view.textureId = texture.id();
        view.textureWidth = texture.width();
        view.textureHeight = texture.height();
        view.frameWidth = image.cols;
        view.frameHeight = image.rows;
        view.undistortedPreview = calibrationPreviewUndistorted_;
        view.showDetection = !calibrationPreviewUndistorted_;
        view.patternDetected = detection.complete();
        view.detectedCorners = static_cast<int>(detection.corners.size());
        view.expectedCorners = expectedCorners;
        const PatternConfig displayPattern = calibrationDisplay_.pattern.valid()
            ? calibrationDisplay_.pattern
            : expectedPattern;
        view.patternColumns = displayPattern.valid() ? displayPattern.columns : 0;
        view.patternRows = displayPattern.valid() ? displayPattern.rows : 0;
        view.corners = detection.corners;
        if (!calibrationPreviewUndistorted_) {
            view.reprojectedCorners = reprojectedCorners;
        }
        return view;
    };

    context.calibrationLeft = makeCalibrationView(
        calibrationDisplay_.detection.left,
        calibrationLeftTexture_,
        calibrationDisplay_.leftImage,
        calibrationDisplay_.leftReprojectedCorners);
    context.calibrationRight = makeCalibrationView(
        calibrationDisplay_.detection.right,
        calibrationRightTexture_,
        calibrationDisplay_.rightImage,
        calibrationDisplay_.rightReprojectedCorners);
    context.calibrationPending = hasCurrentPendingDetection();
    context.calibrationExpectedCorners = expectedCorners;

    std::string saveBlockReason;
    if (calibrationSource_ == CalibrationSourceKind::SessionSample) {
        saveBlockReason = "Stored samples are opened for inspection only; saving is disabled.";
    } else if (!calibrationDisplay_.hasImage ||
        !calibrationLeftTexture_.valid() ||
        !calibrationRightTexture_.valid()) {
        saveBlockReason = "Load an offline image pair or start the cameras and wait for a live snapshot.";
    } else if (!currentPattern.valid()) {
        saveBlockReason = "Pattern configuration is invalid.";
    } else if (calibrationDisplay_.pattern != currentPattern) {
        saveBlockReason = "Pattern configuration changed; wait for detection with the current pattern.";
    } else if (!calibrationDisplay_.detection.left.complete() ||
        !calibrationDisplay_.detection.right.complete()) {
        if (context.calibrationPending) {
            saveBlockReason = "Waiting for pattern detection to finish.";
        } else if (!calibrationDisplay_.detection.left.complete() &&
            !calibrationDisplay_.detection.right.complete()) {
            saveBlockReason = "The complete checkerboard must be detected in both images.";
        } else if (!calibrationDisplay_.detection.left.complete()) {
            saveBlockReason = "The complete checkerboard is not detected in the left image.";
        } else {
            saveBlockReason = "The complete checkerboard is not detected in the right image.";
        }
    } else if (!calibrationStorage_.initialized()) {
        saveBlockReason = "Calibration storage is not initialized.";
    } else if (hasActiveCalibrationSession_) {
        CalibrationSessionKind expectedKind = CalibrationSessionKind::FullIntrinsic;
        if (panel_.workflowMode() == CalibrationWorkflowMode::QuickRecalibration) {
            expectedKind = CalibrationSessionKind::QuickStereoRecalibration;
        } else if (panel_.workflowMode() == CalibrationWorkflowMode::ValidationOnly) {
            expectedKind = CalibrationSessionKind::Validation;
        }
        if (activeCalibrationSession_.kind != expectedKind) {
            saveBlockReason =
                "Active dataset kind does not match the selected workflow mode. "
                "Open/create a matching dataset or switch workflow mode.";
        }
    }

    context.calibrationCanSave = saveBlockReason.empty();
    context.calibrationSaveBlockReason = saveBlockReason;

    context.hasActiveCalibrationSession = hasActiveCalibrationSession_;
    if (hasActiveCalibrationSession_) {
        context.activeCalibrationSessionName = activeCalibrationSession_.name;
        context.activeCalibrationSessionDirectory =
            activeCalibrationSession_.directory.generic_string();
        context.activeCalibrationPattern = activeCalibrationSession_.pattern;
        context.activeCalibrationSessionKind = activeCalibrationSession_.kind;
        context.activeCalibrationSessionStatus = activeCalibrationSession_.status;
        context.activeLeftProfileId = activeCalibrationSession_.leftProfileId;
        context.activeRightProfileId = activeCalibrationSession_.rightProfileId;
        context.activeRig = activeCalibrationSession_.rig;
    }

    context.profileStorageReady = profileStorage_.initialized();
    const CameraConfigurationSnapshot leftSnapshot = cameraConfigurationSnapshot(true);
    const CameraConfigurationSnapshot rightSnapshot = cameraConfigurationSnapshot(false);
    const bool configurationConfirmed = panel_.configurationConfirmed();
    for (const CameraProfile& profile : cameraProfiles_) {
        ProfileCompatibility leftCompatibility = checkProfileCompatibility(
            profile,
            leftSnapshot.identity,
            leftSnapshot.width,
            leftSnapshot.height,
            configurationConfirmed);
        ProfileCompatibility rightCompatibility = checkProfileCompatibility(
            profile,
            rightSnapshot.identity,
            rightSnapshot.width,
            rightSnapshot.height,
            configurationConfirmed);
        if (profile.pattern != currentPattern) {
            const std::string issue =
                "Profile pattern configuration does not match the current checkerboard pattern.";
            leftCompatibility.compatible = false;
            leftCompatibility.issues.push_back(issue);
            rightCompatibility.compatible = false;
            rightCompatibility.issues.push_back(issue);
        }
        context.leftProfileCompatibility.push_back(
            ProfileCompatibilityEntry{ profile.id, std::move(leftCompatibility) });
        context.rightProfileCompatibility.push_back(
            ProfileCompatibilityEntry{ profile.id, std::move(rightCompatibility) });
    }

    const CameraProfile* selectedLeft = findProfileById(panel_.selectedLeftProfileId());
    const CameraProfile* selectedRight = findProfileById(panel_.selectedRightProfileId());
    context.undistortedPreviewAvailable =
        selectedLeft != nullptr && selectedRight != nullptr &&
        selectedLeft->usable() && selectedRight->usable();
    context.undistortedPreview = calibrationUndistortedPreview_;

    if (hasLastCalibrationResults_) {
        context.calibrationLeftResult = &lastCalibrationLeft_;
        context.calibrationRightResult = &lastCalibrationRight_;
        context.calibrationCoverageLeft = calibrationCoverageLeft_;
        context.calibrationCoverageRight = calibrationCoverageRight_;
    }
    if (hasValidationResults_) {
        context.validationLeftReport = &validationLeft_;
        context.validationRightReport = &validationRight_;
    }
    return context;
}

void Application::handlePanelActions(const PanelActions& actions)
{
    if (actions.stopCameras) {
        stopCapture();
    }
    if (actions.startCameras) {
        startCapture();
    }
    if (actions.scanDevices) {
        scanCameras();
    }

    if (actions.patternChanged) {
        invalidateCalibrationDisplayForPattern();
    }
    if (actions.loadOfflinePair) {
        loadOfflineCalibrationPair(panel_.offlineLeftPath(), panel_.offlineRightPath());
    }
    if (actions.useLiveCalibrationSource) {
        useLiveCalibrationSource();
    }
    if (actions.newCalibrationSession) {
        newCalibrationSession();
    }
    if (actions.openCalibrationSession) {
        openCalibrationSession(panel_.selectedCalibrationSessionPath());
    }
    if (actions.saveCalibrationPair) {
        saveCalibrationPair();
    }
    if (actions.deleteCalibrationSample) {
        deleteCalibrationSample(actions.calibrationSampleToDelete);
    }
    if (actions.setSampleExcluded) {
        setCalibrationSampleExcluded(
            actions.calibrationSampleToToggleExclusion,
            actions.calibrationSampleExclude);
    }
    if (actions.inspectCalibrationSample) {
        inspectCalibrationSample(actions.calibrationSampleToInspect);
    }
    if (actions.calibrateIntrinsics) {
        runIntrinsicCalibration();
    }
    if (actions.validateProfiles) {
        runValidation();
    }
    if (actions.saveProfileLeft) {
        saveCalibrationProfile(true);
    }
    if (actions.saveProfileRight) {
        saveCalibrationProfile(false);
    }
    if (actions.recordValidationLeft) {
        recordValidationStatus(true);
    }
    if (actions.recordValidationRight) {
        recordValidationStatus(false);
    }
    if (actions.invalidateLeftProfile) {
        invalidateSelectedProfile(true);
    }
    if (actions.invalidateRightProfile) {
        invalidateSelectedProfile(false);
    }
    if (actions.setUndistortedPreview) {
        if (actions.undistortedPreview) {
            const CameraProfile* leftProfile = findProfileById(panel_.selectedLeftProfileId());
            const CameraProfile* rightProfile = findProfileById(panel_.selectedRightProfileId());
            if (leftProfile == nullptr || rightProfile == nullptr ||
                !leftProfile->usable() || !rightProfile->usable()) {
                calibrationUndistortedPreview_ = false;
                const std::string message =
                    "Select usable left and right camera profiles before enabling undistorted preview.";
                setCalibrationNotice(LogLevel::Warning, message);
                panel_.log(LogLevel::Warning, message);
            } else {
                calibrationUndistortedPreview_ = true;
            }
        } else {
            calibrationUndistortedPreview_ = false;
        }
        refreshCalibrationPreviewTextures();
    }
    syncCalibrationPreviewForProfileChanges();
}

void Application::startCapture()
{
    const CameraRequest request = panel_.requestedSettings();
    const DeviceInfo* leftDevice = panel_.leftDevice();
    const DeviceInfo* rightDevice = panel_.rightDevice();
    if (leftDevice == nullptr || rightDevice == nullptr || !panel_.hasValidCameraSelection()) {
        panel_.log(LogLevel::Error, "Select two different available cameras before starting capture.");
        return;
    }

    auto describeDevice = [](const DeviceInfo& device) {
        std::ostringstream text;
        text << device.index << " \"" << device.name << "\"";
        if (!device.shortId.empty()) {
            text << " [" << device.shortId << "]";
        }
        text << " (" << device.backend << ')';
        return text.str();
    };

    std::ostringstream message;
    message << "Opening left camera " << describeDevice(*leftDevice)
            << " and right camera " << describeDevice(*rightDevice)
            << " (" << request.width << " x " << request.height << " @ "
            << std::fixed << std::setprecision(1) << request.fps << " fps"
            << (request.requestMjpeg ? ", MJPEG requested" : "") << ")...";
    panel_.log(LogLevel::Info, message.str());

    const StartReport report = capture_.start(*leftDevice, *rightDevice, request);

    for (const std::string& info : report.info) {
        panel_.log(LogLevel::Info, info);
    }
    for (const std::string& warning : report.warnings) {
        panel_.log(LogLevel::Warning, warning);
    }

    leftTexture_.release();
    rightTexture_.release();
    consecutiveFailures_ = 0;
    lastSuccessfulFrameTime_ = 0.0;

    if (!report.success) {
        panel_.log(LogLevel::Error, report.error);
        return;
    }

    resetLiveCalibrationDisplay();

    panel_.log(LogLevel::Success, "Capture started.");
    writeCaptureSessionMetadata();
}

void Application::resetLiveCalibrationDisplay()
{
    // Starting or stopping the cameras makes any live calibration snapshot and
    // pending detection obsolete. Offline and stored-sample views are kept.
    if (calibrationSource_ != CalibrationSourceKind::Live) {
        return;
    }
    ++calibrationGeneration_;
    offlineDetectionNeeded_ = false;
    calibrationDisplay_ = CalibrationDisplayState{};
    calibrationCapturedAt_ = {};
    calibrationLeftTexture_.release();
    calibrationRightTexture_.release();
    calibrationPreviewUndistorted_ = false;
    previewTexturesLeftProfileId_.clear();
    previewTexturesRightProfileId_.clear();
}

void Application::stopCapture()
{
    const bool wasRunning = capture_.isRunning();
    const bool hadTextures = leftTexture_.valid() || rightTexture_.valid();

    capture_.stop();
    leftTexture_.release();
    rightTexture_.release();

    resetLiveCalibrationDisplay();

    consecutiveFailures_ = 0;
    lastSuccessfulFrameTime_ = 0.0;

    if (wasRunning || hadTextures) {
        panel_.log(LogLevel::Info, "Capture stopped.");
    }
}

void Application::scanCameras()
{
    panel_.log(
        LogLevel::Info,
        std::string("Scanning ") + StereoCapture::platformBackendName() +
            " cameras and checking availability...");
    std::vector<DeviceInfo> devices = StereoCapture::enumerateDevices();
    panel_.setDetectedDevices(devices);

    if (devices.empty()) {
        panel_.log(
            LogLevel::Warning,
            std::string("No ") + StereoCapture::platformBackendName() +
                " cameras responded. Check connections, drivers and camera privacy settings"
#ifdef __APPLE__
                " (System Settings > Privacy & Security > Camera must allow the terminal or app)"
#endif
                ".");
        return;
    }

    std::ostringstream summary;
    summary << "Detected " << devices.size() << (devices.size() == 1 ? " camera: " : " cameras: ");
    bool anyUnavailable = false;
    for (std::size_t i = 0; i < devices.size(); ++i) {
        if (i != 0) {
            summary << "; ";
        }
        const DeviceInfo& device = devices[i];
        summary << device.index << " \"" << device.name << "\"";
        if (!device.shortId.empty()) {
            summary << " [" << device.shortId << "]";
        }
        summary << " (" << device.backend << ", ";
        if (!device.available) {
            anyUnavailable = true;
            summary << "unavailable";
        } else {
            summary << device.width << " x " << device.height;
            if (device.reportedFps > 0.0) {
                summary << " @ " << std::fixed << std::setprecision(1) << device.reportedFps << " fps";
            }
            if (!device.fourcc.empty()) {
                summary << ", " << device.fourcc;
            }
        }
        summary << ')';
    }
    panel_.log(LogLevel::Info, summary.str());

    if (anyUnavailable) {
        panel_.log(
            LogLevel::Warning,
            "One or more cameras are unavailable (in use by another application or not responding). "
            "Close other camera applications and click Rescan cameras.");
    }
}

void Application::updateCapture(bool captureRequested)
{
    if (!capture_.isRunning()) {
        return;
    }

    if (!capture_.grabPair()) {
        if (captureRequested) {
            panel_.log(LogLevel::Warning, "Capture skipped: no complete frame pair was acquired.");
        }
        handleAcquisitionFailure();
        return;
    }

    if (consecutiveFailures_ > 0) {
        panel_.log(LogLevel::Info, "Frame acquisition recovered.");
        consecutiveFailures_ = 0;
    }

    if (panel_.activeTab() == AppTab::Capture) {
        const bool leftUploaded = leftTexture_.upload(capture_.leftFrame());
        const bool rightUploaded = rightTexture_.upload(capture_.rightFrame());
        if (!leftUploaded || !rightUploaded) {
            panel_.log(LogLevel::Error, "Failed to upload a frame to an OpenGL texture.");
            stopCapture();
            return;
        }
    }

    lastSuccessfulFrameTime_ = glfwGetTime();

    if (captureRequested) {
        if (storageReady_) {
            saveCurrentPair();
        } else {
            panel_.log(LogLevel::Error, "Pair capture is unavailable because storage is not initialized.");
        }
    }
}

void Application::saveCurrentPair()
{
    CaptureInput input;
    input.left = capture_.leftFrame();
    input.right = capture_.rightFrame();
    input.capturedAt = capture_.frameHostTime();
    input.leftTimestampMs = capture_.leftTimestampMs();
    input.rightTimestampMs = capture_.rightTimestampMs();
    input.leftReportedFps = capture_.leftStatus().reportedFps;
    input.rightReportedFps = capture_.rightStatus().reportedFps;
    input.leftFourcc = capture_.leftStatus().fourcc;
    input.rightFourcc = capture_.rightStatus().fourcc;

    const SaveResult result = storage_.savePair(input);
    if (!result.success) {
        panel_.log(LogLevel::Error, "Could not store the pair: " + result.error);
        return;
    }

    panel_.addCapture(result.record);
    panel_.log(
        LogLevel::Success,
        "Stored pair " + CaptureStorage::formatId(result.record.id) +
            " (" + result.record.leftPath + ", " + result.record.rightPath + ").");
    writeCaptureSessionMetadata();
}

void Application::handleAcquisitionFailure()
{
    ++consecutiveFailures_;

    if (consecutiveFailures_ == 1) {
        const std::string& error = capture_.lastError();
        panel_.log(
            LogLevel::Error,
            error.empty() ? "Frame acquisition failed." : error);
    } else if (consecutiveFailures_ % 30 == 0) {
        std::ostringstream message;
        message << "Frame acquisition is still failing (" << consecutiveFailures_ << " attempts).";
        panel_.log(LogLevel::Warning, message.str());
    }

    if (consecutiveFailures_ >= 90) {
        panel_.log(
            LogLevel::Error,
            "Frame acquisition failed repeatedly; stopping the cameras.");
        stopCapture();
    }
}

void Application::refreshCalibrationSessions()
{
    calibrationSessions_ = calibrationStorage_.listSessions();
    panel_.setCalibrationSessions(calibrationSessions_);
}

void Application::setCalibrationNotice(LogLevel level, const std::string& message)
{
    panel_.setCalibrationNotice(level, message);
}

void Application::refreshCameraProfiles()
{
    cameraProfiles_ = profileStorage_.listProfiles();
    panel_.setCameraProfiles(cameraProfiles_);
}

CameraIdentity Application::cameraIdentityFromDevice(const DeviceInfo* device) const
{
    CameraIdentity identity;
    if (device == nullptr) {
        return identity;
    }
    identity.deviceId = device->deviceId;
    identity.name = device->name;
    identity.shortId = device->shortId;
    identity.deviceIndex = device->index;
    identity.backend = device->backend;
    return identity;
}

CaptureConfiguration Application::currentCaptureConfiguration(bool left) const
{
    CaptureConfiguration config;
    const CameraRequest request = panel_.requestedSettings();
    config.width = request.width;
    config.height = request.height;
    config.fps = request.fps;

    if (capture_.isRunning()) {
        const CameraStatus& status = left ? capture_.leftStatus() : capture_.rightStatus();
        if (status.open) {
            if (status.width > 0) {
                config.width = status.width;
            }
            if (status.height > 0) {
                config.height = status.height;
            }
            if (status.reportedFps > 0.0) {
                config.fps = status.reportedFps;
            }
            config.fourcc = status.fourcc;
            config.backend = status.backend;
        }
    }
    if (config.backend.empty()) {
        const DeviceInfo* device = left ? panel_.leftDevice() : panel_.rightDevice();
        if (device != nullptr) {
            config.backend = device->backend;
        }
    }
    return config;
}

Application::CameraConfigurationSnapshot Application::cameraConfigurationSnapshot(bool left) const
{
    CameraConfigurationSnapshot snapshot;
    const DeviceInfo* device = left ? panel_.leftDevice() : panel_.rightDevice();
    snapshot.identity = cameraIdentityFromDevice(device);
    if (!snapshot.identity.hasHardwareId() && hasActiveCalibrationSession_) {
        snapshot.identity = left ? activeCalibrationSession_.leftCamera : activeCalibrationSession_.rightCamera;
        if (!snapshot.identity.hasHardwareId()) {
            const std::string& profileId = left
                ? activeCalibrationSession_.leftProfileId
                : activeCalibrationSession_.rightProfileId;
            if (const CameraProfile* profile = findProfileById(profileId)) {
                snapshot.identity = profile->hardware;
            }
        }
    }

    if (hasActiveCalibrationSession_ && !activeCalibrationSamples_.empty()) {
        for (const CalibrationSample& sample : activeCalibrationSamples_) {
            if (!sample.valid) {
                continue;
            }
            snapshot.width = left ? sample.leftWidth : sample.rightWidth;
            snapshot.height = left ? sample.leftHeight : sample.rightHeight;
            if (snapshot.width > 0 && snapshot.height > 0) {
                break;
            }
        }
    }
    if ((snapshot.width <= 0 || snapshot.height <= 0) &&
        calibrationSource_ != CalibrationSourceKind::Live &&
        !calibrationDisplay_.leftImage.empty() && !calibrationDisplay_.rightImage.empty()) {
        const cv::Mat& image = left ? calibrationDisplay_.leftImage : calibrationDisplay_.rightImage;
        snapshot.width = image.cols;
        snapshot.height = image.rows;
    }
    if ((snapshot.width <= 0 || snapshot.height <= 0) && capture_.isRunning()) {
        const CameraStatus& status = left ? capture_.leftStatus() : capture_.rightStatus();
        if (status.width > 0 && status.height > 0) {
            snapshot.width = status.width;
            snapshot.height = status.height;
        }
    }
    if ((snapshot.width <= 0 || snapshot.height <= 0) && hasActiveCalibrationSession_) {
        const std::string& profileId = left
            ? activeCalibrationSession_.leftProfileId
            : activeCalibrationSession_.rightProfileId;
        if (const CameraProfile* profile = findProfileById(profileId)) {
            snapshot.width = profile->imageWidth;
            snapshot.height = profile->imageHeight;
        }
    }
    if (snapshot.width <= 0 || snapshot.height <= 0) {
        const CameraRequest request = panel_.requestedSettings();
        snapshot.width = request.width;
        snapshot.height = request.height;
    }
    return snapshot;
}

const CameraProfile* Application::findProfileById(const std::string& profileId) const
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

bool Application::selectedProfilesCompatible(std::string& reason) const
{
    const std::string leftId = panel_.selectedLeftProfileId();
    const std::string rightId = panel_.selectedRightProfileId();
    if (leftId.empty() || rightId.empty()) {
        reason = "Select both a left and a right camera profile.";
        return false;
    }
    if (leftId == rightId) {
        reason = "Left and right camera profiles must be different.";
        return false;
    }
    if (!panel_.configurationConfirmed()) {
        reason = "Explicit confirmation is required: camera identity, resolution, focus and optical setup are unchanged.";
        return false;
    }

    const PatternConfig currentPattern = panel_.patternConfig();
    for (int side = 0; side < 2; ++side) {
        const bool left = side == 0;
        const std::string& profileId = left ? leftId : rightId;
        const CameraProfile* profile = findProfileById(profileId);
        if (profile == nullptr) {
            reason = std::string(left ? "Left" : "Right") + " selected profile was not found.";
            return false;
        }
        if (profile->pattern != currentPattern) {
            reason = std::string(left ? "Left" : "Right") +
                " profile pattern configuration does not match the current checkerboard pattern.";
            return false;
        }
        const CameraConfigurationSnapshot snapshot = cameraConfigurationSnapshot(left);
        const ProfileCompatibility compatibility = checkProfileCompatibility(
            *profile,
            snapshot.identity,
            snapshot.width,
            snapshot.height,
            true);
        if (!compatibility.compatible) {
            reason = std::string(left ? "Left" : "Right") + " profile is incompatible";
            if (!compatibility.issues.empty()) {
                reason += ": " + compatibility.issues.front();
            } else {
                reason += " with the current camera configuration.";
            }
            return false;
        }
    }
    return true;
}

void Application::updateSampleCounts(CalibrationSessionInfo& info) const
{
    info.sampleCount = activeCalibrationSamples_.size();
    info.invalidCount = 0;
    info.excludedCount = 0;
    for (const CalibrationSample& sample : activeCalibrationSamples_) {
        if (!sample.valid) {
            ++info.invalidCount;
        }
        if (sample.excluded) {
            ++info.excludedCount;
        }
    }
}

void Application::resetLatestCalibrationResults()
{
    hasLastCalibrationResults_ = false;
    lastCalibrationLeft_ = IntrinsicCalibrationResult{};
    lastCalibrationRight_ = IntrinsicCalibrationResult{};
    lastCalibrationSessionDirectory_.clear();
    calibrationCoverageLeft_.clear();
    calibrationCoverageRight_.clear();

    hasValidationResults_ = false;
    validationLeft_ = ValidationReport{};
    validationRight_ = ValidationReport{};
    validationSessionDirectory_.clear();

    calibrationDisplay_.leftReprojectedCorners.clear();
    calibrationDisplay_.rightReprojectedCorners.clear();
}

void Application::refreshCalibrationPreviewTextures()
{
    if (!calibrationDisplay_.hasImage ||
        calibrationDisplay_.leftImage.empty() ||
        calibrationDisplay_.rightImage.empty()) {
        calibrationPreviewUndistorted_ = false;
        return;
    }

    const std::string leftId = panel_.selectedLeftProfileId();
    const std::string rightId = panel_.selectedRightProfileId();
    const CameraProfile* leftProfile = findProfileById(leftId);
    const CameraProfile* rightProfile = findProfileById(rightId);

    cv::Mat leftUpload = calibrationDisplay_.leftImage;
    cv::Mat rightUpload = calibrationDisplay_.rightImage;
    bool useUndistorted = calibrationUndistortedPreview_ &&
        leftProfile != nullptr && rightProfile != nullptr &&
        leftProfile->usable() && rightProfile->usable();

    if (useUndistorted) {
        cv::Mat leftUndistorted =
            IntrinsicCalibration::undistortImage(calibrationDisplay_.leftImage, *leftProfile);
        cv::Mat rightUndistorted =
            IntrinsicCalibration::undistortImage(calibrationDisplay_.rightImage, *rightProfile);
        if (!leftUndistorted.empty() && !rightUndistorted.empty()) {
            leftUpload = std::move(leftUndistorted);
            rightUpload = std::move(rightUndistorted);
        } else {
            useUndistorted = false;
        }
    }

    if (!calibrationLeftTexture_.upload(leftUpload) || !calibrationRightTexture_.upload(rightUpload)) {
        calibrationLeftTexture_.release();
        calibrationRightTexture_.release();
        calibrationPreviewUndistorted_ = false;
        previewTexturesLeftProfileId_.clear();
        previewTexturesRightProfileId_.clear();
        panel_.log(LogLevel::Error, "Failed to upload the calibration preview to OpenGL textures.");
        return;
    }
    calibrationPreviewUndistorted_ = useUndistorted;
    previewTexturesLeftProfileId_ = leftId;
    previewTexturesRightProfileId_ = rightId;
}

void Application::syncCalibrationPreviewForProfileChanges()
{
    if (!calibrationUndistortedPreview_) {
        return;
    }
    const CameraProfile* leftProfile = findProfileById(panel_.selectedLeftProfileId());
    const CameraProfile* rightProfile = findProfileById(panel_.selectedRightProfileId());
    if (leftProfile == nullptr || rightProfile == nullptr ||
        !leftProfile->usable() || !rightProfile->usable()) {
        calibrationUndistortedPreview_ = false;
        if (calibrationDisplay_.hasImage) {
            refreshCalibrationPreviewTextures();
        }
        return;
    }
    if (panel_.selectedLeftProfileId() != previewTexturesLeftProfileId_ ||
        panel_.selectedRightProfileId() != previewTexturesRightProfileId_) {
        refreshCalibrationPreviewTextures();
    }
}

void Application::updateDisplayReprojectedCorners(std::uint32_t sampleId)
{
    calibrationDisplay_.leftReprojectedCorners.clear();
    calibrationDisplay_.rightReprojectedCorners.clear();
    if (!hasActiveCalibrationSession_ || sampleId == 0) {
        return;
    }
    const std::string activeDirectory = activeCalibrationSession_.directory.generic_string();

    if (hasLastCalibrationResults_ && lastCalibrationSessionDirectory_ == activeDirectory) {
        auto applyCalibrationOverlay = [sampleId](
                                           const IntrinsicCalibrationResult& result,
                                           std::vector<cv::Point2f>& output) {
            const auto found = std::find_if(
                result.perViewErrors.begin(),
                result.perViewErrors.end(),
                [sampleId](const ImageReprojectionError& view) { return view.sampleId == sampleId; });
            if (found != result.perViewErrors.end()) {
                output = found->reprojectedCorners;
            }
        };
        applyCalibrationOverlay(lastCalibrationLeft_, calibrationDisplay_.leftReprojectedCorners);
        applyCalibrationOverlay(lastCalibrationRight_, calibrationDisplay_.rightReprojectedCorners);
    } else if (hasValidationResults_ && !validationSessionDirectory_.empty() &&
        validationSessionDirectory_ == activeDirectory) {
        auto applyValidationOverlay = [sampleId](
                                          const ValidationReport& report,
                                          std::vector<cv::Point2f>& output) {
            const auto found = std::find_if(
                report.views.begin(),
                report.views.end(),
                [sampleId](const ValidationViewError& view) { return view.sampleId == sampleId; });
            if (found != report.views.end()) {
                output = found->reprojectedCorners;
            }
        };
        applyValidationOverlay(validationLeft_, calibrationDisplay_.leftReprojectedCorners);
        applyValidationOverlay(validationRight_, calibrationDisplay_.rightReprojectedCorners);
    }
}

void Application::writeCaptureSessionMetadata()
{
    if (!storageReady_ || !storage_.initialized()) {
        return;
    }
    CaptureSessionMetadata metadata;
    metadata.leftProfileId = panel_.selectedLeftProfileId();
    metadata.rightProfileId = panel_.selectedRightProfileId();
    metadata.leftCamera = cameraIdentityFromDevice(panel_.leftDevice());
    metadata.rightCamera = cameraIdentityFromDevice(panel_.rightDevice());
    if (!metadata.leftCamera.hasHardwareId()) {
        if (const CameraProfile* profile = findProfileById(metadata.leftProfileId)) {
            metadata.leftCamera = profile->hardware;
        }
    }
    if (!metadata.rightCamera.hasHardwareId()) {
        if (const CameraProfile* profile = findProfileById(metadata.rightProfileId)) {
            metadata.rightCamera = profile->hardware;
        }
    }
    metadata.leftCapture = currentCaptureConfiguration(true);
    metadata.rightCapture = currentCaptureConfiguration(false);
    metadata.pattern = panel_.patternConfig();
    metadata.rig = panel_.rigConfiguration();
    metadata.stereoCalibrationStatus = "not_calibrated";

    std::string error;
    if (!storage_.writeSessionMetadata(metadata, error)) {
        panel_.log(LogLevel::Warning, "Could not write acquisition session metadata: " + error);
    }
}

bool Application::createWorkflowSession(CalibrationSessionInfo& created, std::string& error)
{
    const PatternConfig pattern = panel_.patternConfig();
    if (!pattern.valid()) {
        error = "Invalid calibration pattern configuration.";
        return false;
    }

    CalibrationSessionOptions options;
    switch (panel_.workflowMode()) {
    case CalibrationWorkflowMode::QuickRecalibration:
        options.kind = CalibrationSessionKind::QuickStereoRecalibration;
        break;
    case CalibrationWorkflowMode::ValidationOnly:
        options.kind = CalibrationSessionKind::Validation;
        break;
    case CalibrationWorkflowMode::FullCalibration:
    default:
        options.kind = CalibrationSessionKind::FullIntrinsic;
        break;
    }

    if (options.kind != CalibrationSessionKind::FullIntrinsic) {
        if (!selectedProfilesCompatible(error)) {
            return false;
        }
        options.leftProfileId = panel_.selectedLeftProfileId();
        options.rightProfileId = panel_.selectedRightProfileId();
    }

    options.leftCamera = cameraIdentityFromDevice(panel_.leftDevice());
    options.rightCamera = cameraIdentityFromDevice(panel_.rightDevice());
    options.leftCapture = currentCaptureConfiguration(true);
    options.rightCapture = currentCaptureConfiguration(false);

    auto applyProfileDefaults = [&](bool left, const std::string& profileId) {
        const CameraProfile* profile = findProfileById(profileId);
        if (profile == nullptr) {
            return;
        }
        CameraIdentity& identity = left ? options.leftCamera : options.rightCamera;
        if (!identity.hasHardwareId()) {
            identity = profile->hardware;
        }
        if (!capture_.isRunning()) {
            CaptureConfiguration capture = profile->capture;
            if (capture.width <= 0 || capture.height <= 0) {
                capture.width = profile->imageWidth;
                capture.height = profile->imageHeight;
            }
            if (capture.backend.empty()) {
                capture.backend = profile->hardware.backend;
            }
            if (left) {
                options.leftCapture = capture;
            } else {
                options.rightCapture = capture;
            }
        }
    };
    applyProfileDefaults(true, options.leftProfileId);
    applyProfileDefaults(false, options.rightProfileId);
    options.rig = panel_.rigConfiguration();

    if (!calibrationStorage_.createSession(pattern, options, created, error)) {
        return false;
    }

    if (calibrationSource_ == CalibrationSourceKind::SessionSample) {
        calibrationSource_ = CalibrationSourceKind::Live;
        ++calibrationGeneration_;
        calibrationCapturedAt_ = {};
        inspectedCalibrationSampleId_ = 0;
        offlineDetectionNeeded_ = false;
        calibrationDisplay_.hasImage = false;
        calibrationDisplay_.leftImage.release();
        calibrationDisplay_.rightImage.release();
        calibrationDisplay_.detection = StereoDetection{};
        calibrationDisplay_.leftReprojectedCorners.clear();
        calibrationDisplay_.rightReprojectedCorners.clear();
        calibrationPreviewUndistorted_ = false;
        previewTexturesLeftProfileId_.clear();
        previewTexturesRightProfileId_.clear();
        calibrationLeftTexture_.release();
        calibrationRightTexture_.release();
    }

    hasActiveCalibrationSession_ = true;
    activeCalibrationSession_ = created;
    activeCalibrationSamples_.clear();
    panel_.setCalibrationSamples(activeCalibrationSamples_);
    resetLatestCalibrationResults();
    refreshCalibrationSessions();
    return true;
}

void Application::runIntrinsicCalibration()
{
    if (!hasActiveCalibrationSession_) {
        setCalibrationNotice(LogLevel::Warning, "Open or create a Full Calibration dataset first.");
        return;
    }
    if (activeCalibrationSession_.kind != CalibrationSessionKind::FullIntrinsic) {
        const std::string message =
            "Quick Recalibration and Validation datasets preserve selected intrinsic profiles. "
            "Intrinsic solving requires a Full Calibration dataset.";
        setCalibrationNotice(LogLevel::Error, message);
        panel_.log(LogLevel::Warning, message);
        return;
    }
    if (activeCalibrationSamples_.empty()) {
        setCalibrationNotice(LogLevel::Warning, "The active dataset has no samples to calibrate.");
        return;
    }

    lastCalibrationLeft_ = IntrinsicCalibration::calibrateIntrinsics(
        activeCalibrationSamples_, true, activeCalibrationSession_.pattern);
    lastCalibrationRight_ = IntrinsicCalibration::calibrateIntrinsics(
        activeCalibrationSamples_, false, activeCalibrationSession_.pattern);
    hasLastCalibrationResults_ = true;
    lastCalibrationSessionDirectory_ = activeCalibrationSession_.directory.generic_string();

    calibrationCoverageLeft_.clear();
    calibrationCoverageRight_.clear();
    auto fillCoverage = [&](bool left,
                            const IntrinsicCalibrationResult& result,
                            std::vector<cv::Point2f>& output) {
        output.clear();
        if (!result.success || result.imageWidth <= 0 || result.imageHeight <= 0) {
            return;
        }
        for (const CalibrationSample& sample : activeCalibrationSamples_) {
            if (!sample.valid || sample.excluded) {
                continue;
            }
            const std::vector<cv::Point2f>& corners = left ? sample.leftCorners : sample.rightCorners;
            for (const cv::Point2f& corner : corners) {
                output.emplace_back(
                    corner.x / static_cast<float>(result.imageWidth),
                    corner.y / static_cast<float>(result.imageHeight));
            }
        }
    };
    fillCoverage(true, lastCalibrationLeft_, calibrationCoverageLeft_);
    fillCoverage(false, lastCalibrationRight_, calibrationCoverageRight_);

    hasValidationResults_ = false;
    validationLeft_ = ValidationReport{};
    validationRight_ = ValidationReport{};
    validationSessionDirectory_.clear();
    updateDisplayReprojectedCorners(
        calibrationSource_ == CalibrationSourceKind::SessionSample ? inspectedCalibrationSampleId_ : 0);

    const bool leftOk = lastCalibrationLeft_.success;
    const bool rightOk = lastCalibrationRight_.success;
    if (leftOk && rightOk) {
        CalibrationSessionInfo updated = activeCalibrationSession_;
        updated.status = CalibrationSessionStatus::IntrinsicsCalibrated;
        updateSampleCounts(updated);
        std::string updateError;
        if (!calibrationStorage_.updateSessionInfo(updated, updateError)) {
            panel_.log(
                LogLevel::Warning,
                "Intrinsic calibration completed but session status could not be updated: " + updateError);
        } else {
            activeCalibrationSession_ = updated;
            refreshCalibrationSessions();
        }

        std::ostringstream message;
        message << std::fixed << std::setprecision(4)
                << "Intrinsic calibration completed. Left RMS " << lastCalibrationLeft_.rms
                << " px, right RMS " << lastCalibrationRight_.rms
                << " px. Review Results; profiles are not saved automatically.";
        panel_.log(LogLevel::Success, message.str());
        setCalibrationNotice(LogLevel::Success, message.str());
    } else {
        std::ostringstream message;
        message << "Intrinsic calibration failed.";
        if (!leftOk) {
            message << " Left: " << lastCalibrationLeft_.error;
        }
        if (!rightOk) {
            message << " Right: " << lastCalibrationRight_.error;
        }
        panel_.log(LogLevel::Error, message.str());
        setCalibrationNotice(LogLevel::Error, message.str());
    }
}

void Application::runValidation()
{
    std::string compatibilityReason;
    if (!selectedProfilesCompatible(compatibilityReason)) {
        setCalibrationNotice(LogLevel::Error, compatibilityReason);
        panel_.log(LogLevel::Warning, compatibilityReason);
        return;
    }
    const CameraProfile* leftProfile = findProfileById(panel_.selectedLeftProfileId());
    const CameraProfile* rightProfile = findProfileById(panel_.selectedRightProfileId());
    if (leftProfile == nullptr || rightProfile == nullptr) {
        setCalibrationNotice(LogLevel::Error, "Selected camera profiles were not found.");
        return;
    }

    std::vector<CalibrationSample> validationSamples;
    std::string sourceLabel;
    std::string sessionDirectory;
    bool usingSession = false;

    if (hasActiveCalibrationSession_ &&
        activeCalibrationSession_.kind == CalibrationSessionKind::Validation) {
        usingSession = true;
        validationSamples = activeCalibrationSamples_;
        sourceLabel = "Validation dataset " + activeCalibrationSession_.name;
        sessionDirectory = activeCalibrationSession_.directory.generic_string();
        if (activeCalibrationSamples_.empty()) {
            setCalibrationNotice(
                LogLevel::Warning,
                "The active Validation dataset has no samples. Acquire or load independent pairs first.");
            return;
        }
        if (leftProfile->pattern != activeCalibrationSession_.pattern ||
            rightProfile->pattern != activeCalibrationSession_.pattern) {
            const std::string message =
                "Selected profile pattern configuration does not match the active Validation dataset.";
            setCalibrationNotice(LogLevel::Error, message);
            panel_.log(LogLevel::Warning, message);
            return;
        }
        if (sameFilesystemPath(leftProfile->sourceSessionDirectory, sessionDirectory) ||
            sameFilesystemPath(rightProfile->sourceSessionDirectory, sessionDirectory)) {
            const std::string message =
                "Validation samples must be independent from the profile's calibration source dataset. "
                "Create a separate Validation dataset.";
            setCalibrationNotice(LogLevel::Error, message);
            panel_.log(LogLevel::Warning, message);
            return;
        }
    } else if (calibrationSource_ != CalibrationSourceKind::SessionSample &&
        calibrationDisplay_.hasImage &&
        calibrationDisplay_.detection.left.complete() &&
        calibrationDisplay_.detection.right.complete()) {
        CalibrationSample sample;
        sample.id = 0;
        sample.capturedAtUtc = utcNowText();
        sample.leftWidth = calibrationDisplay_.leftImage.cols;
        sample.leftHeight = calibrationDisplay_.leftImage.rows;
        sample.rightWidth = calibrationDisplay_.rightImage.cols;
        sample.rightHeight = calibrationDisplay_.rightImage.rows;
        sample.leftCorners = calibrationDisplay_.detection.left.corners;
        sample.rightCorners = calibrationDisplay_.detection.right.corners;
        sample.valid = true;
        validationSamples.push_back(sample);
        sourceLabel = "Current image pair";
        if (leftProfile->pattern != calibrationDisplay_.pattern ||
            rightProfile->pattern != calibrationDisplay_.pattern) {
            const std::string message =
                "Selected profile pattern configuration does not match the detected calibration pattern.";
            setCalibrationNotice(LogLevel::Error, message);
            panel_.log(LogLevel::Warning, message);
            return;
        }
    } else {
        const std::string message =
            "No validation source available. Open a Validation dataset with samples, or load/detect an "
            "independent image pair in Validation Only mode.";
        setCalibrationNotice(LogLevel::Warning, message);
        return;
    }

    validationLeft_ = IntrinsicCalibration::validateCamera(
        *leftProfile, validationSamples, true, sourceLabel);
    validationRight_ = IntrinsicCalibration::validateCamera(
        *rightProfile, validationSamples, false, sourceLabel);
    hasValidationResults_ = true;
    validationSessionDirectory_ = sessionDirectory;

    calibrationDisplay_.leftReprojectedCorners.clear();
    calibrationDisplay_.rightReprojectedCorners.clear();
    if (usingSession) {
        updateDisplayReprojectedCorners(inspectedCalibrationSampleId_);
    } else {
        if (validationLeft_.success && !validationLeft_.views.empty()) {
            calibrationDisplay_.leftReprojectedCorners =
                validationLeft_.views.front().reprojectedCorners;
        }
        if (validationRight_.success && !validationRight_.views.empty()) {
            calibrationDisplay_.rightReprojectedCorners =
                validationRight_.views.front().reprojectedCorners;
        }
    }

    if (usingSession && validationLeft_.success && validationRight_.success) {
        CalibrationSessionInfo updated = activeCalibrationSession_;
        updated.status = (validationLeft_.passed && validationRight_.passed)
            ? CalibrationSessionStatus::ValidationPassed
            : CalibrationSessionStatus::ValidationFailed;
        updateSampleCounts(updated);
        std::string updateError;
        if (!calibrationStorage_.updateSessionInfo(updated, updateError)) {
            panel_.log(
                LogLevel::Warning,
                "Validation completed but Validation dataset status could not be updated: " + updateError);
        } else {
            activeCalibrationSession_ = updated;
            refreshCalibrationSessions();
        }
    }

    if (validationLeft_.success && validationRight_.success) {
        std::ostringstream message;
        message << std::fixed << std::setprecision(4) << "Validation completed (intrinsics fixed, not modified). "
                << "Left: " << (validationLeft_.passed ? "PASSED" : "FAILED")
                << " (RMS " << validationLeft_.overallRms << " px, max " << validationLeft_.maxError
                << " px); Right: " << (validationRight_.passed ? "PASSED" : "FAILED")
                << " (RMS " << validationRight_.overallRms << " px, max " << validationRight_.maxError
                << " px). Record status explicitly from Results if desired.";
        const bool bothPassed = validationLeft_.passed && validationRight_.passed;
        panel_.log(bothPassed ? LogLevel::Success : LogLevel::Warning, message.str());
        setCalibrationNotice(bothPassed ? LogLevel::Success : LogLevel::Warning, message.str());
    } else {
        std::ostringstream message;
        message << "Validation could not complete.";
        if (!validationLeft_.success) {
            message << " Left: " << validationLeft_.error;
        }
        if (!validationRight_.success) {
            message << " Right: " << validationRight_.error;
        }
        panel_.log(LogLevel::Error, message.str());
        setCalibrationNotice(LogLevel::Error, message.str());
    }
}

void Application::saveCalibrationProfile(bool left)
{
    const char* sideName = left ? "Left" : "Right";
    if (!hasActiveCalibrationSession_ ||
        activeCalibrationSession_.kind != CalibrationSessionKind::FullIntrinsic ||
        !hasLastCalibrationResults_ ||
        lastCalibrationSessionDirectory_ != activeCalibrationSession_.directory.generic_string()) {
        setCalibrationNotice(
            LogLevel::Warning,
            "Run Full Calibration on the active Full Calibration dataset before saving profiles.");
        return;
    }
    const IntrinsicCalibrationResult& result = left ? lastCalibrationLeft_ : lastCalibrationRight_;
    if (!result.success) {
        setCalibrationNotice(
            LogLevel::Error,
            std::string(sideName) + " intrinsic calibration did not succeed; profile cannot be created.");
        return;
    }
    if (!panel_.profileCreationConfirmed()) {
        const std::string message =
            "Confirm that the profile belongs to the selected physical camera and current setup before saving.";
        setCalibrationNotice(LogLevel::Warning, message);
        return;
    }

    ProfileCreationInput input;
    input.label = trimWhitespace(panel_.profileLabel(left));
    if (input.label.empty()) {
        setCalibrationNotice(
            LogLevel::Warning,
            std::string("Enter a non-empty ") + (left ? "left" : "right") + " profile label.");
        return;
    }
    input.hardware = left ? activeCalibrationSession_.leftCamera : activeCalibrationSession_.rightCamera;
    input.capture = left ? activeCalibrationSession_.leftCapture : activeCalibrationSession_.rightCapture;
    if (input.capture.backend.empty()) {
        input.capture.backend = input.hardware.backend;
    }
    input.opticalConfiguration = trimWhitespace(panel_.profileOpticalConfiguration(left));
    input.focusSetting = trimWhitespace(panel_.profileFocusSetting(left));
    input.sourceSessionName = activeCalibrationSession_.name;
    input.sourceSessionDirectory = activeCalibrationSession_.directory.generic_string();

    CameraProfile profile = IntrinsicCalibration::createProfile(result, input);
    const bool replace = panel_.replaceSelectedProfile(left);
    std::string error;
    bool saved = false;
    if (replace) {
        const std::string selectedId = left
            ? panel_.selectedLeftProfileId()
            : panel_.selectedRightProfileId();
        if (selectedId.empty()) {
            setCalibrationNotice(
                LogLevel::Warning,
                std::string("Select an existing ") + (left ? "left" : "right") +
                    " profile before replacing it.");
            return;
        }
        if (findProfileById(selectedId) == nullptr) {
            setCalibrationNotice(
                LogLevel::Error,
                "Selected profile to replace no longer exists: " + selectedId);
            return;
        }
        profile.id = selectedId;
        saved = profileStorage_.replaceProfile(profile, error);
    } else {
        saved = profileStorage_.saveNewProfile(profile, error);
    }
    if (!saved) {
        const std::string message = std::string("Could not save ") + (left ? "left" : "right") +
            " camera profile: " + error;
        setCalibrationNotice(LogLevel::Error, message);
        panel_.log(LogLevel::Error, message);
        return;
    }

    refreshCameraProfiles();
    if (!replace) {
        panel_.selectProfileForSide(left, profile.id);
    }
    if (calibrationUndistortedPreview_ && calibrationDisplay_.hasImage) {
        refreshCalibrationPreviewTextures();
    }

    std::ostringstream message;
    message << (replace ? "Replaced " : "Saved ") << (left ? "left" : "right")
            << " camera profile " << profile.label << " (" << profile.id << ").";
    if (!input.hardware.hasHardwareId()) {
        message << " No hardware identifier was available; identity relies on the label and explicit confirmation.";
        panel_.log(LogLevel::Warning, message.str());
    } else {
        panel_.log(LogLevel::Success, message.str());
    }
    setCalibrationNotice(LogLevel::Success, message.str());
}

void Application::recordValidationStatus(bool left)
{
    if (!hasValidationResults_) {
        setCalibrationNotice(LogLevel::Warning, "No validation result is available to record.");
        return;
    }
    const ValidationReport& report = left ? validationLeft_ : validationRight_;
    if (!report.success || report.profileId.empty()) {
        setCalibrationNotice(
            LogLevel::Error,
            std::string(left ? "Left" : "Right") + " validation did not complete; profile status unchanged.");
        return;
    }
    const CameraProfile* existing = findProfileById(report.profileId);
    if (existing == nullptr) {
        setCalibrationNotice(
            LogLevel::Error,
            "Validated profile no longer exists: " + report.profileId);
        return;
    }

    CameraProfile updated = *existing;
    // Intrinsic matrices and distortion are intentionally kept untouched.
    updated.validationStatus = report.passed
        ? ProfileValidationStatus::Validated
        : ProfileValidationStatus::Failed;
    updated.validationDateUtc = utcNowText();
    std::ostringstream validationMessage;
    validationMessage << std::fixed << std::setprecision(4)
                      << "Independent validation " << (report.passed ? "passed" : "failed")
                      << ": overall RMS " << report.overallRms << " px, max view " << report.maxError
                      << " px (" << report.sourceLabel << ").";
    updated.validationMessage = validationMessage.str();

    std::string error;
    if (!profileStorage_.replaceProfile(updated, error)) {
        const std::string message = "Could not record validation status: " + error;
        setCalibrationNotice(LogLevel::Error, message);
        panel_.log(LogLevel::Error, message);
        return;
    }

    refreshCameraProfiles();
    if (calibrationUndistortedPreview_ && calibrationDisplay_.hasImage) {
        refreshCalibrationPreviewTextures();
    }
    const std::string message = "Recorded validation status " +
        std::string(profileValidationStatusText(updated.validationStatus)) +
        " in profile " + updated.id + " (intrinsics unchanged).";
    panel_.log(
        report.passed ? LogLevel::Success : LogLevel::Warning,
        message);
    setCalibrationNotice(report.passed ? LogLevel::Success : LogLevel::Warning, message);
}

void Application::invalidateSelectedProfile(bool left)
{
    const std::string profileId = left
        ? panel_.selectedLeftProfileId()
        : panel_.selectedRightProfileId();
    if (profileId.empty()) {
        setCalibrationNotice(
            LogLevel::Warning,
            std::string("Select a ") + (left ? "left" : "right") + " profile to invalidate.");
        return;
    }
    const CameraProfile* existing = findProfileById(profileId);
    if (existing == nullptr) {
        setCalibrationNotice(LogLevel::Error, "Selected profile was not found: " + profileId);
        return;
    }
    if (existing->validationStatus == ProfileValidationStatus::Invalidated) {
        setCalibrationNotice(LogLevel::Info, "Selected profile is already invalidated: " + profileId);
        return;
    }

    CameraProfile updated = *existing;
    updated.validationStatus = ProfileValidationStatus::Invalidated;
    updated.validationDateUtc = utcNowText();
    updated.validationMessage = "Invalidated explicitly by user.";
    std::string error;
    if (!profileStorage_.replaceProfile(updated, error)) {
        const std::string message = "Could not invalidate profile: " + error;
        setCalibrationNotice(LogLevel::Error, message);
        panel_.log(LogLevel::Error, message);
        return;
    }

    refreshCameraProfiles();
    if (calibrationUndistortedPreview_ && calibrationDisplay_.hasImage) {
        refreshCalibrationPreviewTextures();
    }
    const std::string message =
        "Invalidated profile " + profileId + ". Intrinsics remain stored for inspection; "
        "Quick Recalibration and Validation will reject it.";
    panel_.log(LogLevel::Warning, message);
    setCalibrationNotice(LogLevel::Warning, message);
}

void Application::setCalibrationSampleExcluded(std::uint32_t sampleId, bool excluded)
{
    if (!hasActiveCalibrationSession_) {
        setCalibrationNotice(LogLevel::Warning, "No active calibration dataset.");
        return;
    }
    const auto found = std::find_if(
        activeCalibrationSamples_.begin(),
        activeCalibrationSamples_.end(),
        [sampleId](const CalibrationSample& sample) { return sample.id == sampleId; });
    if (found == activeCalibrationSamples_.end() || !found->valid) {
        setCalibrationNotice(LogLevel::Warning, "Only valid calibration samples can be included or excluded.");
        return;
    }

    std::string error;
    if (!calibrationStorage_.setSampleExcluded(
            activeCalibrationSession_.directory, sampleId, excluded, error)) {
        const std::string message = "Could not update sample inclusion: " + error;
        setCalibrationNotice(LogLevel::Error, message);
        panel_.log(LogLevel::Error, message);
        return;
    }

    found->excluded = excluded;
    updateSampleCounts(activeCalibrationSession_);
    panel_.setCalibrationSamples(activeCalibrationSamples_);
    resetLatestCalibrationResults();
    refreshCalibrationSessions();

    const std::string message = (excluded ? "Excluded " : "Included ") +
        std::string("calibration sample ") + CalibrationStorage::formatId(sampleId) +
        ". Inclusion is reversible; run calibration/validation again after changing samples.";
    panel_.log(LogLevel::Info, message);
    setCalibrationNotice(LogLevel::Info, message);
}

bool Application::hasCurrentPendingDetection() const
{
    if (pendingCalibration_.future.valid() &&
        pendingCalibration_.generation == calibrationGeneration_) {
        return true;
    }
    return calibrationSource_ == CalibrationSourceKind::OfflinePair &&
        offlineDetectionNeeded_;
}

void Application::launchCalibrationDetection(
    const cv::Mat& left,
    const cv::Mat& right,
    const PatternConfig& pattern,
    std::uint64_t generation,
    std::chrono::system_clock::time_point capturedAt)
{
    PendingCalibrationDetection pending;
    pending.left = left;
    pending.right = right;
    pending.pattern = pattern;
    pending.generation = generation;
    pending.capturedAt = capturedAt;

    try {
        pending.future = std::async(std::launch::async, [left, right, pattern]() {
            return CalibrationDetector::detectPair(left, right, pattern);
        });
    } catch (const std::exception& exception) {
        const std::string message =
            std::string("Could not start background pattern detection: ") + exception.what();
        panel_.log(LogLevel::Error, message);
        setCalibrationNotice(LogLevel::Error, message);
        return;
    }

    pendingCalibration_ = std::move(pending);
}

void Application::pollCalibrationDetection()
{
    if (!pendingCalibration_.future.valid()) {
        return;
    }
    if (pendingCalibration_.future.wait_for(std::chrono::milliseconds(0)) != std::future_status::ready) {
        return;
    }

    const bool acceptGeneration = pendingCalibration_.generation == calibrationGeneration_;
    PendingCalibrationDetection completed = std::move(pendingCalibration_);
    pendingCalibration_ = PendingCalibrationDetection{};

    StereoDetection result;
    std::string asyncError;
    try {
        result = completed.future.get();
    } catch (const std::exception& exception) {
        asyncError = exception.what();
        result.left.status = DetectionStatus::NotDetected;
        result.right.status = DetectionStatus::NotDetected;
        result.left.error = asyncError;
        result.right.error = asyncError;
    }

    if (!acceptGeneration) {
        return;
    }
    if (calibrationSource_ != CalibrationSourceKind::Live &&
        calibrationSource_ != CalibrationSourceKind::OfflinePair) {
        return;
    }
    if (completed.pattern != panel_.patternConfig()) {
        if (calibrationSource_ == CalibrationSourceKind::OfflinePair) {
            offlineDetectionNeeded_ = calibrationDisplay_.hasImage;
        }
        return;
    }

    if (!asyncError.empty()) {
        panel_.log(LogLevel::Error, "Background pattern detection failed: " + asyncError);
        setCalibrationNotice(LogLevel::Error, "Pattern detection failed: " + asyncError);
    }

    calibrationDisplay_.leftImage = completed.left;
    calibrationDisplay_.rightImage = completed.right;
    calibrationDisplay_.hasImage = true;
    calibrationDisplay_.detection = std::move(result);
    calibrationDisplay_.pattern = completed.pattern;
    calibrationDisplay_.leftReprojectedCorners.clear();
    calibrationDisplay_.rightReprojectedCorners.clear();
    calibrationCapturedAt_ = completed.capturedAt;

    refreshCalibrationPreviewTextures();
    if (!calibrationLeftTexture_.valid() || !calibrationRightTexture_.valid()) {
        panel_.log(LogLevel::Error, "Failed to upload a calibration snapshot to an OpenGL texture.");
        setCalibrationNotice(LogLevel::Error, "Could not upload calibration snapshot to OpenGL.");
    }
}

void Application::maybeStartCalibrationDetection()
{
    if (pendingCalibration_.future.valid()) {
        return;
    }

    const PatternConfig currentPattern = panel_.patternConfig();

    if (calibrationSource_ == CalibrationSourceKind::OfflinePair) {
        if (!offlineDetectionNeeded_ || !calibrationDisplay_.hasImage) {
            return;
        }
        offlineDetectionNeeded_ = false;
        launchCalibrationDetection(
            calibrationDisplay_.leftImage,
            calibrationDisplay_.rightImage,
            currentPattern,
            calibrationGeneration_,
            calibrationCapturedAt_.time_since_epoch().count() == 0
                ? std::chrono::system_clock::now()
                : calibrationCapturedAt_);
        return;
    }

    if (calibrationSource_ == CalibrationSourceKind::Live) {
        if (panel_.activeTab() != AppTab::Calibration) {
            return;
        }
        if (!capture_.isRunning() || !capture_.hasFrames()) {
            return;
        }
        if (capture_.leftFrame().empty() || capture_.rightFrame().empty()) {
            return;
        }

        const cv::Mat leftSnapshot = capture_.leftFrame().clone();
        const cv::Mat rightSnapshot = capture_.rightFrame().clone();
        if (leftSnapshot.empty() || rightSnapshot.empty()) {
            return;
        }

        auto capturedAt = capture_.frameHostTime();
        if (capturedAt.time_since_epoch().count() == 0) {
            capturedAt = std::chrono::system_clock::now();
        }
        launchCalibrationDetection(
            leftSnapshot,
            rightSnapshot,
            currentPattern,
            calibrationGeneration_,
            capturedAt);
    }
}

void Application::invalidateCalibrationDisplayForPattern()
{
    if (calibrationSource_ == CalibrationSourceKind::SessionSample) {
        setCalibrationNotice(
            LogLevel::Info,
            "Pattern settings changed; the inspected stored sample view is unchanged.");
        return;
    }

    ++calibrationGeneration_;
    calibrationDisplay_.detection = StereoDetection{};
    calibrationDisplay_.pattern = PatternConfig{};
    calibrationDisplay_.leftReprojectedCorners.clear();
    calibrationDisplay_.rightReprojectedCorners.clear();
    if (calibrationSource_ == CalibrationSourceKind::OfflinePair) {
        offlineDetectionNeeded_ = calibrationDisplay_.hasImage;
    }
}

void Application::loadOfflineCalibrationPair(
    const std::string& leftPath,
    const std::string& rightPath)
{
    const std::string leftFile = trimWhitespace(leftPath);
    const std::string rightFile = trimWhitespace(rightPath);
    if (leftFile.empty() || rightFile.empty()) {
        const std::string message = "Enter both left and right image paths for offline detection.";
        setCalibrationNotice(LogLevel::Warning, message);
        panel_.log(LogLevel::Warning, message);
        return;
    }

    cv::Mat left;
    cv::Mat right;
    std::string readError;
    try {
        left = cv::imread(leftFile, cv::IMREAD_UNCHANGED);
        if (left.empty()) {
            readError = "Could not read left image: " + leftFile;
        } else {
            right = cv::imread(rightFile, cv::IMREAD_UNCHANGED);
            if (right.empty()) {
                readError = "Could not read right image: " + rightFile;
            }
        }
    } catch (const cv::Exception& exception) {
        readError = std::string("Image loading failed: ") + exception.what();
    }
    if (!readError.empty()) {
        setCalibrationNotice(LogLevel::Error, readError);
        panel_.log(LogLevel::Error, readError);
        return;
    }

    calibrationSource_ = CalibrationSourceKind::OfflinePair;
    ++calibrationGeneration_;
    offlineDetectionNeeded_ = false;
    calibrationDisplay_ = CalibrationDisplayState{};
    calibrationCapturedAt_ = std::chrono::system_clock::now();
    inspectedCalibrationSampleId_ = 0;

    calibrationDisplay_.leftReprojectedCorners.clear();
    calibrationDisplay_.rightReprojectedCorners.clear();
    calibrationDisplay_.hasImage = true;
    calibrationDisplay_.leftImage = left;
    calibrationDisplay_.rightImage = right;
    refreshCalibrationPreviewTextures();
    if (!calibrationLeftTexture_.valid() || !calibrationRightTexture_.valid()) {
        calibrationDisplay_ = CalibrationDisplayState{};
        const std::string message =
            "Could not upload the offline image pair to OpenGL textures (8-bit images are required).";
        setCalibrationNotice(LogLevel::Error, message);
        panel_.log(LogLevel::Error, message);
        return;
    }
    offlineDetectionNeeded_ = true;

    panel_.log(
        LogLevel::Info,
        "Loaded offline calibration pair (" + leftFile + ", " + rightFile + ").");
    setCalibrationNotice(LogLevel::Info, "Loaded offline pair. Detecting checkerboard...");
}

void Application::useLiveCalibrationSource()
{
    calibrationSource_ = CalibrationSourceKind::Live;
    ++calibrationGeneration_;
    offlineDetectionNeeded_ = false;
    calibrationDisplay_ = CalibrationDisplayState{};
    calibrationCapturedAt_ = {};
    inspectedCalibrationSampleId_ = 0;
    calibrationLeftTexture_.release();
    calibrationRightTexture_.release();
    calibrationPreviewUndistorted_ = false;
    previewTexturesLeftProfileId_.clear();
    previewTexturesRightProfileId_.clear();

    setCalibrationNotice(
        LogLevel::Info,
        capture_.isRunning()
            ? "Using live camera preview for calibration."
            : "Using live camera preview. Start the cameras to detect the pattern.");
}

void Application::newCalibrationSession()
{
    CalibrationSessionInfo created;
    std::string error;
    if (!createWorkflowSession(created, error)) {
        setCalibrationNotice(LogLevel::Error, "Could not create calibration dataset: " + error);
        panel_.log(LogLevel::Error, "Could not create calibration dataset: " + error);
        return;
    }

    std::ostringstream message;
    message << "Created calibration dataset " << created.name << " ["
            << CalibrationStorage::sessionKindText(created.kind) << "] ("
            << created.directory.generic_string() << ").";
    if (created.kind == CalibrationSessionKind::QuickStereoRecalibration) {
        message << " Status: pending extrinsic calibration (v0.4); selected intrinsic profiles preserved.";
    }
    panel_.log(LogLevel::Success, message.str());
    setCalibrationNotice(LogLevel::Success, message.str());
}

void Application::openCalibrationSession(const std::string& directory)
{
    const std::string path = trimWhitespace(directory);
    if (path.empty()) {
        setCalibrationNotice(LogLevel::Warning, "Select a calibration session to open.");
        return;
    }

    CalibrationSessionInfo info;
    std::vector<CalibrationSample> samples;
    std::string error;
    if (!calibrationStorage_.openSession(path, info, samples, error)) {
        setCalibrationNotice(LogLevel::Error, "Could not open calibration session: " + error);
        panel_.log(LogLevel::Error, "Could not open calibration session: " + error);
        return;
    }

    const PatternConfig previousPattern = panel_.patternConfig();

    if (calibrationSource_ == CalibrationSourceKind::SessionSample) {
        calibrationSource_ = CalibrationSourceKind::Live;
        ++calibrationGeneration_;
        calibrationDisplay_ = CalibrationDisplayState{};
        calibrationCapturedAt_ = {};
        inspectedCalibrationSampleId_ = 0;
        offlineDetectionNeeded_ = false;
        calibrationLeftTexture_.release();
        calibrationRightTexture_.release();
    }

    hasActiveCalibrationSession_ = true;
    activeCalibrationSession_ = info;
    activeCalibrationSamples_ = samples;
    panel_.setCalibrationSamples(activeCalibrationSamples_);
    panel_.setPatternConfig(info.pattern);

    switch (info.kind) {
    case CalibrationSessionKind::QuickStereoRecalibration:
        panel_.setWorkflowMode(CalibrationWorkflowMode::QuickRecalibration);
        break;
    case CalibrationSessionKind::Validation:
        panel_.setWorkflowMode(CalibrationWorkflowMode::ValidationOnly);
        break;
    case CalibrationSessionKind::FullIntrinsic:
    default:
        panel_.setWorkflowMode(CalibrationWorkflowMode::FullCalibration);
        break;
    }
    if (info.kind != CalibrationSessionKind::FullIntrinsic ||
        !info.leftProfileId.empty() || !info.rightProfileId.empty()) {
        panel_.setSelectedProfiles(info.leftProfileId, info.rightProfileId);
    }
    panel_.setRigConfiguration(info.rig);
    resetLatestCalibrationResults();

    if (previousPattern != info.pattern &&
        calibrationSource_ != CalibrationSourceKind::SessionSample) {
        invalidateCalibrationDisplayForPattern();
    }

    refreshCalibrationSessions();

    std::ostringstream message;
    message << "Opened calibration dataset " << info.name << " ["
            << CalibrationStorage::sessionKindText(info.kind) << "] ("
            << info.sampleCount << " samples, " << info.invalidCount << " invalid, "
            << info.excludedCount << " excluded) - "
            << CalibrationStorage::sessionStatusText(info.status) << '.';
    panel_.log(
        info.invalidCount > 0 ? LogLevel::Warning : LogLevel::Info,
        message.str());
    setCalibrationNotice(
        info.invalidCount > 0 ? LogLevel::Warning : LogLevel::Success,
        message.str());
}

void Application::saveCalibrationPair()
{
    if (calibrationSource_ == CalibrationSourceKind::SessionSample) {
        setCalibrationNotice(LogLevel::Error, "Stored sample inspection views cannot be saved.");
        return;
    }

    const PatternConfig currentPattern = panel_.patternConfig();
    if (!calibrationDisplay_.hasImage ||
        !currentPattern.valid() ||
        calibrationDisplay_.pattern != currentPattern ||
        !calibrationDisplay_.detection.complete()) {
        const std::string message =
            "Cannot save: the complete checkerboard must be detected in both images.";
        setCalibrationNotice(LogLevel::Warning, message);
        return;
    }

    if (hasActiveCalibrationSession_ &&
        activeCalibrationSession_.pattern != calibrationDisplay_.pattern) {
        const std::string message =
            "Pattern configuration differs from the active session. Create a new session before saving.";
        setCalibrationNotice(LogLevel::Error, message);
        panel_.log(LogLevel::Warning, message);
        return;
    }

    if (!hasActiveCalibrationSession_) {
        CalibrationSessionInfo created;
        std::string createError;
        if (!createWorkflowSession(created, createError)) {
            setCalibrationNotice(LogLevel::Error, "Could not create calibration dataset: " + createError);
            panel_.log(LogLevel::Error, "Could not create calibration dataset: " + createError);
            return;
        }
    }

    {
        CalibrationSessionKind expectedKind = CalibrationSessionKind::FullIntrinsic;
        if (panel_.workflowMode() == CalibrationWorkflowMode::QuickRecalibration) {
            expectedKind = CalibrationSessionKind::QuickStereoRecalibration;
        } else if (panel_.workflowMode() == CalibrationWorkflowMode::ValidationOnly) {
            expectedKind = CalibrationSessionKind::Validation;
        }
        if (activeCalibrationSession_.kind != expectedKind) {
            const std::string message =
                "Active dataset kind does not match the selected workflow mode. "
                "Open/create a matching dataset or switch workflow mode before saving.";
            setCalibrationNotice(LogLevel::Warning, message);
            panel_.log(LogLevel::Warning, message);
            return;
        }
    }

    if (hasActiveCalibrationSession_ && calibrationSource_ == CalibrationSourceKind::Live) {
        const CameraIdentity currentLeft = cameraIdentityFromDevice(panel_.leftDevice());
        const CameraIdentity currentRight = cameraIdentityFromDevice(panel_.rightDevice());
        if ((activeCalibrationSession_.leftCamera.hasHardwareId() &&
                currentLeft.hasHardwareId() &&
                activeCalibrationSession_.leftCamera.deviceId != currentLeft.deviceId) ||
            (activeCalibrationSession_.rightCamera.hasHardwareId() &&
                currentRight.hasHardwareId() &&
                activeCalibrationSession_.rightCamera.deviceId != currentRight.deviceId)) {
            const std::string message =
                "The selected live camera hardware identity differs from the active dataset. "
                "Create a new dataset for a different camera configuration.";
            setCalibrationNotice(LogLevel::Error, message);
            panel_.log(LogLevel::Warning, message);
            return;
        }
    }

    if (activeCalibrationSession_.kind != CalibrationSessionKind::FullIntrinsic) {
        bool profilesMatch = true;
        std::string profileError;
        auto checkSide = [&](bool left, const std::string& profileId) {
            if (!profilesMatch) {
                return;
            }
            const char* side = left ? "Left" : "Right";
            if (profileId.empty()) {
                profilesMatch = false;
                profileError = std::string(side) + " profile reference is missing from this dataset.";
                return;
            }
            const CameraProfile* profile = findProfileById(profileId);
            if (profile == nullptr) {
                profilesMatch = false;
                profileError = std::string(side) + " referenced profile was not found: " + profileId;
                return;
            }
            if (!profile->usable()) {
                profilesMatch = false;
                profileError = std::string(side) + " referenced profile is invalid or failed validation: " + profileId;
                return;
            }
            const cv::Mat& image = left ? calibrationDisplay_.leftImage : calibrationDisplay_.rightImage;
            if (image.cols != profile->imageWidth || image.rows != profile->imageHeight) {
                std::ostringstream message;
                message << side << " image resolution " << image.cols << " x " << image.rows
                        << " does not match profile " << profileId << " (" << profile->imageWidth
                        << " x " << profile->imageHeight << ").";
                profilesMatch = false;
                profileError = message.str();
                return;
            }
            if (profile->pattern != activeCalibrationSession_.pattern) {
                profilesMatch = false;
                profileError = std::string(side) +
                    " profile pattern configuration does not match the active dataset pattern.";
            }
        };
        checkSide(true, activeCalibrationSession_.leftProfileId);
        checkSide(false, activeCalibrationSession_.rightProfileId);
        if (!profilesMatch) {
            setCalibrationNotice(LogLevel::Error, profileError);
            panel_.log(LogLevel::Warning, profileError);
            return;
        }
    }

    CalibrationSaveInput input;
    input.left = calibrationDisplay_.leftImage;
    input.right = calibrationDisplay_.rightImage;
    input.leftCorners = calibrationDisplay_.detection.left.corners;
    input.rightCorners = calibrationDisplay_.detection.right.corners;
    input.pattern = calibrationDisplay_.pattern;
    input.capturedAt = calibrationCapturedAt_.time_since_epoch().count() == 0
        ? std::chrono::system_clock::now()
        : calibrationCapturedAt_;

    CalibrationSample saved;
    std::string error;
    if (!calibrationStorage_.saveSample(activeCalibrationSession_.directory, input, saved, error)) {
        setCalibrationNotice(LogLevel::Error, "Could not save calibration sample: " + error);
        panel_.log(LogLevel::Error, "Could not save calibration sample: " + error);
        return;
    }

    activeCalibrationSamples_.push_back(saved);
    updateSampleCounts(activeCalibrationSession_);
    panel_.setCalibrationSamples(activeCalibrationSamples_);
    resetLatestCalibrationResults();
    refreshCalibrationSessions();

    const std::string sampleId = CalibrationStorage::formatId(saved.id);
    std::ostringstream message;
    message << "Saved calibration sample " << sampleId << " in session "
            << activeCalibrationSession_.name << " (" << saved.leftPath << ", "
            << saved.rightPath << ").";
    panel_.log(LogLevel::Success, message.str());
    setCalibrationNotice(LogLevel::Success, message.str());
}

void Application::deleteCalibrationSample(std::uint32_t sampleId)
{
    if (!hasActiveCalibrationSession_) {
        setCalibrationNotice(LogLevel::Warning, "No active calibration session.");
        return;
    }

    const auto found = std::find_if(
        activeCalibrationSamples_.begin(),
        activeCalibrationSamples_.end(),
        [sampleId](const CalibrationSample& sample) { return sample.id == sampleId; });
    if (found == activeCalibrationSamples_.end()) {
        setCalibrationNotice(LogLevel::Warning, "Calibration sample was not found.");
        return;
    }
    if (found->valid) {
        const std::string message = "Only invalid calibration samples can be deleted.";
        setCalibrationNotice(LogLevel::Warning, message);
        panel_.log(LogLevel::Warning, message);
        return;
    }

    std::string error;
    if (!calibrationStorage_.deleteSample(activeCalibrationSession_.directory, sampleId, error)) {
        setCalibrationNotice(LogLevel::Error, "Could not delete calibration sample: " + error);
        panel_.log(LogLevel::Error, "Could not delete calibration sample: " + error);
        return;
    }

    activeCalibrationSamples_.erase(
        std::remove_if(
            activeCalibrationSamples_.begin(),
            activeCalibrationSamples_.end(),
            [sampleId](const CalibrationSample& sample) { return sample.id == sampleId; }),
        activeCalibrationSamples_.end());
    updateSampleCounts(activeCalibrationSession_);
    panel_.setCalibrationSamples(activeCalibrationSamples_);
    resetLatestCalibrationResults();

    if (calibrationSource_ == CalibrationSourceKind::SessionSample &&
        inspectedCalibrationSampleId_ == sampleId) {
        calibrationSource_ = CalibrationSourceKind::Live;
        ++calibrationGeneration_;
        calibrationDisplay_ = CalibrationDisplayState{};
        calibrationCapturedAt_ = {};
        inspectedCalibrationSampleId_ = 0;
        offlineDetectionNeeded_ = false;
        calibrationLeftTexture_.release();
        calibrationRightTexture_.release();
        calibrationPreviewUndistorted_ = false;
        previewTexturesLeftProfileId_.clear();
        previewTexturesRightProfileId_.clear();
    }

    refreshCalibrationSessions();

    const std::string sampleIdText = CalibrationStorage::formatId(sampleId);
    const std::string message = "Deleted invalid calibration sample " + sampleIdText + ".";
    panel_.log(LogLevel::Success, message);
    setCalibrationNotice(LogLevel::Success, message);
}

void Application::inspectCalibrationSample(std::uint32_t sampleId)
{
    if (!hasActiveCalibrationSession_) {
        setCalibrationNotice(LogLevel::Warning, "No active calibration session.");
        return;
    }

    const auto found = std::find_if(
        activeCalibrationSamples_.begin(),
        activeCalibrationSamples_.end(),
        [sampleId](const CalibrationSample& sample) { return sample.id == sampleId; });
    if (found == activeCalibrationSamples_.end()) {
        setCalibrationNotice(LogLevel::Warning, "Calibration sample was not found.");
        return;
    }
    const CalibrationSample sample = *found;

    std::filesystem::path leftFile;
    std::filesystem::path rightFile;
    if (!safeRelativePath(activeCalibrationSession_.directory, sample.leftPath, leftFile) ||
        !safeRelativePath(activeCalibrationSession_.directory, sample.rightPath, rightFile)) {
        const std::string message =
            "Cannot inspect calibration sample " + CalibrationStorage::formatId(sampleId) +
            ": invalid image paths.";
        setCalibrationNotice(LogLevel::Error, message);
        panel_.log(LogLevel::Error, message);
        return;
    }

    cv::Mat left;
    cv::Mat right;
    std::string readError;
    try {
        left = cv::imread(leftFile.string(), cv::IMREAD_UNCHANGED);
        if (left.empty()) {
            readError = "Left image is missing or unreadable: " + leftFile.generic_string();
        } else {
            right = cv::imread(rightFile.string(), cv::IMREAD_UNCHANGED);
            if (right.empty()) {
                readError = "Right image is missing or unreadable: " + rightFile.generic_string();
            }
        }
    } catch (const cv::Exception& exception) {
        readError = std::string("Could not read sample images: ") + exception.what();
    }
    if (!readError.empty()) {
        const std::string message =
            "Cannot inspect calibration sample " + CalibrationStorage::formatId(sampleId) +
            ": " + readError;
        setCalibrationNotice(LogLevel::Error, message);
        panel_.log(LogLevel::Error, message);
        return;
    }

    calibrationSource_ = CalibrationSourceKind::SessionSample;
    ++calibrationGeneration_;
    offlineDetectionNeeded_ = false;
    inspectedCalibrationSampleId_ = sampleId;
    calibrationCapturedAt_ = {};
    calibrationDisplay_ = CalibrationDisplayState{};

    calibrationDisplay_.hasImage = true;
    calibrationDisplay_.leftImage = left;
    calibrationDisplay_.rightImage = right;
    calibrationDisplay_.pattern = activeCalibrationSession_.pattern;
    refreshCalibrationPreviewTextures();
    if (!calibrationLeftTexture_.valid() || !calibrationRightTexture_.valid()) {
        calibrationDisplay_ = CalibrationDisplayState{};
        const std::string message =
            "Could not upload stored sample images to OpenGL textures.";
        setCalibrationNotice(LogLevel::Error, message);
        panel_.log(LogLevel::Error, message);
        return;
    }

    const int expected = activeCalibrationSession_.pattern.cornerCount();
    const DetectionStatus status =
        sample.valid ? DetectionStatus::Detected : DetectionStatus::NotDetected;

    calibrationDisplay_.detection.left.status = status;
    calibrationDisplay_.detection.left.expectedCorners = expected;
    calibrationDisplay_.detection.left.corners = sample.leftCorners;
    calibrationDisplay_.detection.left.error = sample.valid ? "" : sample.validationError;

    calibrationDisplay_.detection.right.status = status;
    calibrationDisplay_.detection.right.expectedCorners = expected;
    calibrationDisplay_.detection.right.corners = sample.rightCorners;
    calibrationDisplay_.detection.right.error = sample.valid ? "" : sample.validationError;

    updateDisplayReprojectedCorners(sampleId);

    const std::string sampleIdText = CalibrationStorage::formatId(sampleId);
    if (sample.valid) {
        setCalibrationNotice(
            LogLevel::Info,
            "Inspecting stored calibration sample " + sampleIdText + ".");
    } else {
        setCalibrationNotice(
            LogLevel::Warning,
            "Inspecting invalid sample " + sampleIdText + ": " + sample.validationError);
    }
}

void Application::renderFrame()
{
    ImGui::Render();

    int framebufferWidth = 0;
    int framebufferHeight = 0;
    glfwGetFramebufferSize(window_, &framebufferWidth, &framebufferHeight);

    glViewport(0, 0, framebufferWidth, framebufferHeight);
    glClearColor(0.055f, 0.060f, 0.067f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    glfwSwapBuffers(window_);
}

void Application::glfwErrorCallback(int error, const char* description)
{
    std::fprintf(stderr, "[GLFW] Error %d: %s\n", error, description != nullptr ? description : "unknown");
}

std::string Application::glString(unsigned int name) const
{
    const GLubyte* value = glGetString(static_cast<GLenum>(name));
    if (value == nullptr) {
        return "unknown";
    }
    return std::string(reinterpret_cast<const char*>(value));
}
