# Contributing to pbparser

Thank you for considering contributing to `pbparser`!

## Coding Style & Guidelines

`pbparser` follows the **Zephyr Project coding guidelines** (Linux kernel style with Zephyr safety extensions):

- **C Standard:** C17 (`-std=c17 -Wall -Wextra -Werror`).
- **Indentation:** Tabs (`8`-column width), maximum line length `100` characters.
- **Mandatory Braces:** Always use `{ }` on every `if`, `else`, `for`, and `while` block, including single-line bodies.
- **SPDX License Headers:** Every source, header, CMake, Kconfig, and YAML file must start with:
  - C/H files: `/* SPDX-License-Identifier: Apache-2.0 */`
  - CMake/Kconfig/YAML files: `# SPDX-License-Identifier: Apache-2.0`
- **Naming Conventions:**
  - Pure C core APIs and types: `pb_parser_*` / `PB_PARSER_*`
  - Zephyr-specific APIs and types: `k_pb_parser_*` / `K_PB_PARSER_*`
- **Documentation:** Document all public headers with Doxygen comments (`@brief`, `@param`, `@return`).
- **Formatting:** Run `clang-format` using the repository's `.clang-format` before opening a PR.

## Submitting Changes

1. Fork the repository and create a topic branch from `main`.
2. Write or update **Ztest** unit tests under `tests/unit/` covering your change.
3. Verify both the standalone C17 build and Zephyr Ztest suite pass:
   ```bash
   cmake -B build-standalone -S . && cmake --build build-standalone
   west twister -T tests/unit -p native_sim -x ZEPHYR_EXTRA_MODULES=$PWD
   ```
4. Sign off your commits (`git commit -s`) to certify the Developer Certificate of Origin (DCO).
5. Open a Pull Request describing the motivation, design, and test coverage.
