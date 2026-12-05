// The 0.3.29K window's scale (WindowScale.h).
#include "WindowScale.h"

int VerityWindowScale(int scale)
{
#if defined(__EMSCRIPTEN__)
    (void)scale;
    return 1;
#else
    return scale;
#endif
}
