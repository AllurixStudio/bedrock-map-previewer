#pragma once
#include "app/options.hpp"

namespace mp {
struct App;
using WindowTask = int (*)(App&);
int withWindow(const Options& options, bool hidden, WindowTask task);
} // namespace mp
