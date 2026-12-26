#include "platform/ErrorDialog.h"

#include "core/Log.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace engine {

void showFatalError(const std::string& message) {
    logError(message);
#ifdef _WIN32
    const int length = MultiByteToWideChar(CP_UTF8, 0, message.c_str(), -1, nullptr, 0);
    std::wstring wide(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, message.c_str(), -1, wide.data(), length);
    MessageBoxW(nullptr, wide.c_str(), L"Engine", MB_OK | MB_ICONERROR);
#endif
}

} // namespace engine
