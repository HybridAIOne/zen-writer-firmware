// Keeps the library in step with Hermes 3000: each book becomes a Hermes book, each
// text a chapter whose text lives in one content block.
#pragma once
#include <string>
#include <vector>

namespace cloud {

struct Outcome {
  bool ok;
  std::string message;  // for the user, German
};

// Syncs in the background when the writer pauses; call from loop().
void update(uint32_t idleMs);
// Syncs everything now (blocking), e.g. from the menu.
Outcome syncAll();
// Short status for the status bar, e.g. "abgeglichen", "2 offen", "offline".
std::string status();

// Ordinary Hermes books, to continue one of their chapters on the device.
struct RemoteChapter {
  std::string uuid, title;
};
struct RemoteBook {
  std::string id, title;
  std::vector<RemoteChapter> chapters;
};
bool fetchHermesBooks(std::vector<RemoteBook> &out);
// The end of a chapter as plain text (shown above where the writer continues).
bool fetchChapterTail(const std::string &bookId, const std::string &chapterUuid, std::string &tail);

}  // namespace cloud
