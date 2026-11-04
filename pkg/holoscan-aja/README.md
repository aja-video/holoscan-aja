# holoscan-aja package

This directory defines the Debian package for `holoscan-aja`.

## Usage

```bash
holoscan package holoscan-aja --pkg-generator DEB
```

## metadata.json

`metadata.json` registers this package with the holohub CLI. Two fields matter:

- **`package` key** — marks this directory as a HoloHub *package* project. The CLI
  discovers it via the recursive `HOLOSCAN_CLI_SEARCH_PATH` scan from the module root,
  which makes it appear under the `PACKAGES` section of `holoscan list`.
- **`package.dockerfile`** — declares a Dockerfile path (relative to the module
  root) for this package-project record. When packaging this generated module
  by name, `holoscan package` instead selects the root `module` record and its
  `module.dockerfile`.

The package depends on `holoscan (>= 5.0.0)`, the Debian alias of
`holoscan-cuda-13` on Holoscan SDK 5.0 platforms. Python wheel packaging returns in a later release.
