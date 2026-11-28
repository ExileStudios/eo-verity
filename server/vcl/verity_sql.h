// A-SQLTEXT: client text the adapted units paste between quotes in their SQL. Always on (a security fix, no setting).
#pragma once

namespace System {
class AnsiString;
}

namespace verity::port {

using System::AnsiString;

// Client text made the content of one quoted SQL literal: a backslash, a quote and a NUL byte escaped as MySQL
// escapes them, every other byte as it is. Text without those three is returned unchanged, so what the database
// stores and finds is the original's; text with them is stored and matched literally instead of ending the literal.
AnsiString SqlText(const AnsiString& text);

} // namespace verity::port
