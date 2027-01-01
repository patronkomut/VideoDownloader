# VideoDownloader

[![VideoDownloader.exe downloads across all GitHub releases](https://img.shields.io/github/downloads/patronkomut/VideoDownloader/VideoDownloader.exe/total?label=EXE%20downloads&color=16803c)](https://github.com/patronkomut/VideoDownloader/releases)

**A free, portable all-in-one video app for Windows.** Download, record, edit and watch videos in one program. There is no installer: a single `.exe` file and nothing else.

| Download | Record | Edit | Watch |
|---|---|---|---|
| Videos, playlists and MP3s from YouTube and 1,800+ sites | Screen and game recording with hardware encoding, instant replay (F8) | Multi-track editor with transitions, keyframes, green screen and auto subtitles | Player with NVIDIA RTX AI sharpening and AI 4K upscaling |

Available in 14 languages: English, Türkçe, Deutsch, Français, Español, Português, Italiano, Nederlands, Русский, العربية, हिन्दी, 中文, 日本語, 한국어.

---

## 6.7.2

**Library**

- **Paste a link inside a playlist to download into it.** While a playlist is open, **Paste link** (or Ctrl+V) saves the video in that playlist. The bar at the top names the playlist, and the download shows in its list. Another folder can still be chosen in the same menu.
- A song moved to the video folder no longer disappears from the library.
- Moving a file into the folder it is already in no longer renames it to "name (2)".
- Names with **&** are shown correctly in menus.
- A manual order is kept when a video is compressed into another format, and a file waiting to be compressed can be renamed or moved.

**Editor and 4K upscaling**

- Videos shot upright on a phone are treated as upright in the editor, in 4K upscaling and in copies for sharing.
- Effects added from **Add effect** also work when the professional engine is not installed.
- A song with cover art is no longer added to the timeline as a video.
- The preview returns to the right place after duplicating music, text or a layer, and a message appears when no more clips fit.

**Recording**

- Instant replay no longer restarts every three seconds when capture keeps failing. It waits longer each time and switches to the classic capture method. F8 now says when nothing could be saved.

## 6.7.1

- **Open as many tabs in the player as you want.** The limit of 10 is gone. When the tabs no longer fit, two arrows appear next to **+**, and the mouse wheel scrolls the tab bar.
- **Every click on + now adds a tab.** If a library tab was already open, + only went back to that tab, so it looked as if no more than two tabs could be opened. Each library tab keeps its own search, filter and open playlist.

## 6.7.0

This version makes the program simpler to look at and to use. No feature was removed.

**Settings page**

- **All settings are in one place.** The new Settings tab has five pages: General, Download, Sites and sign-in, Screen recorder, and Updates and support. Each row holds one setting with a short explanation. It replaces the long Options menu and the separate language button.
- The page says plainly which version is installed. The old menu showed the installed version next to "Check for updates", which looked like a new version waiting.

**Simpler menus**

- **Download bar:** Quality, Type, Subtitles and Save to. Audio only (MP3) is now chosen under Quality. Catching a video from a page and signing in are behind the ••• button.
- **Library:** the right-click menu is shorter. Related commands are grouped under "Convert and share", "Source page" and "Change order".
- **Screen recorder:** instant replay is a visible switch, and the F9, F10 and F8 keys are shown below the cards. File format and other rarely changed options moved to Settings.
- **Editor:** the export menu shows the common choices first and keeps H.265, AV1, GIF and MP3 under "Other formats".
- **Images:** buttons that need a selected image appear only when one is selected.
- Menus and scroll bars follow the dark look of the program on Windows 10 version 1903 and later.

**Also changed**

- Turning on instant replay shows the switch as on at once, while the recording method is still being tested.
- The guide follows the new layout, and all new text is translated into the 14 languages.

## 6.6.1

**Recording**

- **Sound and picture now start together.** Windows delivers the first frames of a screen capture late, and the recording used them to decide where the sound begins, so sound ran about 0.13 seconds ahead of the picture. Those first frames are now skipped.
- Sound is placed by the time Windows stamps on it instead of by the moment it arrives. Silence, changing headphones and long recordings no longer move the sound against the picture.
- Changing the default microphone during a recording is followed too, and a recording started without any sound device picks up the sound when one is connected.
- 5.1 and 7.1 sound keeps the centre channel, so speech is no longer missing from the recording.
- Instant replay on cards that record in AV1 saved a file with sound but no picture. It has both now.
- A recording left unfinished by a crash or a power cut is saved to the recordings folder at the next start.
- The screen no longer switches off during a recording.

**Editor**

- **The Export button works.** It did nothing when clicked, because the screen recorder used the same internal number.

## 6.6.0

**Updating**

- **One question, then everything happens by itself.** The app asks once, shows the download percentage, closes and reopens in the new version. Before, it downloaded silently, asked a second time, and often had to be closed and opened two or three times.
- A new version is found within minutes of its release. The version information and the program file are now read from the same fixed address, so a half-refreshed copy can no longer be reported as "up to date" or "damaged".
- Updates are checked at startup and every three hours while the app is open, instead of once a day. A version you decline is not offered again until the next day. An interrupted download continues at the next start without asking again.
- If a recording, download or export is running, the switch waits and is offered when it ends.
- Opening the app while the old copy is still closing now waits for it instead of doing nothing. A forgotten older copy is asked to close first.
- The question waits while you are watching a video. An open player closes with the update, so videos no longer play in the old version's player. Desktop and taskbar shortcuts follow the new file even when the old one cannot be deleted yet.

**Downloads and library**

- Videos with very long titles no longer fail because of the 260 character path limit, and a `|` in a title no longer breaks the speed and time display.
- One damaged entry no longer discards the whole saved download queue.
- Files on a disconnected drive keep their source, order and thumbnail. Files that change while being read are read again.
- The download engine gets enough time to update on a slow connection.
- Folder names outside the system's own alphabet are saved correctly in the settings.

**Recording**

- Sound stays in sync after silence. Windows sends no sound data while nothing plays, and the next sound used to start slightly early.
- Plugging in or removing headphones during a recording no longer ends the sound: recording continues on the new device.
- The window no longer freezes while the best recording method is being tested, and temporary folders are removed after saving.

**Player**

- A file that cannot be opened now shows a message instead of a black picture. On-screen messages follow the app language.
- Leaving the volume box no longer turns the sound back on.

**Editor**

- Trimming a reversed clip now cuts the edge you drag. Freezing a frame keeps the movement and keyframes of the clip around it.
- Sliders no longer jump to 1 when you want 0 or a short photo duration. Clicking into a number box and out again no longer changes the value.
- Deleting a clip or undoing while dragging it is safe. Failed exports no longer leave a partial file in the library.
- The professional engine is recognised right after it is installed, without a restart.

## 6.5.2

- **The + button now opens your library inside the player**, in a new tab, like a new tab in a browser. Search, filter, open a playlist and double-click a video: it plays in that tab while the other tabs keep playing. The separate window no longer comes to the front, and it also works when the main program is closed. **Ctrl+T** does the same and **Esc** closes the library tab.
- Fixed two videos opened at the same moment sometimes ending up in a single tab.

## 6.5.1

- **The + button in the player opens the library.** Double-click a video or a playlist there and it opens in a new tab, while the tabs that are already playing keep playing. **Ctrl+T** does the same. **Choose a file from this computer...** opens a file that is not in the library, and **Cancel** or Esc returns to the player. If the main program is closed, + starts it.
- Fixed a new tab sometimes starting with the first video in the list instead of the one you chose.

## 6.5.0

- **Tabs in the player.** Play several videos or songs at the same time, such as music next to a lesson. In the library, right-click a video or playlist and choose **Play in new tab** (or middle-click, Ctrl+double-click or Ctrl+Enter). The **+** button in the player opens your library in a new tab. There is no limit on the number of tabs.
- Each tab keeps its own playlist, position, volume, speed, loop and subtitles. Tabs in the background keep playing. The icon on a tab mutes only that tab.
- Shortcuts: **Ctrl+Tab** and **Ctrl+Shift+Tab** switch tabs, **Ctrl+1** to **Ctrl+9** go to a tab, **Ctrl+T** opens one and **Ctrl+W** or a middle-click closes it. They also work in full screen.
- A plain double-click in the library still replaces the video in the current tab.
- Deleting, moving or renaming a file closes only the tabs that use it instead of the whole player.
- Opening two videos in quick succession no longer starts two player windows.

## 6.4.0

- **Screenshots.** Open Screen recording or Images and choose Screenshot. Capture the entire desktop, a selected area or a full web page as a PNG. During recording, the camera on the floating panel saves a desktop screenshot without stopping the video. For a page, paste its URL into the built-in WebView2 window, select Go, then Save full page. Scroll once to load deferred content. One snapshot includes the document beyond the screen. Nested scroll areas and infinite feeds can only show content the page renders. Very large pages scale down to a target of 48 megapixels and 32,000 pixels per edge. Extreme sizes can fail.
- **Images.** Choose New album, then Add photos or drop files into the window. Importing from Screenshots places photos in Imports. Each album is a folder under Videos/VideoDownloader/Images (Görseller on Turkish installations). Originals stay in place. Duplicate names get numbered copies. Right-click to copy between albums or use **Save image as** (Ctrl+S) for a byte-for-byte copy. Double-click to expand, drag or scroll to move, Ctrl+wheel to zoom, arrows to browse, Esc to return and F5 to refresh.
- **Image support.** PNG, JPG, BMP, GIF, TIFF and WebP use Windows Imaging Component. WebP requires the corresponding Windows codec. Previews show the first frame. Images are limited to 64 megapixels and 32,760 pixels on either edge.
- **Queue recovery.** Pending items return paused. Press Resume to restart them. Continuing at the previous byte depends on the server and partial files. Browser captures require selecting the stream again. Windows DPAPI protects the queue in the local user profile. The queue stores the source page for captures and omits session cookies.
- **Options.** Choose Dark, Midnight blue or High contrast. Under Toolbar, hide individual controls and restore them with Show all. Hidden settings still apply to downloads.
- **Reliability.** Site checks no longer depend on access to YouTube. AI upscaling adjusts the frame batch to available memory and disk space and retries failed batches once with smaller GPU tiles.
- **Release fixes.** Browser captures keep their source page across multiple restarts. If a queue is damaged, the app preserves separate backups. YouTube playlist detection now checks the actual list parameter, regardless of its position. Pasting text with multiple links selects the first web address. Photos with names starting with a dot remain visible after import. JPEG and TIFF copies can use either standard filename extension without re-encoding.

## 6.3.0

- **Rename** videos and playlists from the right-click menu or with **F2**. Subtitle files with the same name are renamed with the video.
- **Your own order**: drag and drop videos and playlists, or use **Alt+↑ / Alt+↓** and the **Change order** menu. The order is saved per tab and per playlist and stays after restarts (**Sort → Manual**). Drop videos onto a playlist to move them into it.
- **Thumbnails and covers**: pick an image from your computer or a moment from the video as a video's thumbnail, and set a playlist cover from an image or from one of its videos.
- **Download straight into a playlist**: choose a playlist (or create one) in the **Save to** menu, or right-click a playlist and download the copied link into it.
- **More sites**: when a site is not recognized automatically, VideoDownloader opens the page in its built-in browser; play the video there (confirm the age check or sign in if asked) and it captures the stream and downloads it with the same session. Clearer messages for age-restricted and blocked pages.
- **Subtitles in the player**: the subtitle button now lists the video's subtitle tracks. If there are none, it says why, and lets you load an `.srt`/`.vtt`/`.ass` file or download subtitles from the video's site. Before, it silently did nothing when the video had no subtitles. Downloads that could not fetch subtitles now say so instead of finishing silently.

## 6.2.9

- Updating from 6.2.3 or older now moves the old `VideoDownloader.exe` to the Recycle Bin, as updates from newer versions already did. Before, the old file stayed next to the new one, so opening it again from the same folder or from a shortcut started the old version and downloaded the update once more.
- Desktop shortcuts that opened the replaced file now open the new version instead of breaking. Only shortcuts pointing exactly to that file are changed.
- Other files in the folder, including older versions you kept on purpose, are never touched.

## 6.2.8

- If the editor's startup project cannot be opened completely (for example because a source video was deleted or moved), VideoDownloader now copies the original once to a `Recovery-*.vdproje` file in **Videos → VideoDownloader → Edited** (or **Düzenlenenler**), keeps the available clips and continues saving your edits automatically. When the files are back, open that copy with **Project → Open project...**. In 6.2.6 and 6.2.7 the warning came back on every start, later edits were not restored and each session created another recovery file.
- Closing the program during a recording no longer shows a "Not responding" window while the recording file is being finished, and no longer reports a false freeze. If the file cannot be finished, the program stays open and shows the warning.
- Update notes longer than the dialog allows are shortened instead of showing unreadable characters.

## 6.2.7

- Opening or starting a project clears undo and redo history. If opening fails, the current project and both history stacks stay intact. Subtitles from an earlier project can no longer appear in the new one.
- Duplicating or pasting a clip at the track limit leaves the project unchanged. Exports use the timeline as it was when you started the export. Clips with effects or keyframes require rendering to preserve the edits.
- Cancelling the recording save dialog pauses the recording and keeps the captured parts. Press **F9** to save again or **F10** to continue.
- Manual update checks work during the first minute. Automatic checks wait while the app is hidden or busy and still ask before downloading.

## 6.2.6

- If media is unavailable or the startup project cannot be read, the editor protects the original autosave. Look for a separate `Recovery-*.vdproje` file in **Videos → VideoDownloader → Edited** (or **Düzenlenenler**). To restore skipped clips, reconnect the drive or restore the files to their original paths and reopen the original project. For the automatic project, restart the app.
- When a project opens with missing media, use a new name to save the available clips. Keep the original until all media is back.
- The download engine checks the automatic update preference again after its startup delay.
- The GitHub release workflow now requires the Windows upgrade and recovery tests, packaging checks and translation checks to pass before publishing a portable download.

## 6.2.5

- The download engine (yt-dlp) is updated automatically again, once a day, while **Options → Check for updates automatically** is on. In 6.2.4 it was only updated by hand, so YouTube downloads could stop working after a few weeks. The manual **Check for and install yt-dlp updates** command is still there.
- An editor project whose source video was deleted, moved or renamed opens again: only the clips of the missing file are left out. In 6.2.4 the whole timeline failed to load and the next autosave could replace it.
- Pausing and resuming a recording quickly no longer shows a false "Could not write the file." warning after the recording was saved, and the temporary recording parts are cleaned up.
- The YouTube helper (Deno) is checked once per session instead of before every download, and the unused copy left by 6.2.3 and earlier (about 100 MB) is removed.

## 6.2.4

- Recordings keep recoverable segments if merging fails. Saving a project now protects the previous copy against incomplete writes.
- Library deletion follows the files you confirmed even if the list refreshes. The player rejects incomplete playlists.
- Concurrent downloads, recordings and exports use independent communication channels. Cancelling one task no longer leaves other tasks waiting on its output.
- Updates ask for confirmation before downloading the next app version. The Windows executable is unsigned.

## 6.2.3

- Antivirus-friendlier: the program never starts PowerShell any more (ZIP files are extracted with Windows' own ZIP support), and updates download directly next to the program instead of into the Temp folder. The file properties now show the publisher and the project page.

## 6.2.2

- If Windows Smart App Control blocks one of the bundled open-source tools (they are not digitally signed), Windows no longer shows a "Bad Image" error box. The program reports that Windows blocked a component.

## 6.2.1

- Minimize the main window to keep working in the Windows notification area. Click the VideoDownloader icon to restore the window or right-click for Show and Close. Windows may place the icon under **Show hidden icons**. The window’s X button still exits.
- Project saves use a temporary file in the destination directory. Failed writes no longer replace the previous project or report success.
- Failed downloads stay available for retry, including when the downloader exits unsuccessfully without an error message. SponsorBlock and compatibility settings persist after restart.
- Saved sign-ins use Windows DPAPI. The downloader uses a temporary cookie file per job. Normal completion removes it, and the next launch checks for leftovers after an interruption. Importing a file does not protect or remove your original copy.

## Contents

- [Download and first start](#download-and-first-start)
- [Features](#features)
  - [Downloading](#downloading)
  - [Library](#library)
  - [Player](#player)
  - [Screen and game recording](#screen-and-game-recording)
  - [Editor](#editor)
  - [Compression, sharing and AI upscaling](#compression-sharing-and-ai-upscaling)
- [Keyboard shortcuts](#keyboard-shortcuts)
- [Where are my files?](#where-are-my-files)
- [Updates](#updates)
- [Error reports and privacy](#error-reports-and-privacy)
- [System requirements](#system-requirements)
- [Troubleshooting and FAQ](#troubleshooting-and-faq)
- [Source code and building](#source-code-and-building)
- [Responsible use](#responsible-use)
- [Open-source components](#open-source-components)

---

## Download and first start

**[⬇ Download VideoDownloader.exe](https://github.com/patronkomut/VideoDownloader/releases/latest/download/VideoDownloader.exe)** (about 3 MB)

The counter tracks downloads of `VideoDownloader.exe` from GitHub Releases starting with v6.2.3. Repeat downloads count. Earlier direct downloads and in-app updates are excluded.

1. Download the file and double-click it. Nothing is installed.
2. On first start the program downloads its video tools once (about 140 MB: yt-dlp, FFmpeg, mpv). Progress is shown in the status bar at the bottom of the window. Later starts are instant.
3. The program picks your Windows language automatically. Change it any time with the **globe button** at the top right.
4. A Start menu shortcut is added for you.

**Windows security.** If a component is blocked, keep protection enabled. Record the file name, exact detection name and version. Report suspected false positives to the security provider for review.

---

## Features

### Downloading

Copy a video link in your browser and press **Paste link** (or **Ctrl+V**) on the Library tab. The download starts right away.

- **1,800+ sites:** YouTube, Instagram, TikTok, X (Twitter), Facebook, Twitch, Vimeo, Dailymotion, Reddit and many more (powered by yt-dlp). On unlisted sites the program still tries to find the video on the page.
- **Whole playlists and channels** or just the single video. Playlists get their own folder and keep their original order.
- **Format:** video (MP4) or audio only (MP3, high quality).
- **Quality:** "Best" picks the highest resolution and frame rate (60 fps when available) and prefers the codec that gives the same picture at the smallest size. Or cap it at 1080p, 720p and so on.
- **Video format choice:**
  - **Automatic:** smallest file (AV1) if this PC can play it, otherwise H.264.
  - **Opens on every computer:** H.264 + AAC. Use this for videos you will send to other people.
  - **Always smallest:** AV1.
- **Subtitles** in your language, in English, or both.
- **Up to 4 downloads at once.** Pause, resume and cancel. Unfinished downloads continue later from where they stopped.
- **Sign-in videos:** browser session lookup is off by default. Enable it under **Settings → Sites and sign-in** to try Firefox, Edge and Chrome. There is also a built-in sign-in window. You can load a `cookies.txt` file too, and "Forget saved sign-ins" removes them again.
- **SponsorBlock:** optionally cut sponsor and ad segments out of YouTube videos.
- **Metadata and chapters** are embedded in the file.

### Library

Everything you download, record and edit appears in one list.

- **Tabs:** All, Video, Audio, Playlists, Recordings, Edited.
- **Instant search** and sorting by date, name, size or length.
- **Right-click a video** (or press ⋮) to play, add to editor, compress, save for sharing, upscale to 4K, show in folder, copy link, move to a playlist, rename or delete.
- **Multi-select** with Ctrl / Shift, **Ctrl+A** for all. Enter plays the selection, Delete removes it.
- **Your own playlists:** create an empty list and move videos into it.
- Videos and playlists downloaded earlier with 4K Video Downloader+ are listed automatically, so there is no need to download them again.

### Player

The player runs in its own window. A video keeps playing even if you close the main program.

- Hardware-accelerated playback of every common format (H.264, H.265/HEVC, AV1, VP9 and more).
- **Speed from 0.05× to 16×** with natural-sounding pitch. Use the preset buttons or type any value such as `2.63`.
- **Volume up to 150%.**
- **Loop** the video or the whole list. **Subtitles** on and off with V.
- **AI sharpening on NVIDIA RTX cards** (RTX Video Super Resolution). On other cards a GPU sharpening filter is used.
- The control panel hides after 2.5 seconds without mouse movement.

### Screen and game recording

A screen recorder in the style of Bandicam, built for games.

- **Sources:** full screen (choose the monitor), a single window, or an area you draw with the mouse.
- **Hardware encoding** on NVIDIA (NVENC), Intel (Quick Sync) and AMD (AMF), with AV1 → HEVC → H.264 picked automatically. The result is smooth 60 fps with small files. The best method for your PC is chosen on the first recording.
- **Game capture** with Windows Graphics Capture (the method OBS uses). Switching to full screen, changing resolution or toggling HDR does not stop the recording.
- **Audio:** computer sound and microphone, each switched on separately.
- **Quality presets** (Low 720p / Medium / High / Very high) and 30 or 60 fps.
- **F9** start / stop and **F10** pause / resume. Both work while the program is minimized.
- **Instant replay:** keeps the last moments in memory. Press **F8** to save the last 30 seconds as a clip.
- A small overlay shows the recording time and file size.

> Tip: set your game's display mode to **Borderless window** for the best results. In GTA V: Settings → Graphics → Screen Type → Borderless window.

### Editor

A built-in editor in the style of Camtasia, with four tracks: **Text**, **Overlay** (logo, image, small video), **Video** and **Music**.

- Drag, trim, split, copy, duplicate, detach audio, freeze frame.
- **Transitions**, fades, speed, volume, color adjustments, cropping, position and size.
- **Text** with fonts, colors and animations.
- **Keyframe motion:** custom zoom and pan from start to end of a clip.
- **Green screen:** remove the background of an overlay.
- **Automatic subtitles:** speech is turned into subtitles on your own PC with whisper.cpp. Nothing is uploaded.
- **Undo / redo**, markers and saving projects to continue later.
- **Export:** MP4 (720p, 1080p, 4K), H.265 (half the size), AV1, GIF or MP3 only. The graphics card is used when available, which makes export much faster.
- **Lossless and instant:** cuts without effects are saved in seconds with no quality loss.
- **Professional editor:** one click sends your project to the free [Shotcut](https://shotcut.org) editor (downloaded on first use) for unlimited tracks and hundreds of effects.

### Compression, sharing and AI upscaling

- **Compress (AV1):** shrinks inefficiently compressed videos, often to about half their size, in the background. Files that are already efficient are left untouched. This can run automatically after downloads and recordings.
- **Save for sharing:** makes an H.264/AAC MP4 copy that plays on any PC or phone without extra codecs, and puts it on the clipboard ready to paste into a chat.
- **Upscale to 4K (AI):** enlarges low-resolution videos with Real-ESRGAN on your graphics card (Vulkan).

---

## Keyboard shortcuts

**Anywhere**

| Key | Action |
|---|---|
| Ctrl+V | Paste a link and start downloading |
| F9 | Start / stop screen recording |
| F10 | Pause / resume recording |
| F8 | Save the last 30 seconds (instant replay) |

**Player**

| Key | Action |
|---|---|
| Space | Play / pause |
| ← / → | Back / forward 10 s (60 s with Shift) |
| ↑ / ↓ | Volume up / down |
| [ / ] or - / + | Slower / faster |
| Backspace | Reset speed to 1× |
| F · Esc | Full screen · exit full screen |
| N · P | Next · previous video |
| M · R · L · V | Mute · loop · show list · subtitles |

**Editor**

| Key | Action |
|---|---|
| S · T · M | Split at the playhead · add text · add marker |
| Delete | Delete the selected clip |
| Ctrl+Z · Ctrl+Y | Undo · redo |
| Ctrl+C · Ctrl+V · Ctrl+D | Copy · paste · duplicate |
| Ctrl+S | Save project |
| ← / → | 1 s (5 s with Shift, 1 frame with Ctrl) |
| , · . | One frame back · forward |
| Home · End · Z | Go to start · go to end · fit the whole project |
| Ctrl + mouse wheel | Zoom the timeline |

---

## Where are my files?

| What | Folder |
|---|---|
| Downloaded videos | `Videos\VideoDownloader\Videos` |
| Downloaded audio (MP3) | `Videos\VideoDownloader\Audio` |
| Playlists | `Videos\VideoDownloader\Playlists` |
| Screen recordings | `Videos\VideoDownloader\Recordings` (can be changed) |
| Editor output | `Videos\VideoDownloader\Edited` |
| Settings and tools | `%LOCALAPPDATA%\VideoDownloader` |

On Turkish systems the folder names are Turkish (Videolar, Ses, Kayıtlar, Oynatma Listeleri, Düzenlenenler).

**To remove the program**, delete the `.exe` file and the `%LOCALAPPDATA%\VideoDownloader` folder. Your videos stay where they are.

---

## Updates

Automatic checks read version information shortly after the program starts and every three hours while it is open. VideoDownloader asks once before downloading a new executable, then restarts in the new version by itself. It checks the published SHA-256 and checks the file again before launching it. A matching digest does not authenticate the publisher. Use **Settings → Updates and support → Check for new version** for a manual check. The latest version number comes from the GitHub API, and both update files are read from that exact revision.

The download engine (yt-dlp) needs frequent updates because sites such as YouTube change often. While **Settings → Updates and support → Check for updates automatically** is on, it is updated once a day, shortly after the program starts and only when no download is running. You can also update it there at any time, under **Download tool (yt-dlp)**.

Update files live in the [`guncelleme/`](guncelleme) folder of this repository.

---

## Error reports and privacy

- The program contains **no ads, no tracking and no analytics**.
- When the program **crashes, freezes** for more than 12 seconds, or an operation such as recording or export **fails**, it **asks you** before sending a technical error report to the developer. Click "What's in the report?" to see exactly what would be sent.
- A report contains: program version, Windows version, graphics card name, the program's language, the status-bar text and the error location. For crashes and freezes it also includes a small snapshot of the program's memory (minidump), which may contain file names or video links. **Your videos and personal files are never sent.**
- A random installation number (not linked to you) is used to count how many PCs see the same error.
- Reports go to [Sentry](https://sentry.io) (EU region) and are deleted after 30 days.
- Choose **Ask before sending**, **Send without asking** or **Don't send** under **Settings → Updates and support → Error reports**. Reports you decline are deleted from your PC.

---

## System requirements

- Windows 10 or 11, 64-bit
- About 400 MB of free disk space for the tools (Shotcut, the AI upscaler and speech recognition are downloaded only if you use them)
- Internet connection for downloading and on first start
- Optional: a graphics card with a hardware encoder (NVIDIA GTX 10 series or newer, Intel 7th gen or newer, AMD RX 400 or newer) for fast recording and export. NVIDIA RTX is needed for AI sharpening.

---

## Troubleshooting and FAQ

**A video I sent to a friend does not open on their PC.**
Their Windows probably lacks AV1 or HEVC support. Right-click the video → **Save for sharing**, or set **Settings → Download → Video format → Opens on every computer (H.264 + AAC)** before downloading.

**"Sign-in required" or "private video".**
Turn on **Settings → Sites and sign-in → Use my browser sign-in**, sign in to the site in Firefox, close Firefox and press **Retry**. Or use **Sign in to a site** on the same page. Chrome's newer cookie encryption cannot be read by any external program.

**A site stopped working.**
The download engine (yt-dlp) updates itself once a day. To update it right away, use **Settings → Updates and support → Download tool (yt-dlp)**, then press **Retry**.

**My antivirus complains.**
The program is not signed yet, and portable programs that download tools are sometimes flagged by mistake. You can check the file on [VirusTotal](https://www.virustotal.com).

**Recording a game shows a black screen.**
Set the game to **Borderless window** and choose the game window under **Source → A window**.

**The first start takes a while.**
The video tools (about 140 MB) are downloaded once. This needs an internet connection.

---

## Source code and building

The full source code of the program is in this repository:

| Folder | What is inside |
| --- | --- |
| [`src/`](src) | The program, written in C with the plain Win32 API (no frameworks). One `.c` file per part: `main.c` (window, tabs, startup), `download.c` (yt-dlp downloads), `library.c` and `meta.c` (library), `player.c` (libmpv player), `recorder.c` and `audio.c` (screen and game recording), `editor.c`, `engine.c`, `mltw.c` and `altyazi.c` (editor, MLT engine, auto subtitles), `shrink.c` (AV1 compression), `upscale.c` (AI upscaling), `login.c` (sign-in window), `guncelle.c` (updates), `lang.c` (languages), `hata.c` (error reports), `test.c` (test build only). |
| [`i18n/`](i18n) | Translations. `master.tsv` lists every Turkish UI text with its id, `ceviri/<language>/*.tsv` holds the translations, `dil_uret.py` checks them and generates `src/lang_data.h`. |
| [`guncelleme/`](guncelleme) | Files the built-in updater downloads (`surum.txt`, `app.exe`, and the tool package parts). |

Code comments and identifiers are mostly in Turkish.

### Building

You need Python 3 and the Zig toolchain from PyPI. No Visual Studio is needed, and you can build on Windows, Linux or macOS:

```
pip install ziglang
sh src/derle.sh          # builds src/app.exe
sh src/derle.sh test     # test build with remote test commands (-DVD_TEST)
```

On Windows, run the commands in Git Bash or WSL. The first build compiles SQLite once, which takes about a minute.

The `app.exe` you build is the small program without its tools. When it starts, it downloads the tool package (yt-dlp, FFmpeg, libmpv) from this repository, exactly like the released `VideoDownloader.exe`.

After changing or adding UI texts, run `python3 i18n/dil_uret.py`. It must report no errors and `eksik` (missing) 0 for every language.

---

## Responsible use

Download only content you own, content that is in the public domain, or content you have permission to save, and respect each site's terms of service. VideoDownloader does not bypass DRM or other copy protection and does not support piracy streaming sites.

---

## Open-source components

VideoDownloader includes or downloads the following open-source tools. Each keeps its own license:

- [yt-dlp](https://github.com/yt-dlp/yt-dlp) (Unlicense)
- [FFmpeg](https://ffmpeg.org) (GPL / LGPL), source: https://ffmpeg.org/download.html
- [mpv / libmpv](https://mpv.io) (GPL / LGPL), source: https://github.com/mpv-player/mpv
- [MLT Framework](https://www.mltframework.org) and [Shotcut](https://shotcut.org) (GPL / LGPL), downloaded on first use
- [whisper.cpp](https://github.com/ggerganov/whisper.cpp) (MIT), downloaded on first use
- [Real-ESRGAN ncnn Vulkan](https://github.com/xinntao/Real-ESRGAN-ncnn-vulkan) (BSD-3), downloaded on first use
- [Deno](https://deno.com) (MIT), downloaded on first use for YouTube
- [SQLite](https://sqlite.org) (public domain)
- [Microsoft Edge WebView2](https://developer.microsoft.com/microsoft-edge/webview2/) loader, for the sign-in window

### Staging a signed update on Windows

The current build is unsigned. Fetch tags before signing. A candidate already in the update manifest can be signed if its hash matches and the version has no local release tag. To stage a signed release, bump the version in common.h, app.rc and app.manifest, build the production EXE, and use a trusted code-signing certificate available to Windows SDK SignTool through the current user's certificate store. Never add private keys or passwords to this repository.

Run the following in a Windows terminal using your SDK path, public certificate thumbprint and timestamp provider's RFC 3161 URL.

```text
python tools/sign_release.py --signtool "<absolute path to signtool.exe>" --thumbprint "<40 hex characters>" --timestamp "<timestamp URL>" --out "<new staging directory>"
```

SignTool must sign and verify the timestamped EXE before the staging directory is created. The script uses identical signed bytes for both downloads and calculates the manifest after signing. The zero package field prevents older clients from appending bytes to the signed file. The separate tools manifest stays unchanged. Review the publisher and test both clean installation and upgrades on Windows before publishing the staged files together. Third-party tools have independent signatures. Report suspected false positives for the specific file and version to the vendor.

### Release inventory and security reports

See the [6.2.4 component review](tests/components-6.2.4.md) for upstream comparisons and limitations.

Run `python tools/release_inventory.py` to check the two published downloads, the package manifest, each split archive part, and individual packaged executables and libraries. No inspected binary is executed. The [6.2.4 inventory](tests/inventory-6.2.4.json) records file names and SHA-256 values for comparison with a security alert. A certificate table only indicates embedded metadata. Windows trust requires independent verification.

Windows staging also runs SignTool on each component and produces `inventory.json`. Review any unverified dependencies before publishing. This report covers the base package and WebView2 loader. Later component updates and optional downloads may differ. In this branch Deno uses release v2.9.9, its own directory and separate SHA-256 checks for the official archive and executable. Review upstream updates regularly and update both digests together.

For suspected incorrect detections, keep protection enabled. Identify the blocked file and product, collect the exact detection name and hash, and submit the specific public build through the vendor's developer review channel. Never include cookies, user projects or private crash dumps in a public report.
