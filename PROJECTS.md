# PROJECTS.md — T962A_ReflowOven-ESP-IDF

## Description
Adaptive PID Reflow Oven Controller for T962A oven conversion. ESP-IDF CMake-based C++ implementation.

## Language
C++

## Build Commands
- `idf.py build` — ESP-IDF build

## Test Commands
- `cd test && cmake -B build && cmake --build build` — Build host tests
- `cd test/build && ctest --output-on-failure` — Run host tests

## Lint Commands
- `clang-format --dry-run -Werror` — Format check
- `clang-tidy` — Static analysis

## Allowlist por proyecto
- Bash(idf.py:build) — ESP-IDF build command
- Bash(cmake:*) — CMake build for tests
- Bash(ctest:*) — CTest for running tests
- Bash(clang-format:*) — Clang format check
- Bash(clang-tidy:*) — Clang tidy analysis