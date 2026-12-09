#include "Editor.h"

#include "hyko/Log.h"

#include <exception>
#include <string_view>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <objbase.h>
#endif

int main(int argc, char** argv) {
    const bool smoke = argc > 1 && std::string_view(argv[1]) == "--smoke";
    // The audio engine initializes COM as multithreaded on this thread. The shell
    // folder dialog hangs forever unless the thread is already a single-threaded apartment.
#if defined(_WIN32)
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    const bool releaseCom = com == S_OK || com == S_FALSE;
#endif
    int result = 0;
    try {
        Editor editor(smoke);
        editor.Run();
    } catch (const std::exception& ex) {
        hyko::Error("Fatal: {}", ex.what());
        result = 1;
    }
#if defined(_WIN32)
    if (releaseCom) {
        CoUninitialize();
    }
#endif
    return result;
}
