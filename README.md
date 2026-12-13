# VideoDownloader

Windows için kurulum gerektirmeyen, tek dosyalık video programı:

- **İndirme:** YouTube ve yüzlerce siteden video, oynatma listesi ve MP3 indirme
- **Kitaplık:** İndirilen ve kaydedilen videoların listesi
- **Ekran kaydı:** Oyun ve masaüstü kaydı, anlık tekrar (F8)
- **Editör:** Çoklu iz, geçişler, efektler, anahtar kare, yeşil ekran, otomatik altyazı
- **Oynatıcı:** Ekran kartıyla görüntü netleştirme (NVIDIA RTX)

## İndir

Tam program dosyası (VideoDownloader.exe, ~150 MB) yakında [Sürümler sayfasına](https://github.com/patronkomut/VideoDownloader/releases) eklenecek.

İndirdiğin dosyayı çift tıklayıp açman yeterli. Program dijital olarak imzalanmadığı için Windows ilk açılışta
"Windows bilgisayarınızı korudu" uyarısı gösterebilir: **Ek bilgi → Yine de çalıştır**.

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
