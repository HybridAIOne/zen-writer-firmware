// Self-running demo: splash screen, then text typed into an open book.
#pragma once

namespace demo {

// Shows the splash screen (logo, ZEN-Writer) with a full refresh.
void showSplash();
// Plays the demo once. shouldStop is polled regularly; returns true if it asked to stop.
bool run(bool (*shouldStop)());

}  // namespace demo
