#pragma once

#include <functional>

namespace orion::contentblock {

// Runs `fn` on the main thread once the first browser window has been mapped and the main loop
// has gone idle after it, so CPU-heavy startup work (content filter parsing and compiling) does
// not compete with the first frame. If no window is mapped within kFirstWindowGateTimeoutMs, `fn`
// runs anyway so the work never waits forever (for example when the app runs without a window).
// After the gate has opened, `fn` runs immediately. Callbacks run in the order they were queued.
// Main thread only.
void run_after_first_window(std::function<void()> fn);

constexpr unsigned kFirstWindowGateTimeoutMs = 5000;

} // namespace orion::contentblock
