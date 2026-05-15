// ─────────────────────────────────────────────────────────────────────────────
// test_main.cpp — doctest entry point
//
// doctest is header-only.  Defining DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN in
// exactly one translation unit asks it to generate main(), parse command-line
// arguments, run every TEST_CASE, and return a process exit code for CTest.
// ─────────────────────────────────────────────────────────────────────────────

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>
