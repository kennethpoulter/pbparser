# Security Policy

## Supported Versions

`pbparser` is currently in active initial development (`0.x`). Security fixes are applied to the `main` branch and the latest tagged release.

## Reporting a Vulnerability

Because `pbparser` is designed to parse untrusted byte streams in interrupt contexts on embedded devices, memory safety bugs (buffer overflows, integer overflows, out-of-bounds writes, infinite loops) are treated with high priority.

Please **do not** open a public GitHub issue for suspected security vulnerabilities. Instead:

1. Use GitHub's **Private Vulnerability Reporting** feature on `https://github.com/kennethpoulter/pbparser/security/advisories/new`.
2. Include a minimal byte sequence or Ztest reproducer, expected behavior, and observed behavior.

You can expect an initial acknowledgement within 5 business days.
