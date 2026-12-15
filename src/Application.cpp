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

} // namespace

Application::Application(std::filesystem::path captureRoot)
    : captureRoot_(std::move(captureRoot))
    , storage_(captureRoot_)
    , calibrationStorage_(captureRoot_ / "calibration")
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

    glfwSetErrorCallback(&Application::glfwErrorCallback);
    if (!glfwInit()) {
        return failInitialization("Failed to initialize GLFW.");
    }
    glfwInitialized_ = true;

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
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

    // Enumerate DirectShow devices before showing the window so the camera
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

    auto makeCalibrationView = [&](const DetectionResult& detection, const Texture2D& texture, const cv::Mat& image) {
        PanelCameraView view;
        view.hasFrame = calibrationDisplay_.hasImage && !image.empty() && texture.valid();
        view.textureId = texture.id();
        view.textureWidth = texture.width();
        view.textureHeight = texture.height();
        view.frameWidth = image.cols;
        view.frameHeight = image.rows;
        view.showDetection = true;
        view.patternDetected = detection.complete();
        view.detectedCorners = static_cast<int>(detection.corners.size());
        view.expectedCorners = expectedCorners;
        const PatternConfig displayPattern = calibrationDisplay_.pattern.valid()
            ? calibrationDisplay_.pattern
            : expectedPattern;
        view.patternColumns = displayPattern.valid() ? displayPattern.columns : 0;
        view.patternRows = displayPattern.valid() ? displayPattern.rows : 0;
        view.corners = detection.corners;
        return view;
    };

    context.calibrationLeft =
        makeCalibrationView(calibrationDisplay_.detection.left, calibrationLeftTexture_, calibrationDisplay_.leftImage);
    context.calibrationRight =
        makeCalibrationView(calibrationDisplay_.detection.right, calibrationRightTexture_, calibrationDisplay_.rightImage);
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
    }

    context.calibrationCanSave = saveBlockReason.empty();
    context.calibrationSaveBlockReason = saveBlockReason;

    context.hasActiveCalibrationSession = hasActiveCalibrationSession_;
    if (hasActiveCalibrationSession_) {
        context.activeCalibrationSessionName = activeCalibrationSession_.name;
        context.activeCalibrationSessionDirectory =
            activeCalibrationSession_.directory.generic_string();
        context.activeCalibrationPattern = activeCalibrationSession_.pattern;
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
    if (actions.inspectCalibrationSample) {
        inspectCalibrationSample(actions.calibrationSampleToInspect);
    }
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

    if (calibrationSource_ == CalibrationSourceKind::Live) {
        ++calibrationGeneration_;
        offlineDetectionNeeded_ = false;
        calibrationDisplay_ = CalibrationDisplayState{};
        calibrationCapturedAt_ = {};
        calibrationLeftTexture_.release();
        calibrationRightTexture_.release();
    }

    panel_.log(LogLevel::Success, "Capture started.");
}

void Application::stopCapture()
{
    const bool wasRunning = capture_.isRunning();
    const bool hadTextures = leftTexture_.valid() || rightTexture_.valid();

    capture_.stop();
    leftTexture_.release();
    rightTexture_.release();

    if (calibrationSource_ == CalibrationSourceKind::Live) {
        ++calibrationGeneration_;
        offlineDetectionNeeded_ = false;
        calibrationDisplay_ = CalibrationDisplayState{};
        calibrationCapturedAt_ = {};
        calibrationLeftTexture_.release();
        calibrationRightTexture_.release();
    }

    consecutiveFailures_ = 0;
    lastSuccessfulFrameTime_ = 0.0;

    if (wasRunning || hadTextures) {
        panel_.log(LogLevel::Info, "Capture stopped.");
    }
}

void Application::scanCameras()
{
    panel_.log(LogLevel::Info, "Scanning DirectShow cameras and checking availability...");
    std::vector<DeviceInfo> devices = StereoCapture::enumerateDevices();
    panel_.setDetectedDevices(devices);

    if (devices.empty()) {
        panel_.log(
            LogLevel::Warning,
            "No DirectShow cameras responded. Check connections, drivers and camera privacy settings.");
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

    if (calibrationSource_ == CalibrationSourceKind::Live) {
        if (!calibrationLeftTexture_.upload(completed.left) ||
            !calibrationRightTexture_.upload(completed.right)) {
            panel_.log(LogLevel::Error, "Failed to upload a calibration snapshot to an OpenGL texture.");
            setCalibrationNotice(LogLevel::Error, "Could not upload calibration snapshot to OpenGL.");
            calibrationLeftTexture_.release();
            calibrationRightTexture_.release();
            calibrationDisplay_ = CalibrationDisplayState{};
            return;
        }
        calibrationDisplay_.leftImage = completed.left;
        calibrationDisplay_.rightImage = completed.right;
        calibrationDisplay_.hasImage = true;
        calibrationDisplay_.detection = std::move(result);
        calibrationDisplay_.pattern = completed.pattern;
        calibrationCapturedAt_ = completed.capturedAt;
    } else {
        calibrationDisplay_.leftImage = completed.left;
        calibrationDisplay_.rightImage = completed.right;
        calibrationDisplay_.hasImage = true;
        calibrationDisplay_.detection = std::move(result);
        calibrationDisplay_.pattern = completed.pattern;
        calibrationCapturedAt_ = completed.capturedAt;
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

    if (!calibrationLeftTexture_.upload(left) || !calibrationRightTexture_.upload(right)) {
        calibrationLeftTexture_.release();
        calibrationRightTexture_.release();
        const std::string message =
            "Could not upload the offline image pair to OpenGL textures (8-bit images are required).";
        setCalibrationNotice(LogLevel::Error, message);
        panel_.log(LogLevel::Error, message);
        return;
    }

    calibrationDisplay_.hasImage = true;
    calibrationDisplay_.leftImage = left;
    calibrationDisplay_.rightImage = right;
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

    setCalibrationNotice(
        LogLevel::Info,
        capture_.isRunning()
            ? "Using live camera preview for calibration."
            : "Using live camera preview. Start the cameras to detect the pattern.");
}

void Application::newCalibrationSession()
{
    const PatternConfig pattern = panel_.patternConfig();
    if (!pattern.valid()) {
        const std::string message = "Cannot create a calibration session with an invalid pattern configuration.";
        setCalibrationNotice(LogLevel::Error, message);
        panel_.log(LogLevel::Error, message);
        return;
    }

    CalibrationSessionInfo created;
    std::string error;
    if (!calibrationStorage_.createSession(pattern, created, error)) {
        setCalibrationNotice(LogLevel::Error, "Could not create calibration session: " + error);
        panel_.log(LogLevel::Error, "Could not create calibration session: " + error);
        return;
    }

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
    activeCalibrationSession_ = created;
    activeCalibrationSamples_.clear();
    panel_.setCalibrationSamples(activeCalibrationSamples_);
    refreshCalibrationSessions();

    panel_.log(
        LogLevel::Success,
        "Created calibration session " + created.name + " (" + created.directory.generic_string() + ").");
    setCalibrationNotice(LogLevel::Success, "Created calibration session " + created.name + ".");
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

    if (previousPattern != info.pattern &&
        calibrationSource_ != CalibrationSourceKind::SessionSample) {
        invalidateCalibrationDisplayForPattern();
    }

    refreshCalibrationSessions();

    std::ostringstream message;
    message << "Opened calibration session " << info.name << " ("
            << info.sampleCount << " samples, " << info.invalidCount << " invalid).";
    panel_.log(LogLevel::Info, message.str());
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
        std::string error;
        if (!calibrationStorage_.createSession(calibrationDisplay_.pattern, created, error)) {
            setCalibrationNotice(LogLevel::Error, "Could not create calibration session: " + error);
            panel_.log(LogLevel::Error, "Could not create calibration session: " + error);
            return;
        }
        hasActiveCalibrationSession_ = true;
        activeCalibrationSession_ = created;
        activeCalibrationSamples_.clear();
        panel_.setCalibrationSamples(activeCalibrationSamples_);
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
    activeCalibrationSession_.sampleCount = activeCalibrationSamples_.size();
    activeCalibrationSession_.invalidCount = 0;
    for (const CalibrationSample& sample : activeCalibrationSamples_) {
        if (!sample.valid) {
            ++activeCalibrationSession_.invalidCount;
        }
    }
    panel_.setCalibrationSamples(activeCalibrationSamples_);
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
    activeCalibrationSession_.sampleCount = activeCalibrationSamples_.size();
    activeCalibrationSession_.invalidCount = 0;
    for (const CalibrationSample& sample : activeCalibrationSamples_) {
        if (!sample.valid) {
            ++activeCalibrationSession_.invalidCount;
        }
    }
    panel_.setCalibrationSamples(activeCalibrationSamples_);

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

    if (!calibrationLeftTexture_.upload(left) || !calibrationRightTexture_.upload(right)) {
        calibrationLeftTexture_.release();
        calibrationRightTexture_.release();
        const std::string message =
            "Could not upload stored sample images to OpenGL textures.";
        setCalibrationNotice(LogLevel::Error, message);
        panel_.log(LogLevel::Error, message);
        return;
    }

    calibrationDisplay_.hasImage = true;
    calibrationDisplay_.leftImage = left;
    calibrationDisplay_.rightImage = right;
    calibrationDisplay_.pattern = activeCalibrationSession_.pattern;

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
