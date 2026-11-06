#pragma once
#include "config.hpp"

// Run one benchmark as described by cfg, append its CSV rows, print a
// one-line summary. Returns the process exit code.
int run(const Config& cfg);