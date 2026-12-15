# VideoDownloader reliability checks

Run commands from the repository root. Keep the published binaries unchanged while testing development branches.

## Local checks

Use Python 3, a C11 compiler named `cc`, and the Zig Python package for the Windows builds.

```sh
set -e
for test in tests/test_*.py; do python3 "$test"; done
python3 i18n/dil_uret.py --strict
python3 tools/release_inventory.py
sh src/derle.sh test
sh src/derle.sh
```

The second build replaces the local test executable with the production configuration. The test configuration accepts test commands and must never be distributed. The release checks compare the repository binaries and manifest. They do not certify a new build.

The portable tests cover timeline limits, stream-copy eligibility, project saves, recording recovery, cancellation, overlapping tracks, PCM decoding, HTTP ranges, deferred checks, update consent, release metadata and packaging failures. They use fixtures and selected production C functions. For address and undefined behavior checks on Linux, run `VD_SANITIZE=1 python3 tests/test_media.py` with a compatible compiler.

## Windows checks

Run `python tests/windows_smoke.py` on Windows with Clang and the Windows SDK. On other systems the script only cross-compiles. The Windows workflow runs a small harness for actual process creation, cancellation, pipe isolation and UTF-16 playlist files. The harness does not launch the full desktop app.

The separate [release workflow](../.github/workflows/release-checks.yml) runs a full test build in a disposable Windows profile. It extracts the bundled tools, downloads a generated five-second video from a local HTTP server, opens the player, exercises project handling and exports, and records the virtual desktop with a pause. It does not collect desktop recordings as artifacts.

For the upgrade check it reads the candidate manifest and application from the public update host at the tested commit. It compares both files with the checkout before staging the update for the preceding release executable, selected from reachable version tags. The test verifies that the production application starts at the expected path, retains settings and clears the pending flag. It does not change the previous executable's built-in update URL or exercise its daily timer. The Linux job checks the inventory, translations and portable tests, including sanitized media helpers.

For each release, run `python3 tools/release_inventory.py` against the finished binaries and store its JSON in `tests/inventory-X.Y.Z.json` using the version from `guncelleme/surum.txt`. Keep earlier inventories for upgrade tests. Use `python3 tests/release_versions.py` in a clone with release tags to check the selected versions.

The recovery scenario removes a source from a two-clip project, checks the remaining trim and effect, then reconnects the file and verifies both clips return. The production executable also opens and closes with missing media, a malformed project and an intact autosave. The publication job depends on these checks. Run them on a `reliability/release-*` branch before updating main, since installed clients read the main branch directly.

## Additional manual coverage

- During a download, open the library delete dialog for a disposable file. Trigger a refresh by adding another file. Confirm that only the original selection goes to the Recycle Bin.
- Record desktop and microphone audio, pause, resume and stop. Check each source and synchronization. Repeat with an unavailable audio device and inspect the error.
- Open a valid project and then a damaged copy with a missing media path. Check the timeline and media list. Export overlapping titles and verify playback, audio and duration.
- Cancel a lossless export. Confirm that the worker exits and another export can start. Repeat with limited disk space and confirm the previous project remains readable.
- Exercise first launch, an interrupted tool download, and an update in a disposable Windows profile. Verify the application reports failures with Windows protection enabled.
