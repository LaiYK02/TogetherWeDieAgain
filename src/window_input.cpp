#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <imm.h>

// This window has gameplay controls only. Keep letter keys out of IME composition
// without changing the user's keyboard layout or the IME state of other windows.
void disableGameWindowIme(void* window) {
    if (window) ImmAssociateContext(static_cast<HWND>(window), nullptr);
}
#endif
