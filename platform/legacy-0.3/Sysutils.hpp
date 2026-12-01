// The 0.3 units include <Sysutils.hpp> (Ctrl_game.h, Tmainform.h); the VCL header is SysUtils.hpp. Windows finds
// either spelling; a case-sensitive file system needs this one (docs/client/ADAPTATIONS.md, "The desktop client").
// The path names the header itself, so on Windows, where this file and it are the same name, nothing loops.
#pragma once

#include "../../compat/core/vcl/SysUtils.hpp"
