# Linux packages

`.deb` and `.rpm` packages are made with CPack; the settings are in
[`cmake/Packaging.cmake`](../cmake/Packaging.cmake). (macOS uses the Homebrew tap,
[`vetlewi/homebrew-formula`](https://github.com/vetlewi/homebrew-formula).)

The [`Packages`](../.github/workflows/packages.yml) workflow runs two scripts for every
distribution and architecture, each in its own clean container:

- `build.sh` installs the build dependencies, builds, runs the unit tests and writes the package to `dist/`.
- `test.sh` installs the package from `dist/` and checks that `XIA2tree` starts.

The workflow runs when a GitHub release is published, and adds the packages and `SHA256SUMS` to the
release's files. To try a change to the packaging, start it by hand on a branch (Actions → Packages →
Run workflow); the packages are then only kept as workflow artifacts.

## Building a package locally

With Docker, or on macOS with Apple's `container` in place of `docker` (add `-m 4G`; its default of 1 GB is
too little for the compiler):

```bash
docker run --rm -v "$PWD:/src" almalinux:9 /src/packaging/build.sh
docker run --rm -v "$PWD:/src" almalinux:9 /src/packaging/test.sh
```

`test.sh` expects one package, so empty `dist/` when switching distribution.

## Version

The version comes from the latest git tag. Commits after the tag get a suffix, e.g.
`1.9.0+git2.d7dcc46`, which sorts between 1.9.0 and 1.9.1.

## Adding a distribution

Add its image to the matrix in `packages.yml`. The compiler must support C++20 (GCC 11 or newer);
the default GCC 8 of RHEL 8 does not.
