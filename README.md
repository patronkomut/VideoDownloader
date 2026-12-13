# VideoDownloader

Windows için kurulum gerektirmeyen, tek dosyalık video programı:

- **İndirme:** YouTube ve yüzlerce siteden video, oynatma listesi ve MP3 indirme
- **Kitaplık:** İndirilen ve kaydedilen videoların listesi
- **Ekran kaydı:** Oyun ve masaüstü kaydı, anlık tekrar (F8)
- **Editör:** Çoklu iz, geçişler, efektler, anahtar kare, yeşil ekran, otomatik altyazı
- **Oynatıcı:** Ekran kartıyla görüntü netleştirme (NVIDIA RTX)

## İndir

**[VideoDownloader.exe'yi indir](https://github.com/patronkomut/VideoDownloader/raw/main/VideoDownloader.exe)** (yaklaşık 2 MB)

Kurulum yok: indirdiğin dosyayı çift tıklayıp açman yeterli. İlk açılışta program, video araçlarını
(yaklaşık 140 MB) bu sayfadan bir kez indirir; ilerleme pencerenin altındaki durum çubuğunda görünür.

Program dijital olarak imzalanmadığı için Windows uyarı gösterebilir:

- Edge "yaygın olarak indirilmez" derse: dosyanın yanındaki **⋯ → Sakla → Yine de sakla**
- "Windows bilgisayarınızı korudu" çıkarsa: **Ek bilgi → Yine de çalıştır**

Program yeni sürümleri kendisi denetler ve günceller. Güncelleme dosyaları bu depodaki `guncelleme/` klasöründedir
(yalnızca ~2 MB'lık program dosyası iner, araçlar bilgisayardaki kopyadan kullanılır).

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
