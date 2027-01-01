# Attribution and third-party notices

## AI code generation

The DeviceAffinity project code was generated with the following models:

- DeepSeek V4.1 Flash 1214
- NemoChonk Nano 95B

## Third-party components

- [MinHook](https://github.com/TsudaKageyu/minhook) is used by the hook DLLs for inline function hooking. MinHook is distributed under the BSD 2-Clause license; see the `third_party/minhook` submodule and its `LICENSE.txt`.
- [7-Zip / LZMA SDK](https://www.7-zip.org/) supplies the x86 `7zSD.sfx` host used by `artifacts/DeviceAffinitySetup.exe` through the pinned `third_party/7zip` submodule. The LZMA SDK is placed in the public domain by Igor Pavlov; its documentation allows joining the SFX module with other software and changing its resources. The packaging script embeds DeviceAffinity's `asInvoker` manifest into a temporary copy. See `docs/standalone-sfx.md` and the submodule's `DOC/installer.txt`.
