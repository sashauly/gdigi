# C development notes for agents

- Build: `make` (default) or `cmake -S . -B build-cmake && cmake --build build-cmake`.
- Strict: `make STRICT=1` or `cmake -DGDIGI_STRICT=ON` (currently fails; do not make default).
- Format: `make format` (clang-format).
- No test suite; verification is a successful build.
- Source layout: `src/`, headers `include/`, build artifacts `build/` / `build-cmake/`.
- Do not change `-Wall -g -ansi -std=c99` baseline flags.