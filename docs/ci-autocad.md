# AutoCAD 2027 CI

The workflow in [.github/workflows/autocad-arx.yml](../.github/workflows/autocad-arx.yml)
builds the native x64 Release ARX on GitHub-hosted Windows. It runs on pushes to
main, v-prefixed tags, same-repository pull requests targeting main, and manual
workflow dispatch. Fork pull requests skip this job because repository secrets
are unavailable; it deliberately does not use pull_request_target.

## Repository setup

Under Settings > Secrets and variables > Actions, create the repository secret
OBJECTARX_2027_DOWNLOAD_URL containing the official Autodesk Windows ObjectARX
2027 SDK archive URL. The workflow reads this through the matrix's sdk_secret
entry. An absent or empty secret fails with a clear error. Do not substitute a
2025/2026 SDK, commit an SDK archive, or put the URL in workflow source.

The URL must return the SDK archive directly, without an interactive sign-in or
license form. The workflow downloads it to RUNNER_TEMP and opens it with 7-Zip:

    7z.exe x archive.exe -oDestination -y -bd

It never executes the GUI SFX installer. Expand-ObjectArxSdk.ps1 discovers the
extracted root by finding inc/adui.h, then verifies inc-x64/acadi.h,
inc/AcRxDefault.def and every library used by the current CMake finder. It requires
one unambiguous complete root; it does not assume CDROM1 is at a fixed depth.
The SDK is used only during the job and is not uploaded as an artifact.

## Toolchain

The matrix explicitly selects windows-2022, Visual Studio 17 2022, x64-hosted
v143 tools 14.44.35207, and Windows SDK 10.0.22621.0. The preflight checks for
VS 17.14, the selected compiler, x64 MFC and Windows SDK files. It fails instead
of silently switching to an incompatible newer compiler.

Autodesk lists VS 2026 and VC tools 14.44.35207 for ObjectARX 2027, and explicitly
also permits VS 2022 17.14 for native ObjectARX projects. This repository is
native C++, not a managed .NET plug-in, so the VS 2022 alternative applies:

- [Autodesk ObjectARX requirements](https://aps.autodesk.com/developer/overview/objectarx-autocad-sdk)
- [Autodesk's native ObjectARX VS 2022 exception](https://www.autodesk.com/support/technical/article/caas/tsarticles/ts/6kRFCS0mCalWLwAOpP9pNT.html)
- [GitHub windows-2022 software inventory](https://github.com/actions/runner-images/blob/main/images/windows/Windows2022-Readme.md)

## Build and tests

The CI build directory is build-ci/autocad-2027; local build directories and
CMake defaults are unchanged. The existing root CMake configuration receives
OBJECTARX_ROOT, DSD_BUILD_AUTOCAD=ON, BUILD_TESTING=ON, DUCT_UI_BUILD_CHECKS=ON,
and an installed GTest package through CMAKE_PREFIX_PATH.

GoogleTest v1.17.0 is built separately with the same x64 compiler and release DLL
CRT (/MD), then installed under RUNNER_TEMP. The project continues to obtain
yaml-cpp and OpenXLSX through its existing FetchContent configuration. OpenXLSX
obtains its own static miniz, nowide and XML dependencies. No second build system
or application dependency implementation is introduced.

The workflow builds DuctSystemDesignerUi, DuctUiNativeChecks and all six existing
unit/integration test targets, then runs CTest with the Release configuration.
NativeUiChecks runs without an AutoCAD installation. Failures prevent delivery
of the distributable; CTest diagnostics and the native QA log are uploaded even
if a test fails. The hosted job cannot validate APPLOAD, docking or actual
AutoCAD drawing operations; these still need an AutoCAD 2027 smoke test.

## Downloadable package

After tests pass, Package-Arx.ps1 consumes the ARX and runtime assets already
collected by CMake POST_BUILD under:

    build-ci/autocad-2027/src/adapters/autocad/Release/

There was no existing repository packaging script. The new script packages this
deployment rather than copying source assets through a separate list of source
paths. It checks the required deployed asset directories before creating a ZIP.

The distributable artifact contains a ZIP and its SHA-256 checksum. Inside the
ZIP is a single folder containing:

- duct_system_designer.arx
- fonts/ and icons/, including their existing license notices
- data/pressure_loss/ and data/reports/
- any dependency DLLs deployed by CMake
- README.txt with APPLOAD instructions
- build-info.json with AutoCAD version, architecture, configuration and commit

Source files, SDK files, import libraries, debug symbols and test executables are
excluded. The recipient needs AutoCAD 2027 x64 and the Microsoft Visual C++ v14
x64 runtime, not Visual Studio or the ObjectARX SDK. The workflow uploads build
artifacts; it does not publish a GitHub Release or install anything into AutoCAD.

## Adding another AutoCAD release later

Add a matrix entry with its own verified runner, compiler, Windows SDK and SDK
secret name. Verify its actual SDK archive and library naming against the CMake
finder and extraction checks first. The current finder and validation list are
2027-specific; adding a 2025 matrix row alone is insufficient. Keep each release
in its own build directory and artifact. No 2025 build is enabled now.
