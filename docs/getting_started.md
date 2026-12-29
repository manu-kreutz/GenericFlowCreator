# Getting started

Everything runs inside the **dev container**; the host only needs Docker and VS Code with the
*Dev Containers* extension (requirement DEV-002).

1. Open the repository in VS Code and choose *Reopen in Container*.
2. Build and test with a workflow preset in the container terminal:

```bash
cmake --workflow --preset gcc-debug
```

| Workflow preset | Purpose |
|-----------------|---------|
| `gcc-debug`     | Debug build, all tests |
| `gcc-release`   | Optimised, hardened build, all tests |
| `gcc-coverage`  | Tests + gcovr report, fails below 94 % branch coverage (goal: 95 %) |
| `gcc-asan-ubsan`      | AddressSanitizer + UndefinedBehaviorSanitizer |
| `gcc-tsan`      | ThreadSanitizer |
| `gcc-fuzz`      | AFL++ instrumented fuzz targets |

## Run

```bash
build/gcc-debug/src/cli/gfc-cli evaluate examples             # the command-line tool
build/gcc-debug/src/gui/app/GenericFlowCreator examples       # the node editor
```

The node editor opens the given files and folders; more can be opened with File > Open or dropped onto
the window. Its settings and panel layout are kept in `~/.config/GenericFlowCreator/` (see
`src/gui/README.md`). The `gcc-coverage` and `gcc-fuzz` builds contain no GUI executable.

## Install a release

Every release on GitHub has two archives for each system. Each contains the program, the examples, the JSON
schemas and the licence texts:

| Archive | Program | Needs |
|---------|---------|-------|
| `gfc-gui-vX.Y.Z-<system>` | the node editor, `GenericFlowCreator` | a desktop (on Linux with X11 or Wayland); on Linux and Windows a graphics driver with Vulkan 1.3 |
| `gfc-vX.Y.Z-<system>` | the command line, `gfc-cli` | nothing else |

| System | Archive ends in | Needs |
|--------|-----------------|-------|
| Linux, x86_64 | `linux-x86_64.tar.gz` | glibc 2.38 or newer, such as Ubuntu 24.04 or Debian 13 |
| Linux, ARM64 (`uname -m` prints `aarch64`) | `linux-arm64.tar.gz` | the same |
| Windows, x86_64 | `windows-x86_64.zip` | Windows 10 version 1903 or newer, or Windows 11 |
| Windows, ARM64 (e.g. Snapdragon) | `windows-arm64.zip` | Windows 11 |
| macOS, ARM64 (Apple Silicon: M1 or newer) | `macos-arm64.tar.gz` | macOS 15 or newer |

### Windows

Unpack the zip archive, open the folder `bin` in it and double-click `GenericFlowCreator.exe`; the examples are in
`share\gfc\examples`. The programs are not signed, so Windows may warn before the first start: choose *More info* and
*Run anyway*. The command line runs in a terminal:

```powershell
gfc-v0.1.0-windows-x86_64\bin\gfc-cli.exe validate gfc-v0.1.0-windows-x86_64\share\gfc\examples
```

Not sure which processor the computer has? *Settings > System > About* shows it under *System type*.

The programs change nothing outside your own folders, and to uninstall them you delete the unpacked folder. Settings
and unsaved changes kept for recovery are in `%APPDATA%\GenericFlowCreator`, logs in `%LOCALAPPDATA%\GenericFlowCreator`.
If Vulkan is missing, the node editor says so in a dialog: install a current driver of the graphics card.

### macOS

The programs are not signed with a paid Apple account, so macOS refuses to start them after a download with a browser
("Apple could not verify ..."). The second command below allows them: it removes the mark that macOS gives to downloaded
files. Use it only for an archive from the releases of GFC. In a terminal, in the folder with the archive:

```bash
tar -xzf gfc-gui-v0.1.0-macos-arm64.tar.gz
xattr -dr com.apple.quarantine gfc-gui-v0.1.0-macos-arm64
gfc-gui-v0.1.0-macos-arm64/bin/GenericFlowCreator gfc-gui-v0.1.0-macos-arm64/share/gfc/examples
```

`gfc-cli` works the same way. Nothing else has to be installed: macOS has no Vulkan, so the archive of the node editor
brings MoltenVK along in its folder `lib`, which has to stay next to `bin`. A double click on `GenericFlowCreator` in the
Finder works, too, and opens a terminal beside the window. Shortcuts use Cmd instead of Ctrl.

To uninstall the programs, delete the unpacked folder. Settings and unsaved changes kept for recovery are in
`~/.config/GenericFlowCreator/`, logs in `~/.local/state/GenericFlowCreator/log/`.

### Linux

```bash
tar -xzf gfc-gui-v0.1.0-linux-x86_64.tar.gz
gfc-gui-v0.1.0-linux-x86_64/bin/GenericFlowCreator gfc-gui-v0.1.0-linux-x86_64/share/gfc/examples
```

To find the node editor in the applications menu, copy the archive's content to `/usr/local`:

```bash
sudo cp -r gfc-gui-v0.1.0-linux-x86_64/bin gfc-gui-v0.1.0-linux-x86_64/share /usr/local/
```

The archive of `gfc-cli` can be copied the same way; both share the examples and schemas. The files are then here:

| What | Where |
|------|-------|
| Programs | `/usr/local/bin/GenericFlowCreator`, `/usr/local/bin/gfc-cli` |
| JSON schemas | `/usr/local/share/gfc/schemas/` |
| Examples | `/usr/local/share/gfc/examples/` |
| Licences and README | `/usr/local/share/doc/gfc/` |
| Menu entry | `/usr/local/share/applications/GenericFlowCreator.desktop` |
| Icon | `/usr/local/share/icons/hicolor/scalable/apps/GenericFlowCreator.svg` |

The programs need neither the schemas nor the examples to run: the schemas are for editors such as VS Code (see
below). Installed examples belong to the administrator, so save changes to them in a folder of your own with
File > Save as.

To uninstall, delete these files:

```bash
sudo rm -r /usr/local/bin/GenericFlowCreator /usr/local/bin/gfc-cli /usr/local/share/gfc /usr/local/share/doc/gfc \
    /usr/local/share/applications/GenericFlowCreator.desktop \
    /usr/local/share/icons/hicolor/scalable/apps/GenericFlowCreator.svg
```

If only one of the two programs was installed, `rm` reports the files of the other one as missing and deletes the
rest. Settings, unsaved changes kept for recovery and logs are in your home folder and stay: delete
`~/.config/GenericFlowCreator/` and `~/.local/state/GenericFlowCreator/` to remove them, too.

If something is missing on the computer, the node editor says what. On Debian and Ubuntu, `sudo apt install
libvulkan1 mesa-vulkan-drivers` installs Vulkan for Intel and AMD; NVIDIA cards use the driver of NVIDIA. The log
is in `~/.local/state/GenericFlowCreator/log/`.

## Use the results in a script

`--format json` prints one document with exact values in SI units instead of text. This lists the failed checks of
every node (`jq` is a command-line JSON processor, not part of the dev container):

```bash
gfc-cli evaluate --format json . | jq '.flows[].nodes[] | {id, failed: [.checks[] | select(.passed | not) | .message]}'
```

The checks of the flow itself are in `.flows[].checks`. The exit code stays 0 without errors and 1 with errors. All members are described in
`schemas/gfc.report-1.schema.json`.

## Write libraries and flows in VS Code

Name the JSON schema in the first line of a file. VS Code then completes members, explains them and marks
mistakes while you type:

```json
{
  "$schema": "https://manu-kreutz.github.io/GenericFlowCreator/schemas/gfc.flow-1.schema.json",
  "format": "gfc.flow/1",
```

For a library, use `gfc.library-1.schema.json`. A relative path to a local copy works, too, as in `examples`;
releases contain the schemas in `share/gfc/schemas`. The schema checks only the structure: units, formulas and
references are checked by `gfc-cli validate`.

## GPU

The container starts on every host. Vulkan renders on the host's GPU if Mesa has a driver for it
(Intel, AMD, NVIDIA with the open driver), and otherwise in software (`llvmpipe`) on the CPU, which is
much slower. `.devcontainer/setup_gpu.sh` adds the host's GPUs on every start; the comment in
`.devcontainer/devcontainer.json` explains why. Check which device Vulkan uses:

```bash
vulkaninfo --summary | grep -E 'deviceType|deviceName'
```

A message such as `MESA: error: ... requires INTEL_FORCE_PROBE` means the container's Mesa is older
than the GPU: rebuild the container.

## Further targets

```bash
cmake --build build/gcc-debug --target tidy   # clang-tidy (through clangd, supports modules)
cmake --build --preset docs                   # this documentation -> build/gcc-debug/docs/html
tools/fuzz.sh build/gcc-fuzz 60               # run every fuzz target for 60 s
tools/check_format.sh [--fix]                 # check (or apply) clang-format and cmake-format
tools/check_docs.py src tests                 # check the function documentation (DOC-002)
pre-commit run --all-files                    # all pre-commit checks
```
