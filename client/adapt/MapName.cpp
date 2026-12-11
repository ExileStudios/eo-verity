// A map's name from its file's whole name field (MapName.h).
#include <vcl.h>
#pragma hdrstop

#include "MapName.h"

#include "Fixes.h"

namespace {

// The EMF header's name field (file bytes 8-31).
constexpr int kNameFieldLength = 24;

} // namespace

System::AnsiString VerityMapNameField(const System::AnsiString& header, int original)
{
    return header.SubString(1, VerityFixOn(VerityFix::MapNameFull) ? kNameFieldLength : original);
}
