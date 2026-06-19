# PROJECTS.md — Per-Project Registry

> Companion to `ORCHESTRATION.agnostic.md`. Resolves all placeholders
> (`<build-cmd>`, `<test-cmd>`, `<lint-cmd>`, per-project paths, conventions,
> verification ladder, allowlist rules) for each project in this repo.

---

## OvenController (T962A_ReflowOven-ESP-IDF)

### Identity

| Field | Value |
|-------|-------|
| **Name** | OvenController |
| **Language** | C++ (with `extern "C"` for `app_main()`) |
| **Framework** | ESP-IDF v5.x native SDK |
| **Build system** | CMake (ESP-IDF native) |
| **MCU** | ESP32 WROOM dual-core 240 MHz |
| **Current version** | 1.11.0 |

### Paths

| Resource | Path |
|----------|------|
| **Project root** (run commands from here) | `T962A_OvenController/` |
| **Source directories** | `T962A_OvenController/main/`, `T962A_OvenController/components/` |
| **Convention file** | `T962A_OvenController/AGENTS.md` |
| **Changelog** | `T962A_OvenController/CHANGELOG.md` |
| **Config header** (version source of truth) | `T962A_OvenController/main/Config.h` |
| **Test directory** | `T962A_OvenController/test/` |
| **Build output** | `T962A_OvenController/build/` |
| **Partition table** | `T962A_OvenController/partitions.csv` |

### Commands

| Purpose | Command |
|---------|---------|
| **Build** `<build-cmd>` | `cd T962A_OvenController && idf.py build` |
| **Set target** | `cd T962A_OvenController && idf.py set-target esp32` |
| **Menuconfig** | `cd T962A_OvenController && idf.py menuconfig` |
| **Flash** | `cd T962A_OvenController && idf.py -p /dev/ttyUSB0 flash monitor` |
| **Clean build** | `cd T962A_OvenController && idf.py fullclean` |
| **Test** `<test-cmd>` | `cd T962A_OvenController/test/build && ctest --output-on-failure` |
| **Test build** | `cd T962A_OvenController/test && mkdir -p build && cd build && cmake .. && cmake --build .` |
| **Lint** `<lint-cmd>` | `clang-format --dry-run -Werror T962A_OvenController/main/*.cpp T962A_OvenController/main/*.h` |
| **Format (fix)** | `clang-format -i T962A_OvenController/main/*.cpp T962A_OvenController/main/*.h` |

### Versioning

| Aspect | Detail |
|--------|--------|
| **Source of truth** | `T962A_OvenController/main/Config.h` — `FIRMWARE_VERSION_MAJOR/MINOR/PATCH` defines |
| **Injection mechanism** | CMake POST_BUILD runs `rename_firmware.py` automatically after every `idf.py build` |
| **Output artifacts** | `OvenController_v{M.m.p}_{YYYYMMDD_HHMMSS}.bin` (timestamped archive) + `OvenController_v{M.m.p}.bin` (latest shortcut) |
| **Current version** | `v1.11.0` |
| **Artifact type** | Deployable firmware binary |
| **Versioning expectation** | Full SemVer + timestamp; injected at build; shown in filename and splash screen |

### Verification Ladder

| Level | Check | Command |
|-------|-------|---------|
| **Level 1 — Always** | Build succeeds (no errors) | `cd T962A_OvenController && idf.py build` |
| **Level 2 — If tooling exists** | Formatting check | `clang-format --dry-run -Werror T962A_OvenController/main/*.cpp T962A_OvenController/main/*.h` |
| **Level 2 — If tooling exists** | Static analysis | `clang-tidy T962A_OvenController/main/*.cpp -- -I T962A_OvenController/main -I $ENV{IDF_PATH}/components` |

### Conventions (from AGENTS.md)

- C++ with `extern "C"` for `app_main()`
- ISR functions marked `IRAM_ATTR`
- No dynamic memory allocation after startup
- All I2C operations protected by mutex
- Logging via `ESP_LOGI(TAG, ...)` with `#define TAG "OvenCtrl"`
- U8G2: define `U8X8_USE_PINS` before `#include "u8g2.h"`
- U8G2 callbacks are C functions; declare with `extern "C"` when called from C++

### Allowlist Rules (for subagent permission pre-approval)

| Command pattern | Purpose |
|----------------|---------|
| `Bash(idf.py build:*)` | Firmware build |
| `Bash(idf.py set-target:*)` | Target selection |
| `Bash(idf.py fullclean:*)` | Clean build |
| `Bash(clang-format:*)` | Formatting check/fix |
| `Bash(clang-tidy:*)` | Static analysis |
| `Bash(cmake --build:*)` | Test build |
| `Bash(ctest:*)` | Test execution |
| `Bash(git add:*)` | Stage files |
| `Bash(git status:*)` | Check status |
| `Bash(git diff:*)` | View changes |
| `Bash(git commit:*)` | Commit changes |
| `Bash(git log:*)` | View history |
| `Bash(git branch:*)` | Branch management |
| `Bash(git checkout:*)` | Branch switching |
| `Bash(git rm --cached:*)` | Untrack files |

### Safety Notes

- **Never** stage: `build/`, `*.bin`, `*.elf`, `*.map`, `sdkconfig`, `sdkconfig.old`, `.DS_Store`, `__pycache__/`
- **Never** `git push` without explicit user permission
- **Never** `git reset --hard` without explicit user permission
- **Never** `--no-verify` on commits
- Pre-commit hooks must run and pass before committing