# Changelog

All notable changes to this project are documented here.
The format follows Keep a Changelog; versions follow Semantic Versioning.

## [Unreleased]

### Added
- Project architecture, deployment, configuration, testing, security, and contribution documentation.
- Automated CMake build/test and security workflows.
- CTest registration for all currently buildable test executables.

### Changed
- Build core sources as a reusable `alpha_core` library.
- Keep the project on the C++17 language standard.

### Fixed
- Ensure existing core test cases are invoked by the test runner.
- Replace C++20 designated initialization in the research foundation test with C++17-compatible aggregate initialization.

## [0.1.0] - 2026-12-12

### Added
- Initial documented engineering baseline.
