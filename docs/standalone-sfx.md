# Standalone SFX host

The `third_party/7zip` submodule is a pinned mirror of the LZMA SDK 19.00 release. Its
`bin/7zSD.sfx` file is the upstream x86 installer module. The mirror commit is recorded in the
superproject's gitlink; see `.gitmodules` for the source URL.

`scripts/build-standalone.ps1` copies that module to a temporary directory and uses the Windows SDK
Manifest Tool (`mt.exe`) to embed `scripts/standalone-asInvoker.manifest` as application-manifest
resource ID 1. This prevents Windows installer detection from requesting elevation, so installation
and removal remain per-user. The submodule worktree is never modified, and the patched binary is not
stored in the superproject.

The module extracts its archive to a temporary folder, runs the embedded PowerShell toggle, and
removes the temporary folder after the toggle finishes. The embedded `standalone-launch.cmd` selects
native PowerShell through `Sysnative` on x64 Windows so `HKCU\Software\Classes` is not redirected to
the 32-bit registry view.

The LZMA SDK and its SFX modules are placed in the public domain by Igor Pavlov. The SDK installer
documentation in the submodule's `DOC/installer.txt` explicitly allows joining the SFX module with
another software and changing its resources. The DeviceAffinity manifest, packaging scripts, and
toggle script are separate project files. No 7-Zip executable or external payload is needed by the
finished SFX file.
