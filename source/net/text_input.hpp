#pragma once
#include <cstddef>

namespace NetUi {

// In-engine on-screen keyboard drawn on the existing sub screen (no consoleDemoInit / keyboardDemoInit VRAM conflict).
// If `allowedChars` is non-null, only those uppercase characters are shown (e.g. 4-letter invite code).
// Otherwise a full ASCII keyboard with SHIFT/SYM toggle is shown.
// Returns true on OK/Enter, false on Cancel/B.
bool textInput(const char* title, const char* initial, int maxLen, char* out, size_t outCap,
               const char* allowedChars = nullptr, bool secret = false);

// Helper: sleep one VBlank cooperatively so dswifi9/lwIP cothreads can run.
void yieldVBlank();

} // namespace NetUi
