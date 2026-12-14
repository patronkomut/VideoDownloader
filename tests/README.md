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

The portable tests cover project saves, recording recovery, cancellation, overlapping tracks, PCM decoding, HTTP ranges, update consent, release metadata and packaging failures. They use fixtures and selected production C functions. For address and undefined behavior checks on Linux, run `VD_SANITIZE=1 python3 tests/test_media.py` with a compatible compiler.

## Windows checks

Run `python tests/windows_smoke.py` on Windows with Clang and the Windows SDK. On other systems the script only cross-compiles. The Windows workflow runs a small harness for actual process creation, cancellation, pipe isolation and UTF-16 playlist files. The harness does not launch the full desktop app.

## Manual coverage before publishing

- During a download, open the library delete dialog for a disposable file. Trigger a refresh by adding another file. Confirm that only the original selection goes to the Recycle Bin.
- Record desktop and microphone audio, pause, resume and stop. Check each source and synchronization. Repeat with an unavailable audio device and inspect the error.
- Open a valid project and then a damaged copy with a missing media path. Check the timeline and media list. Export overlapping titles and verify playback, audio and duration.
- Cancel a lossless export. Confirm that the worker exits and another export can start. Repeat with limited disk space and confirm the previous project remains readable.
- Exercise first launch, an interrupted tool download, and an update in a disposable Windows profile. Verify the application reports failures with Windows protection enabled.
