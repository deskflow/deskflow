# Deskflow fork changes

## Cross-computer file clipboard

- Fork branch: `codex/file-clipboard`
- Official upstream: [deskflow/deskflow](https://github.com/deskflow/deskflow)
- Upstream base at implementation: `554230c8fd885af8b54f1ba54bbce61f4be2f5c0`
- Added copy and paste for ordinary files and directories, including multiple selections, nested directories, and empty folders. Both endpoints and the server need the file clipboard implementation. See [configuration and usage](docs/Configuration.md#copying-files-between-computers).

### Code to review during upstream merges

- `src/lib/deskflow/IClipboard.*` adds the `Files` format at wire ID 3. Preserve the existing text, HTML, and bitmap IDs. If upstream assigns ID 3 or introduces its own file transfer, reconcile the protocol before distributing a merged build.
- `src/lib/platform/ClipboardFiles.*` implements the DFF1 bundle and temporary staging. Review path validation, symlink and junction rejection, size limits, and staging cleanup when merging related changes.
- Native adapters use Windows `CF_HDROP`, macOS `public.file-url`, and Linux URI-list or GNOME copied-files formats through X11 and the Wayland clipboard portal.
- `src/unittests/platform/ClipboardFilesTests.cpp` covers serialization, nested directories, empty directories, binary data, and malformed bundles. The macOS core build and the `ClipboardFilesTests`, `ClipboardTests`, and `ClipboardChunksTests` suites passed. Two-machine file-manager testing remains pending.

### Merge a future official release

1. Start from a clean checkout of `codex/file-clipboard`. Fetch `https://github.com/deskflow/deskflow.git` and merge the desired official release tag or upstream commit into the fork branch.
2. Resolve any overlaps in the clipboard protocol, platform adapters, CMake targets, and configuration docs. Compare any official file clipboard feature with this fork's implementation before retaining both.
3. Build the target platforms, run the three clipboard test suites, and verify copied files and folders in both directions using two machines.
4. Record the merged upstream tag or commit and verification results here, then push the branch to `salious/deskflow`.
