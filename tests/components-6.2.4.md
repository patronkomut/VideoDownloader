# VideoDownloader 6.2.4 component review

The [release inventory](inventory-6.2.4.json) records SHA-256 for the portable application, the loader and every executable or DLL in the tool archive. The archive is unchanged from 6.2.3. The application is unsigned. Hashes identify the bytes under test. They cannot establish trust in a publisher.

| Component | Evidence checked | Remaining limits |
|---|---|---|
| SQLite 3.54.1 | Recreated the amalgamation from the [official source archive](https://www.sqlite.org/2026/sqlite-src-3540100.zip) with the update-limit parser option. The resulting C file exactly matched the repository. The header matched the [official amalgamation](https://www.sqlite.org/2026/sqlite-amalgamation-3540100.zip). | The repository uses SQLite to read a local copy of an external media catalog. No claim of a complete SQLite code audit. |
| yt-dlp 2026.12.06 | The binary matched the [official Windows SHA-256](https://github.com/yt-dlp/yt-dlp/releases/download/2026.12.06/SHA2-256SUMS). Reviewed [security advisories](https://github.com/yt-dlp/yt-dlp/security/advisories), including GHSA-6v4j-43gg-vj32. | A user-initiated yt-dlp update can change the installed binary. |
| WebView2 1.0.4370.26 | The x64 loader and generated header matched the [Microsoft NuGet package](https://www.nuget.org/packages/Microsoft.Web.WebView2/1.0.4370.26). | The browser runtime is supplied by the operating environment. |
| mpv | The packaged DLL identifies itself as v0.41.0-60-g85bf9f4ff. Compared the bundled header against [the matching revision](https://github.com/mpv-player/mpv/blob/85bf9f4ff/include/mpv/client.h) and upstream master. The header declares API 2.7, the older revision 2.5. The function declarations used by this program agree. Reviewed [the project advisory list](https://github.com/mpv-player/mpv/security/advisories). | The DLL contains its own FFmpeg build. Neither the DLL nor its embedded libraries were independently rebuilt. |
| FFmpeg | The executable identifies build N-129784-gdbae3e20a8-20261210. Reviewed the [upstream security list](https://ffmpeg.org/security.html). | A development build cannot be classified reliably by a stable release number. The inventory covers local integrity only. |
| Deno 2.9.9 | Compared the pinned archive hash in deno.c with the [publisher checksum](https://github.com/denoland/deno/releases/download/v2.9.9/deno-x86_64-pc-windows-msvc.zip.sha256sum). | Optional download. This check does not cover other runtime downloads such as Shotcut or speech and upscaling models. |

## Reproducing the SQLite comparison

The source ZIP used for this check had SHA-256 `387e7f6cad4797b17848c07d453dc6606917bb356a6cfe5a3abafd38c240c71b`. In a clean extracted source directory run the following commands.

```sh
./configure --update-limit
make sqlite3.c
sha256sum sqlite3.c
```

The expected digest is `75a4760a7b9727a4c4c877aec92eacf39e52a8f2921ce00bd33be6d3a8e8e254`. The parser flag explains why the default amalgamation has different generated tables.
