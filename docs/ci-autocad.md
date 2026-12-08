# AutoCAD 2025 and 2027 CI

The workflow in [.github/workflows/autocad-arx.yml](../.github/workflows/autocad-arx.yml)
builds the native x64 Release ARX on GitHub-hosted Windows. It runs on pushes to
main, v-prefixed tags, same-repository pull requests targeting main, and manual
workflow dispatch. Fork pull requests skip this job because repository secrets
are unavailable; it deliberately does not use pull_request_target.

## Repository setup

Under Settings > Secrets and variables > Actions, create these repository secrets:

- OBJECTARX_2027_DOWNLOAD_URL: official Autodesk Windows ObjectARX 2027 archive.
- OBJECTARX_2025_DOWNLOAD_URL: official Autodesk Windows ObjectARX 2025 archive.

Each matrix entry reads its own sdk_secret. An absent or empty secret fails that
entry with a clear error; fail-fast is disabled so the other version can finish.
Do not substitute SDK versions, commit an SDK archive, or put either URL in source.

The URL must return the SDK archive directly, without an interactive sign-in or
license form. The workflow downloads it to RUNNER_TEMP and opens it with 7-Zip:

    7z.exe x archive.exe -oDestination -y -bd

It never executes the GUI SFX installer. Expand-ObjectArxSdk.ps1 discovers the
extracted root by finding inc/adui.h, then verifies inc-x64/acadi.h,
inc/AcRxDefault.def and the selected release's libraries used by the CMake finder.
AutoCAD 2025 requires the 25 library family; 2027 requires 26. The script requires
one unambiguous complete root and does not assume CDROM1 is at a fixed depth.
The SDK is used only during the job and is not uploaded as an artifact.

## Toolchain

The matrix explicitly selects windows-2022, Visual Studio 17 2022, x64-hosted
v143 tools 14.44.35207, and Windows SDK 10.0.22621.0. The preflight checks for
VS 17.14, the selected compiler, x64 MFC and Windows SDK files. It fails instead
of silently switching to an incompatible newer compiler.

Autodesk lists VS 2026 and VC tools 14.44.35207 for ObjectARX 2027, and explicitly
also permits VS 2022 17.14 for native ObjectARX projects. This repository is
native C++, not a managed .NET plug-in, so the VS 2022 alternative applies.

The supplied 2025 SDK samples also target v143. Its CI entry uses the same newer
v143 compiler and linker to consume the older SDK import libraries, following
Microsoft's binary-compatibility rule that the linker must be at least as new as
its inputs. Recipients need a Visual C++ x64 runtime at least as new as the
compiler used for the package. This does not make 2025 and 2027 ARX files
interchangeable; each is compiled and linked against its own Autodesk SDK.

References:

- [Autodesk ObjectARX requirements](https://aps.autodesk.com/developer/overview/objectarx-autocad-sdk)
- [Autodesk's native ObjectARX VS 2022 exception](https://www.autodesk.com/support/technical/article/caas/tsarticles/ts/6kRFCS0mCalWLwAOpP9pNT.html)
- [Microsoft C++ binary compatibility](https://learn.microsoft.com/en-us/cpp/porting/binary-compat-2015-2017)
- [GitHub windows-2022 software inventory](https://github.com/actions/runner-images/blob/main/images/windows/Windows2022-Readme.md)

## Build and tests

Each entry uses build-ci/autocad-2025 or build-ci/autocad-2027. The existing root
CMake configuration receives the matching DSD_AUTOCAD_VERSION and OBJECTARX_ROOT,
plus DSD_BUILD_AUTOCAD=ON, BUILD_TESTING=ON, DUCT_UI_BUILD_CHECKS=ON,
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
AutoCAD drawing operations; these still need a smoke test in each targeted
AutoCAD version.

## Downloadable package

After tests pass, Package-Arx.ps1 consumes the ARX and runtime assets already
collected by CMake POST_BUILD under:

    build-ci/autocad-<year>/src/adapters/autocad/Release/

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
excluded. The recipient needs the matching AutoCAD release (2025 or 2027), x64,
and the Microsoft Visual C++ v14 x64 runtime, not Visual Studio or the ObjectARX
SDK. The workflow uploads build
artifacts; it does not publish a GitHub Release or install anything into AutoCAD.

## Local builds and version selection

DSD_AUTOCAD_VERSION defaults to 2027, preserving existing local builds. Select
2025 explicitly when using the 2025 SDK. Unsupported version values fail during
configuration. Always use a separate build directory for each SDK; CMake caches
SDK headers, libraries and the module-definition file in that directory.

Example, from the repository root (adjust the SDK path):

    cmake -S . -B build-arx-2025 -G "Visual Studio 17 2022" -A x64 -T "v143,host=x64,version=14.44.35207" -DDSD_AUTOCAD_VERSION=2025 -DOBJECTARX_ROOT="C:/ObjectARX2025/CDROM1" -DDSD_BUILD_AUTOCAD=ON -DBUILD_TESTING=OFF
    cmake --build build-arx-2025 --config Release --target DuctSystemDesignerUi

For 2027, use build-arx-2027, DSD_AUTOCAD_VERSION=2027 and the 2027 SDK root.
The Visual Studio outputs are under src/adapters/autocad/Release in the respective
build directory. Keep the deployed fonts, icons and data beside each ARX.

## Adding another AutoCAD release later

Add a matrix entry with its own verified runner, compiler, Windows SDK and SDK
secret name. Add its version/library mapping to FindObjectARX.cmake and the SDK
extraction script, after inspecting that SDK. Do not infer library names from
the AutoCAD year. Keep each release in its own build directory and artifact.
