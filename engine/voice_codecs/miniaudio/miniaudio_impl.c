// miniaudio implementation, compiled as C in its own translation unit so it stays isolated
// from Source engine headers. Feature-trimming MA_NO_* defines come from CMakeLists.txt.
#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"
