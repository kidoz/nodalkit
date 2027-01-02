# Upgrade or roll back the SDK

Keep each SDK in a separate directory. Keep the matching application source,
plugin builds and deployment manifest until the new build passes its checks.
This example upgrades from 0.10.0 to 0.11.0 using the published packages.

## Verify the downloads

From a NodalKit checkout, choose the [release](https://github.com/kidoz/nodalkit/releases)
and platform. Download the ZIP and its matching checksum into an empty
directory for each version. The commands below use the GitHub CLI and Python 3.

```bash
platform=macos-arm64  # or linux-x86_64 or windows-x86_64
mkdir -p sdks
for version in 0.10.0 0.11.0; do
    file="nodalkit-$version-$platform.zip"
    gh release download "v$version" --repo kidoz/nodalkit \
        --dir sdks --pattern "$file" --pattern "$file.sha256" || exit 1
    (cd sdks && shasum -a 256 -c "$file.sha256" &&
        python3 -m zipfile -e "$file" "$version") || exit 1
done
```

On Windows use a developer shell with the SDK toolchain. PowerShell's
`Get-FileHash -Algorithm SHA256` can verify a ZIP against the corresponding
checksum before `Expand-Archive`. A matching digest checks the download
against the release file. Use the official repository as the source for both.

## Rebuild and verify

For a standalone installation, point pkg-config at the chosen prefix.
Run the following from the checkout with the installation smoke tests.
Use a fresh Meson build directory on every switch to avoid cached dependencies.

```bash
check_sdk() {
    export PKG_CONFIG_PATH="$PWD/sdks/$1/lib/pkgconfig"
    pkg-config --exact-version="$1" nodalkit &&
        pkg-config --variable=libdir nodalkit &&
        meson setup "$2" tests/install_smoke --buildtype=release &&
        meson test -C "$2" --print-errorlogs
}
check_sdk 0.10.0 build-original && check_sdk 0.11.0 build-upgraded
```

Confirm the reported library directory belongs to the selected prefix.
Reconfigure and rebuild the application and all plugins. If the application
uses a [Meson fallback](integrate-with-meson.md), update its wrap, source
checksum and dependency version together. Verify the resolved version in
Meson's configuration log.

On Linux, inspect the executable with `readelf -d` and package the library
under its recorded SONAME. On macOS, inspect the executable with `otool -L`
and check the app's Frameworks directory before signing. Windows applications
link the library statically and require a new executable.

| SDK | Linux runtime | macOS runtime |
| --- | --- | --- |
| 0.10.0 | `libNodalKit.so` | `libNodalKit.dylib` |
| 0.11.0 | `libNodalKit.so.0.11` | `libNodalKit.0.11.dylib` |
| 0.12.0 development | `libNodalKit.so.0.12` | `libNodalKit.0.12.dylib` |

## Restore the previous installation

Stop the application and move the upgraded SDK out of the search path.
Restore the previous source revision and dependency pins. Run
`check_sdk 0.10.0 build-restored`, rebuild the application and plugins with
that prefix, then verify the installed executable and reopen a representative
document. Restore any application data using the application's own migration
policy. The SDK switch alone cannot reverse a data format change.
