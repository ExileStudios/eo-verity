// A map's name from its file's name field (docs/client/ADAPTATIONS.md A045; the site's `fixes.mapNameFull`,
// Fixes.h). Both clients.
//
// The EMF header's name field is 24 bytes (file bytes 8-31), kept obfuscated: reversed, each character mirrored within
// its range by position (Client::DeobfuscateString), 0xFF filling what the name leaves. The clients deobfuscate all
// 24 bytes and then keep only a prefix before the cut at the first 0xFF: 16 characters in 0.0.28 (both
// MapController::ReadMapName, the memo's Location, and MapController::LoadMap, "You entered"), 23 in 0.3.29K's
// LoadMap (from 0.1.29 on; K's memo shows the map's number) [code: both trees' Mapprotection.cpp; the original
// binaries]. A name of 17 to 24 characters, as the community's map editors write, showed cut. On: all 24 bytes, then
// the same cut at the first 0xFF. Off: the original's prefix.
//
// The original editor's names are at most 16 characters, and 7 of the original maps keep an 8-byte password in bytes
// 17-24 after 0xFF filler; the cut at the 0xFF hides it with the fix on as off. A map whose 16-character name runs
// straight into such a password, with no 0xFF between, shows the password on (the original's K showed 7 of its 8
// characters); no original map has one.
#pragma once

#include <compat/AnsiString.h>

// The part of the deobfuscated name field that is kept before the cut at the first 0xFF: its first `original`
// characters (0.0.28's 16, 0.3.29K's 23) with the fix off, all of it (24) on.
System::AnsiString VerityMapNameField(const System::AnsiString& header, int original);
