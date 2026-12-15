#include "Application.hpp"

#include <cstdio>
#include <exception>
#include <filesystem>
#include <string>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace {

void printUsage(const char* executable)
{
    std::printf(
        "Usage: %s [--data-dir <path>]\n"
        "\n"
        "  --data-dir <path>  Capture output directory (default: data/captures).\n"
        "  -h, --help         Show this help.\n",
        executable);
}

void showFatalError(const std::string& message)
{
#ifdef _WIN32
    MessageBoxA(
        nullptr,
        message.c_str(),
        "Stereo Scanner",
        MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
#else
    std::fprintf(stderr, "%s\n", message.c_str());
#endif
}

void hideOwnedConsole()
{
#ifdef _WIN32
    const HWND console = GetConsoleWindow();
    if (console == nullptr) {
        return;
    }

    // Keep the console visible when launched from an existing terminal.
    // Hide it only when this process owns a freshly created console window.
    DWORD processes[2] = {};
    if (GetConsoleProcessList(processes, 2) == 1) {
        ShowWindow(console, SW_HIDE);
    }
#endif
}

} // namespace

int main(int argc, char** argv)
{
    hideOwnedConsole();

    std::filesystem::path captureRoot = "data/captures";

    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        if (argument == "--data-dir") {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "--data-dir requires a path.\n");
                printUsage(argv[0]);
                return 2;
            }
            captureRoot = argv[++i];
        } else if (argument == "--help" || argument == "-h") {
            printUsage(argv[0]);
            return 0;
        } else {
            std::fprintf(stderr, "Unknown option: %s\n", argument.c_str());
            printUsage(argv[0]);
            return 2;
        }
    }

    try {
        Application application(captureRoot);
        const int result = application.run();
        if (result != 0 && !application.fatalError().empty()) {
            showFatalError(application.fatalError());
        }
        return result;
    } catch (const std::exception& exception) {
        const std::string message = std::string("Fatal error: ") + exception.what();
        showFatalError(message);
        return 1;
    }
}
