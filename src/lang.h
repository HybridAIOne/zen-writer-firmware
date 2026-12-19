#pragma once
#include <stdint.h>

// The device's language and keyboard layout, kept in NVS (namespace "ui"). German until
// 2026-12: a device that already has a keyboard paired keeps German; a new one asks on
// its first start.
namespace lang {

enum class Lang : uint8_t { De, En };
enum class Layout : uint8_t { De, Us };  // QWERTZ (German) or QWERTY (US international)

void begin();
// False on a new device until a language was picked.
bool chosen();
Lang current();
Layout layout();
// Sets the language and the matching layout (De → QWERTZ, En → US).
void set(Lang l);
void setLayout(Layout k);
inline bool en() { return current() == Lang::En; }

}  // namespace lang

// The UI text in the device's language: L("Weiterschreiben", "Continue writing").
inline const char *L(const char *de, const char *en) { return lang::en() ? en : de; }
