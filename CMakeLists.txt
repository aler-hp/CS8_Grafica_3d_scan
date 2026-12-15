cmake_minimum_required(VERSION 3.21)

project(StereoScanner VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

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

# Shared warning and platform settings for every target of the project.
function(scanner_configure_target target)
    target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
    target_compile_definitions(${target} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    if(MSVC)
        # C4864 is emitted by OpenCV 4.14 headers with recent MSVC toolsets.
        target_compile_options(${target} PRIVATE
            /W4 /permissive- /utf-8 /Zc:__cplusplus /wd4864)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endfunction()

# Platform-independent core: pattern detection, calibration math and storage.
# It has no UI or camera dependency, so the tests link exactly the same code
# as the application instead of recompiling it.
add_library(scanner_core STATIC
    src/CalibrationDetector.cpp
    src/CalibrationStorage.cpp
    src/CameraProfiles.cpp
    src/IntrinsicCalibration.cpp
    src/CaptureStorage.cpp
    src/StorageUtils.cpp
)
scanner_configure_target(scanner_core)
target_include_directories(scanner_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(scanner_core PUBLIC
    opencv_core
    opencv_imgproc
    opencv_imgcodecs
    opencv_calib3d
)

add_executable(StereoScanner
    src/main.cpp
    src/Application.cpp
    src/StereoCapture.cpp
    src/Texture2D.cpp
    src/CapturePanel.cpp
)
scanner_configure_target(StereoScanner)
target_compile_definitions(StereoScanner PRIVATE GLFW_INCLUDE_NONE)

target_link_libraries(StereoScanner PRIVATE
    scanner_core
    imgui::imgui
    glfw
    ${GLAD_TARGET}
    opencv_videoio
)

if(WIN32)
    # DirectShow device enumeration (friendly names and unique device paths).
    target_link_libraries(StereoScanner PRIVATE strmiids ole32 oleaut32)
endif()

set_target_properties(StereoScanner PROPERTIES
    VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
)

add_executable(CalibrationTests tests/calibration_tests.cpp)
scanner_configure_target(CalibrationTests)
target_link_libraries(CalibrationTests PRIVATE scanner_core)

enable_testing()
add_test(NAME CalibrationTests COMMAND CalibrationTests)
