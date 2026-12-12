# Contributing

## Development setup

Follow [Build and deployment](docs/DEPLOYMENT.md). Use a separate build directory and run the complete CTest suite before opening a pull request.

## Branch and commit conventions

- Create feature branches from `main`: `feat/<short-name>`, `fix/<short-name>`, `docs/<short-name>`, or `chore/<short-name>`.
- Use concise commit subjects with a type prefix, for example `fix(execution): reject duplicate fill events`.
- Do not commit generated files, local runtime state, credentials, or machine-specific configuration.

## Pull request requirements

A pull request should include:
1. The problem and intended behavior.
2. Design impact and any compatibility changes.
3. Tests added or updated, including the exact commands run.
4. Configuration/documentation changes.
5. Security or operational impact, especially for order submission and risk controls.

All CI checks must pass. Changes to execution, account, order-state, or risk code require tests for failure, duplicate, timeout, and recovery paths where applicable.

## Definition of done

- Builds with the documented C++17 toolchain.
- All CTest tests pass.
- No secrets are introduced.
- User-facing behavior and configuration are documented.
- `CHANGELOG.md` is updated for user-visible changes.
- Version changes are made only for release preparation, not every commit.

## Versioning

Use Semantic Versioning: MAJOR for incompatible public behavior, MINOR for backward-compatible functionality, PATCH for backward-compatible fixes. Update `VERSION` and `CHANGELOG.md`, create an annotated tag `vX.Y.Z`, and let the release workflow build the tagged source.
