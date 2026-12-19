#include "lang.h"
#include <Preferences.h>

namespace lang {

static Preferences prefs;
static bool isChosen = false;
static Lang language = Lang::De;
static Layout keys = Layout::De;

void begin() {
  prefs.begin("ui", false);
  isChosen = prefs.isKey("lang");
  language = static_cast<Lang>(prefs.getUChar("lang", 0));
  keys = static_cast<Layout>(prefs.getUChar("layout", static_cast<uint8_t>(language)));
}

bool chosen() { return isChosen; }
Lang current() { return language; }
Layout layout() { return keys; }

void set(Lang l) {
  language = l;
  isChosen = true;
  prefs.putUChar("lang", static_cast<uint8_t>(l));
  setLayout(l == Lang::En ? Layout::Us : Layout::De);
}

void setLayout(Layout k) {
  keys = k;
  prefs.putUChar("layout", static_cast<uint8_t>(k));
}

}  // namespace lang
