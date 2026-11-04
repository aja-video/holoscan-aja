# AGENTS.md

Guidance for AI agents working on aja, a Holoscan Module for Holoscan
SDK 5.0.0 or later. [README.md](README.md) covers setup and usage, and
[DEVELOPER.md](DEVELOPER.md) covers the layout, build options, and metadata.
Where those docs disagree with the code, follow the code.

## Holoscan SDK 5

- This Module's operators are C++ and ship as a Debian package. `python/` registers them with the
  SDK operator registry. There is no wheel. The Python example may define an application-local
  operator (its frame limiter); do not add Python-implemented operators under `operators/`.
- Holoscan SDK 5 changed the operator and application APIs, and most published Holoscan examples still use
  the 4.x API. Follow the code in this repository and the API cheat sheet in DEVELOPER.md:
  - New operators derive from `holoscan::Operator<>` or `holoscan::Operator<ParamsStruct>`, declare
    `holoscan::Input<T>` and `holoscan::Output<T>` members, and bind them in `setup()`.
  - The capture operator is `holoscan::aja::AJASourceOp`, which derives from
    `holoscan::Operator<AJASourceConfig>`. Its ports are `video_buffer_output`, optional
    `overlay_buffer_input`, and `overlay_buffer_output`, all `holoscan::schema::ImageT`. The
    registry key is `holoscan.aja.AJASourceOp`, so Python imports `AJASourceOp` from
    `holoscan_aja.operators`. Metadata `operator.name` is `AjaSource`. Do not rename one of these
    to match the others.
  - `compute(holoscan::ExecutionContext&)` returns `holoscan::expected<void, holoscan::Error>`.
  - C++ applications build a `holoscan::Graph` with `graph.op<Op>(...)` and
    `graph.add_flow(a->video_buffer_output, b->in)`, call `holoscan::compile()`, check `plan.ok()`,
    and then call `holoscan::run()` or `holoscan::run_async()`. Print `plan.json()` to see why a
    graph failed to compile. The Python example constructs `AJASourceOp(graph, "aja", ...)` and
    passes `default_clock=` to `hs.Graph`.
  - `AJASourceOp::contract()` triggers on `OnClock` at the configured frame period. The overlay
    input is optional (`Exact`, with `SafeDefault` when it is absent). A non-zero `frame_limit`
    adds `ComputeCalls`. Any graph that uses `OnClock` needs a default clock
    (`graph.set_default_clock`).
- The capture applications run until stopped. `--frames N` defaults to 0; a non-zero value adds a
  frame-limit operator that requests completion after N captured frames and does not drain the
  Holoviz queue. Keep tests finite.
- The C++ tests use a fake AJA backend and a `SyntheticClock` (`bind_shared_clock` plus
  `set_default_clock`), so they do not need a capture card. Advancing the clock does not wait for
  the work to finish, so wait for each expected result and stop the run on every exit path.

## Commands

Install the CLI version pinned in `requirements-cli.txt` (see README.md), or prefix commands with
`uv run`. Build, run, test, and package commands run in the development container unless you pass
`--local`.

| Task | Command |
| --- | --- |
| Build the example | `holoscan build aja_video_capture --language cpp` |
| Run the example | `holoscan run aja_video_capture --language cpp` |
| Run the Python example | `holoscan run aja_video_capture --language python` |
| Run the tests | `holoscan test` |
| Lint | `holoscan lint` |
| Build the Debian package | `holoscan package holoscan-aja --pkg-generator DEB` |
| List projects and check the host | `holoscan list --json`, `holoscan env-check --json` |

- `holoscan lint` runs the hooks in `.pre-commit-config.yaml` and fixes some files in place; review
  those changes. If pre-commit is missing, `holoscan lint --install-dependencies` installs it into
  the active environment.
- Without a GPU, add `--docker-opts="--runtime=runc"` to container commands so Docker does not use
  the NVIDIA runtime. `holoscan env-check` reports the missing GPU as a failed check.
- With a compatible SDK on the host, add `--local` and set
  `HOLOSCAN_CLI_BUILD_PARENT_DIR="$PWD/build-native"` so native output stays apart from container
  output. Select the SDK with `--local-sdk-root` or `HOLOSCAN_SDK_ROOT`.
- To build without the CLI, use the CMake commands in DEVELOPER.md.
  `HOLOSCAN_AJA_BUILD_PYTHON` defaults to `AUTO` for a top-level build: the bindings are built
  only when Python 3.12 and an importable `holoscan` package are both present. DEVELOPER.md says
  this default is `ON`; `CMakeLists.txt` is the source of truth.

A change is done when `holoscan lint`, the build, and `holoscan test` pass.

## Files that change together

- CLI version: `requirements-cli.txt`, `pyproject.toml`, and `.pre-commit-config.yaml`.
- Module version: `CMakeLists.txt`, `pyproject.toml`, and the Module, operator, and application
  `metadata.json` files.
- SDK version and image: `Dockerfile`, `pyproject.toml`, `.github/workflows/ci.yml`, the Module,
  operator, and application `metadata.json` files, and
  `pkg/holoscan-aja/CMakeLists.txt`.
- Operator ports or parameters: the operator's `metadata.json`, the tests, and the operator table in
  README.md.
- Operator languages: the operator's `metadata.json` and `module.language` in the root
  `metadata.json`.
- Third-party dependencies: `NOTICE`, which lists each one with its version and license. The AJA
  device library is the `ajantv2` FetchContent in `operators/aja_source/CMakeLists.txt`
  (`https://github.com/nvidia-holoscan/libajantv2.git`). Keep `GIT_TAG` as a full commit SHA.
  `NOTICE` does not list this library yet; add it when you next touch third-party notices.

`cmake/` holds CMake helpers that `holoscan create` copied from the CLI. They belong to this Module,
and you can edit them. Upgrading the CLI does not update them; update them by hand if needed.

## Boundaries

- **Always** preview commands that build, run, test, or package with `--dryrun --verbose`, using the
  options you intend to run. Read-only commands (`version`, `list`, `modes`, `env-info`,
  `env-check`, `status`) need no preview.
- **Always** run `holoscan lint`, the build, and `holoscan test` before committing. The C++ tests
  do not need an AJA card.
- **Always** sign off commits with `git commit -s` (Developer Certificate of Origin).
- **Ask first** before changing the SDK version, base images, or CLI pin, and before renaming the
  Module, its namespace, package, or operators.
- **Ask first** before running anything that needs `sudo` or changes the host, such as `apt` or
  installing the Debian package.
- Register every new operator in `python/_aja.cpp` and cover it in `tests/python`.
- **Never** add Python-implemented operators under `operators/`, and never add wheel packaging.
  An application-local operator, such as the Python frame limiter, is fine.
- **Never** store secrets or machine-specific paths in `pyproject.toml` or `metadata.json`.
- **Never** pin a dependency on another Module, or `libajantv2`, to a tag or branch; use a full
  commit SHA.
- **Never** delete `build/`, `build-native/`, or `install/` directories without asking.
