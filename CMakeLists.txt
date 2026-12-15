cmake_minimum_required(VERSION 3.21)

project(StereoScanner VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(OpenCV REQUIRED)
find_package(glfw3 CONFIG REQUIRED)
find_package(glad CONFIG REQUIRED)
find_package(imgui CONFIG REQUIRED)

if(TARGET glad::glad)
    set(GLAD_TARGET glad::glad)
elseif(TARGET glad)
    set(GLAD_TARGET glad)
else()
    message(FATAL_ERROR "The GLAD CMake package did not provide a usable target.")
endif()

add_executable(StereoScanner
    src/main.cpp
    src/Application.cpp
    src/StereoCapture.cpp
    src/Texture2D.cpp
    src/CaptureStorage.cpp
    src/CapturePanel.cpp
    src/CalibrationDetector.cpp
    src/CalibrationStorage.cpp
    src/CameraProfiles.cpp
    src/IntrinsicCalibration.cpp
)

target_include_directories(StereoScanner PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")

target_compile_definitions(StereoScanner PRIVATE
    GLFW_INCLUDE_NONE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
)

if(MSVC)
    # C4864 is emitted by OpenCV 4.14 headers with recent MSVC toolsets.
    target_compile_options(StereoScanner PRIVATE
        /W4 /permissive- /utf-8 /Zc:__cplusplus /wd4864)
endif()

target_link_libraries(StereoScanner PRIVATE
    imgui::imgui
    glfw
    ${GLAD_TARGET}
    opencv_core
    opencv_imgproc
    opencv_imgcodecs
    opencv_videoio
    opencv_calib3d
)

if(WIN32)
    # DirectShow device enumeration (friendly names and unique device paths).
    target_link_libraries(StereoScanner PRIVATE strmiids ole32 oleaut32)
endif()

set_target_properties(StereoScanner PROPERTIES
    VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
)

add_executable(CalibrationTests
    tests/calibration_tests.cpp
    src/CalibrationDetector.cpp
    src/CalibrationStorage.cpp
    src/CameraProfiles.cpp
    src/IntrinsicCalibration.cpp
    src/CaptureStorage.cpp
)

target_include_directories(CalibrationTests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")

target_compile_definitions(CalibrationTests PRIVATE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
)

if(MSVC)
    target_compile_options(CalibrationTests PRIVATE
        /W4 /permissive- /utf-8 /Zc:__cplusplus /wd4864)
endif()

target_link_libraries(CalibrationTests PRIVATE
    opencv_core
    opencv_imgproc
    opencv_imgcodecs
    opencv_calib3d
)

enable_testing()
add_test(NAME CalibrationTests COMMAND CalibrationTests)
