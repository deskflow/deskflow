# Windows sign-in startup: verification

See [Start Deskflow at Windows sign-in](../Configuration.md#start-deskflow-at-windows-sign-in) for the setting, its default and portable-install instructions.

Tested commit: `6208215`, based on upstream `master` at `df2e604`. The Windows 11 x64 Release build used GCC 16.2.0, Qt 6.12.1 and the local MinGW compatibility adjustments in a separate source and build directory. Those toolchain adjustments are not part of this branch.

| Check | Result |
| --- | --- |
| Build the GUI, application language catalogs and `LoginShortcutTests` | Passed |
| Run `LoginShortcutTests` | 8 behavior tests passed; 10 Qt Test results including setup and cleanup, 0 failed, 0 skipped |
| Check the checkbox label and save-error message in the compiled catalogs | English source and all six translations verified: Simplified Chinese, Spanish, Italian, Japanese, Korean and Russian |

The tests use temporary directories instead of the account’s real Startup folder. They cover registering and removing a shortcut when the executable path contains spaces and Unicode, repeating either operation, and preserving existing shortcuts belonging to another installation. The settings-dialog tests exercise Save, Cancel, Reset, Restore Defaults, an unavailable Startup folder, and an unrelated save after an external removal.

## Run the focused test

From a configured Windows build with `BUILD_TESTS=ON`:

```powershell
cmake --build build --config Release --target LoginShortcutTests
ctest --test-dir build/src/unittests -C Release -R '^LoginShortcutTests$' --output-on-failure
```

A real Windows sign-out/sign-in cycle and an MSVC build were not tested here. To check the session boundary manually, enable the option in a test account, save, sign out and back in, and confirm Deskflow starts. Clear the option, save and repeat to confirm it stays off.
