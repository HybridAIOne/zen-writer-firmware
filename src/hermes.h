// Pairing with a Hermes 3000 account: the web shows a short code
// (hermes3000.ai/zen-writer → „ZEN-Writer verbinden“), typed in here, redeemed for a
// revocable 90-day device token.
#pragma once
#include <string>

namespace hermes {

enum class PairResult { Ok, InvalidCode, Offline, Failed };

void begin();
bool paired();
std::string email();
const std::string &token();
PairResult pair(const std::string &code);
void unpair();  // forgets the token locally (the web can revoke it too)
// Called when the API rejects the token (revoked or expired).
void tokenRejected();
// Renews the 90-day token (GET /auth/refresh); returns false if offline or rejected.
bool refresh();

}  // namespace hermes
