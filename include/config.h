#pragma once

// Compile-time switches used by the experiment drivers and reduction code.
constexpr bool USE_SUPPORT = true;
constexpr bool RUN_TESTS = false;
constexpr bool OUTPUT = true;

// Test and batch runs can override console output without editing this file.
#ifdef CONSOLE_OUTPUT_OVERRIDE
constexpr bool CONSOLE_OUTPUT = CONSOLE_OUTPUT_OVERRIDE;
#else
constexpr bool CONSOLE_OUTPUT = false;
#endif

constexpr int MOSEK_EDGE_LIMIT = 40000; // 0 = no SDP edge-constraint limit
constexpr int MOSEK_THREAD_LIMIT = 1; // 0 = let MOSEK decide
constexpr int K_CORE_DEGUB_LOG = false;
