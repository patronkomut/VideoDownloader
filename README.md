# VideoDownloader

Windows için kurulum gerektirmeyen, tek dosyalık video programı:

- **İndirme:** YouTube ve yüzlerce siteden video, oynatma listesi ve MP3 indirme
- **Kitaplık:** İndirilen ve kaydedilen videoların listesi
- **Ekran kaydı:** Oyun ve masaüstü kaydı, anlık tekrar (F8)
- **Editör:** Çoklu iz, geçişler, efektler, anahtar kare, yeşil ekran, otomatik altyazı
- **Oynatıcı:** Ekran kartıyla görüntü netleştirme (NVIDIA RTX)
- **14 dil:** Türkçe, English, Deutsch, Français, Español, Português, Italiano, Nederlands, Русский, العربية, हिन्दी, 中文, 日本語, 한국어 (Windows diline göre kendiliğinden seçilir, üstteki dünya simgesinden değiştirilir)

## İndir

**[VideoDownloader.exe'yi indir](https://github.com/patronkomut/VideoDownloader/raw/main/VideoDownloader.exe)** (yaklaşık 3 MB)

Kurulum yok: indirdiğin dosyayı çift tıklayıp açman yeterli. İlk açılışta program, video araçlarını
(yaklaşık 140 MB) bu sayfadan bir kez indirir; ilerleme pencerenin altındaki durum çubuğunda görünür.

Program dijital olarak imzalanmadığı için Windows uyarı gösterebilir:

- Edge "yaygın olarak indirilmez" derse: dosyanın yanındaki **⋯ → Sakla → Yine de sakla**
- "Windows bilgisayarınızı korudu" çıkarsa: **Ek bilgi → Yine de çalıştır**

Program yeni sürümleri kendisi denetler ve günceller. Güncelleme dosyaları bu depodaki `guncelleme/` klasöründedir
(yalnızca ~3 MB'lık program dosyası iner, araçlar bilgisayardaki kopyadan kullanılır).

**Hata raporları:** Program çökerse, donarsa ya da bir işlem hata verirse sana sorar ve izin verirsen geliştiriciye
teknik bir rapor gönderir (program sürümü, Windows ve ekran kartı bilgisi, hata anındaki program durumu). Videoların ve
kişisel dosyaların gönderilmez. Seçimini **Seçenekler → Hata raporları** menüsünden değiştirebilirsin.

## English

VideoDownloader is a free, portable Windows app (no installation): download videos, playlists and MP3s from YouTube and hundreds of sites, record your screen and games (instant replay with F8), edit videos (multi-track, transitions, keyframes, green screen, auto subtitles) and watch them with NVIDIA RTX sharpening.

**[Download VideoDownloader.exe](https://github.com/patronkomut/VideoDownloader/raw/main/VideoDownloader.exe)** (about 3 MB). On first start it downloads its video tools (about 140 MB) once. The program picks your Windows language automatically; change it with the globe button at the top. Available in 14 languages.

The file is not digitally signed, so Windows may warn you: in Edge choose **⋯ → Keep → Keep anyway**; on "Windows protected your PC" choose **More info → Run anyway**. The program updates itself.

**Error reports:** if the program crashes, freezes or an operation fails, it asks you before sending a technical report to the developer (program version, Windows and graphics card details, the program's state at the time of the error). Your videos and personal files are never sent. Change this under **Options → Error reports**.

## Kullanılan açık kaynak bileşenler

Program aşağıdaki açık kaynak araçları içerir; her biri kendi lisansıyla dağıtılır:

- [yt-dlp](https://github.com/yt-dlp/yt-dlp) (Unlicense)
- [FFmpeg](https://ffmpeg.org) (GPL / LGPL), kaynak kodu: https://ffmpeg.org/download.html
- [mpv / libmpv](https://mpv.io) (GPL / LGPL), kaynak kodu: https://github.com/mpv-player/mpv
- [MLT Framework](https://www.mltframework.org) ve [Shotcut](https://shotcut.org) (GPL / LGPL), ilk kullanımda indirilir
- [whisper.cpp](https://github.com/ggerganov/whisper.cpp) (MIT), ilk kullanımda indirilir
- [Real-ESRGAN ncnn Vulkan](https://github.com/xinntao/Real-ESRGAN-ncnn-vulkan) (BSD-3), ilk kullanımda indirilir
- [Deno](https://deno.com) (MIT), ilk kullanımda indirilir
- [SQLite](https://sqlite.org) (kamu malı)
