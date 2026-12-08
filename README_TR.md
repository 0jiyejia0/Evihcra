<p align="center"><a href="README.md">简体中文</a> · <a href="README_JA.md">日本語</a> · <a href="README_KO.md">한국어</a> · <a href="README_EN.md">English</a> · <a href="README_FR.md">Français</a> · <a href="README_RU.md">Русский</a> · <a href="README_AR.md">العربية</a> · <b>Türkçe</b></p>

<p align="center"><img src="docs/images/icon.png" width="112" height="112" alt="Evihcra simgesi" /></p>

<h1 align="center">不压缩包 · Evihcra</h1>

<p align="center"><b>Dosyaları büyütün; yine de normal biçimde çıkarın.</b><br/>Anlamsız dolgu verisi olmadan standart arşiv biçimleri. Yerel işlem, yerel Windows arayüzü ve komut satırı.</p>

## 📥 İndirme

- [GitHub Releases · v0.1.3](https://github.com/Henglie/Evihcra/releases/tag/v0.1.3)
- Windows x64 / x86 / ARM64, Linux x64 CLI, macOS Universal ve Android test paketi. Tam paketleri Evihcra’nın kendisi kodlar: ilk beşi yaklaşık **10 MiB**. Üç ABI içeren Android APK zaten 10 MiB’ı aştığından tam Android paketi yaklaşık **24 MiB** olur. `SHA256SUMS.txt` eklenir. [macOS derleme durumu](https://github.com/Henglie/Evihcra/actions/workflows/macos.yml).
- [Baidu Netdisk](https://pan.baidu.com/s/1EH207Hm-uszWzZke2Tq7gg?pwd=0000) · Erişim kodu: `0000`
- [Quark Drive](https://pan.quark.cn/s/886145399d4d)

<p align="center"><img src="docs/images/main-en.png" width="96%" alt="Evihcra, %300 hedef oranıyla ZIP oluşturuyor; İngilizce arayüz" /></p>

## ✨ Neler yapar?

- Dosya ve klasörlerden **özgün verilerden daha büyük arşivler** oluşturur. Sıradan arşiv çıkarma yazılımları özgün dosyaları geri yükleyebilir.
- `300%` gibi bir hedef oran ya da `10 MiB` gibi bir hedef boyut alır; ulaşılabilir sonucu tahmin edip ardından dosyayı oluşturur.
- En üst düzeye çıkarma seçeneği, mevcut kodlama şablonunun “verimsizliğini” sonuna kadar kullanır: DEFLATE her bayt için bir blok kullanır ve her blokta RFC 1951’in izin verdiği en geniş dinamik başlığı yazar, ham akış yaklaşık **28950%** olur (ardışık GZIP üyeleriyle yaklaşık **31000%**); XZ her bayt için 4 filtreli ve SHA-256 sağlamalı bağımsız bir Stream kullanır, yaklaşık **11200%**; 7z LZMA2 her bayt için LZMA ile kodlanmış bir parça kullanır, yaklaşık **1200%**; Bloatli 11. düzeyde **96250%**’e, BZip2 ise 6 domino zinciri tablosuyla **522300%**’e ulaşır ([sınırların matematiksel kanıtı, İngilizce](docs/BOUNDS_PROOF_EN.md)).
- Akışlı okuma, yazma ve şifreleme. Varsayılan giriş/çıkış boyutu, üye sayısı veya blok sayısı sınırı yoktur; büyük ZIP’lerde ZIP64 otomatik kullanılır.
- ZIP, 7z, gzip, zlib, XZ ve klasörler için TAR birleşimleri üretir.
- İçeriği ZIP AES-256, ZipCrypto veya 7z AES-256 ile korur.
- Betikler ve yapay zekâ araçları için CLI üzerinden tahmin, oluşturma, JSON çıktısı ve sıkı oran toleransı sunar.
- docx / xlsx / pptx içindeki ZIP’i yeniden kodlar; belge parçalarının içeriğini ve özgün biçimde açılabilmesini korur.
- Arayüz ve CLI; Çince, Japonca, Korece, İngilizce, Fransızca, Rusça, Arapça ve Türkçeyi destekler. Arapça için RTL yerleşimi vardır.

Kodlama ek yükünü araştırın, arşiv test örnekleri hazırlayın, Huffman kodlamasıyla deney yapın. Ya da birkaç dosya bırakıp ne kadar şiştiklerine bakın. Ek disk alanı gerçekten kullanılır. 😂

## 🚀 Kullanım

1. **Evihcra.exe** dosyasını açın.
2. Düğmelerle dosya veya klasör ekleyin ya da pencereye sürükleyip bırakın.
3. Sağ tarafta biçimi, hedefi (`%` oranı veya bayt cinsinden boyut) ve parola korumasını seçin.
4. Altta henüz var olmayan bir çıktı dosyası adı belirleyin.
5. Boyut tahminini çalıştırarak özgün boyutu, çıktı boyutunu ve gerçek oranı görün.
6. Oluşturma düğmesine basın; bitince çıktı klasörünü açıp arşivi normal bir araçla çıkarın.

Kaynaklar değiştirilmez, mevcut çıktılar üzerine yazılmaz. İptal işlemi görevi durdurur; hedef konuma yalnızca tamamlanmış çıktı yerleştirilir.

## 📐 %300 ne demek?

**Oran = son arşivin bayt boyutu ÷ özgün dosyaların toplam bayt boyutu × %100**

`300%`, özgün boyutun yaklaşık üç katıdır. Yanlış yazılmadı; sayı büyüdükçe “ters sıkıştırma” artar. Son boyut, kapsayıcı dizinini, sağlama toplamlarını ve gerekli şifreleme ek yükünü içerir. Boş klasörler paydayı artırmaz; tüm kaynak dosyalar boşsa oran tanımsızdır.

Pakette korunan 0.1.0 örneğinde toplam **208.484 bayt** olan üç dosya, **625.491 bayt** ZIP üretir: gerçek oran **%300,019**. 0.1.1’de kod tablosu birleşimleri ve dosyalar arası hata dağıtımı iyileştirildi; aynı girdi **625.452 bayt, tam %300** verir. Her iki arşiv de aynı özgün baytları geri yükler.

![Üç özgün örnek dosya ve demo-300.zip arşiv özellikleri](docs/images/demo-result.png)

Görseldeki sıkıştırılmış boyut yalnızca sıkıştırılmış veridir. Buradaki oran, dizin ve diğer gerekli ek yükler dâhil ZIP’in tamamıyla hesaplanır.

Kod uzunlukları ve dolu veri bloğu sayıları ayrık olduğundan her yüzdeye tam ulaşılamaz. Arayüz gerçek sonucu gösterir. CLI `--tolerance` değeri yüzde puanıdır: `--tolerance 0.1` en fazla ±0,1 puana izin verir; ulaşılamayan istek dosya oluşturulmadan reddedilir.

## 📦 Desteklenen biçimler

| Biçim | Girdi | Kodlama | Parola koruması |
|---|---|---|---|
| ZIP | Birden çok dosya, klasör ve boş girdi | DEFLATE | AES-256 AE-2 / ZipCrypto |
| 7z | Birden çok dosya, klasör ve boş girdi | DEFLATE / LZMA2 | 7z AES-256 |
| gzip / zlib | Tek dosya | DEFLATE | Yok |
| XZ | Tek dosya | LZMA2 | Yok |
| br / tar.br | Tek dosya / birden çok dosya ve klasör | Bloatli (standart Brotli akışı, 0–11 düzeyleri) | Yok |
| tar.gz / tar.zlib / tar.xz | Birden çok dosya ve klasör | TAR + ilgili kodlama | Yok |
| docx / xlsx / pptx | İlgili türde mevcut bir Office belgesi | Dış ZIP eklemeden iç ZIP parçalarını yeniden kodlama | Yok |

- Unicode dosya adları desteklenir. gzip / zlib / XZ için klasör girdisinde ilgili TAR birleşimini seçin.
- Uyumluluk için ZIP parolaları şu an yazdırılabilir ASCII ile sınırlıdır. **Türkçe karakterler dâhil Unicode parolalar için 7z AES-256 kullanın**.
- ZipCrypto eski ve zayıf bir korumadır. Mevcut 7z şifrelemesi veriyi korur, dosya adları görünür kalır. Yalnızca boş girdilerden oluşan 7z için veri şifrelemesi kullanılamaz.
- RAR, bağımsız ve açık kaynaklı uygulama araştırması aşamasındadır. Bu sürüm RAR oluşturmaz ve harici WinRAR çağırmaz.
- Office modu XML, medya, ilişkiler ve tüm diğer parçaların özgün baytlarını korur. Oranın paydası girdi belgesinin dosya boyutudur. Word / Excel / PowerPoint 16.0 ile gerçek açma testleri geçti; WPS test edilmedi. Dijital imzalı veya ZIP düzeyinde şifreli belgeler kapsam dışındadır.

## 🖼️ Arayüz önizlemesi

| 7z ve şifreleme — İngilizce arayüz | Hakkında — İngilizce arayüz |
|---|---|
| ![7z ve AES-256 ayarları](docs/images/encryption-en.png) | ![Sürüm, yazar, depo ve destek](docs/images/about-en.png) |

<details>
<summary>Açık tema ve Çince arayüz</summary>

![Açık tema](docs/images/main-light.png)

![Çince arayüz](docs/images/main-dark.png)

</details>

Ayarlar menüsü dil, açık/koyu/sistem teması ve vurgu rengini içerir. `Ctrl+A` tümünü seçer, `Delete` liste girdilerini kaldırır, `Tab` / `Shift+Tab` odağı taşır, `Esc` etkin görevi iptal eder.

## 🛠️ Çalıştırma ve derleme

Windows uygulaması yerel C++ ile yazılmıştır; çalışırken Python, Qt, WebView, 7-Zip veya harici şifreleme DLL’i gerektirmez. **GUI ve CLI, statik bağlı tek `Evihcra.exe` içinde birleşiktir**: çift tıklamayla arayüz, komut geçirerek CLI açılır.

Derlemek için Visual Studio C++ araçları, Windows SDK, CMake ve Ninja gerekir:

```powershell
./tools/build.ps1 -Arch x64
```

Çıktı: `build/windows-x64-release/Evihcra.exe`. Diğer Windows mimarileri için `-Arch x86` veya `-Arch arm64` kullanın. Linux’ta CLI desteklenir. Ayrıntılar [Çince geliştirme rehberinde](CONTRIBUTING.md).

macOS, Intel / Apple Silicon için ortak Universal pakette yerel AppKit `.app` kullanır; CLI yolu `Evihcra.app/Contents/MacOS/Evihcra` olur. Android, Compose Material 3 ve aynı C++ çekirdeğini kullanır; Android 7.0+ ve arm64-v8a / armeabi-v7a / x86_64 desteklenir. İçe aktarma ve kaydetme sistem dosya seçicisiyle yapılır; girdiler işlemden önce uygulamanın özel önbelleğine akışla kopyalanır. Önbellek ve çıktı için yer ayırın. Mevcut APK hata ayıklama imzalı bir test yapısıdır; fiziksel cihaz ve üretim imzası doğrulaması bekliyor. HarmonyOS ertelendi.

## ⌨️ Komut satırı

Programın bulunduğu dizinde çalıştırın:

```powershell
# Yalnızca tahmin
.\Evihcra.exe plan "documents" -o "documents.zip" --target 300 --json
# Arşiv oluşturma
.\Evihcra.exe create "documents" -o "documents.zip" --target 300
# ±0,1 yüzde puanı tolerans
.\Evihcra.exe create "data.bin" -o "data.gz" --target 300 --tolerance 0.1
# Etkileşimli parola girişiyle 7z şifreleme
.\Evihcra.exe create "documents" -o "documents.7z" --encryption aes256 --ask-password
# Mevcut şablonda en üst düzeye çıkarma
.\Evihcra.exe create "data.bin" -o "maximum.zip" --maximize
# Doğrudan açılabilen DOCX olarak yeniden kodlama
.\Evihcra.exe create "original.docx" -o "larger.docx" --target 300
```

`formats` desteklenen yetenekleri listeler. `--lang zh|ja|ko|en|fr|ru|ar|tr` dili seçer; Türkçe için `--lang tr`. `--json` makine alan adlarını değiştirmez. Parolalar `--ask-password` veya `--password-stdin` ile alınır; düz metin parola komut satırı argümanı yoktur. Tüm seçenekler `--help` içinde. Etkileşimli `cmd.exe` oturumunda grafik alt sistem uygulamasının bitmesini beklemek için `start /wait "" Evihcra.exe ...` kullanın; betikler ve boru hatları doğrudan çağırabilir.

Çıkış kodları: `0` başarı, `2` geçersiz argüman veya kısıt, `3` çalışma hatası, `130` iptal.

## 🧪 Büyük dosyalar ve paketli deney kaynakları

Girdi ve çıktı, tüm dosya belleğe yüklenmeden bloklar hâlinde işlenir. Eski 64 MiB / 256 MiB sınırları kaldırılmıştır. Varsayılan uygulama sınırı; giriş/çıkış boyutuna, üye veya blok sayısına uygulanmaz. İsteğe bağlı `--max-input-mib`, `--max-output-mib`, `--max-blocks` kullanılabilir; varsayılan `0` sınırsız demektir.

ZIP32 boyutu, konumu veya girdi sayısı aşıldığında ZIP64 otomatik kullanılır. Gerçek disk kapasitesi, dosya sistemi ve biçimin tamsayı aralıkları geçerlidir. Yazma hatası veya iptal, görevin geçici çıktısını temizler; mevcut dosyaları ezmez.

4 GiB üzeri girdiden yaklaşık 7,5 GiB ZIP64 oluşturma ve bağımsız çıkarma ile 65.536 üyeli ZIP64 doğrulandı. Veri tamponları sabit boyutludur; adlar ve dizin metaverileri girdi sayısıyla büyür.

Yazıdaki üç özgün dosya `notes.txt`, `sample.bin`, `table.csv` ve gerçekten üretilmiş [`demo-300.zip`](实验文件/demo-300.zip), [`实验文件/`](实验文件/) klasöründedir. Çıkarıp karşılaştırın veya üç dosyayı programa ekleyip kendiniz deneyin.

## 📋 Mevcut sınırlar

- En üst düzeye çıkarma mevcut şablon ve açıkça seçilen görev sınırları içindir; küresel matematiksel optimum iddiası yoktur. Çok dosyalı oran planlaması da küresel olarak en yakın sonucu garanti etmez.
- **33100%, eski matematik açıklamasında ham DEFLATE akışı için kaba bir üst sınırdır; genel olarak ulaşılabilen bir en üst düzeye çıkarma ayarı değildir.** En üst düzeye çıkarmada her DEFLATE bloğu yalnızca 1 bayt taşır: 286 literal/uzunluk kod uzunluğu ve 30 mesafe kod uzunluğunun tümü 7 bitlik kod uzunluğu kodlarıyla yazılır, blok sonu simgesi ve literal 15’er bittir; bayt başına 2316 bit eder ve ham akış asimptotik olarak 28950% sınırına yaklaşır. “Her blok en az 1 bayt taşır” kısıtı altında bu, RFC 1951 dinamik bloklarının üst sınırıdır; kapsayıcı ek yükü ayrıca hesaplanır, küçük tam arşivlerin oranı daha yüksek olabilir. Dosya adı `one.bin` olan 1 baytlık girdiden 402 bayt ZIP (40200%) üretilip Python, Info-ZIP ve 7-Zip ile çıkarıldı. Hedef oran eski şablonun ulaşabildiği aralıktaysa çıktı 0.1.1 ile bayt bayt aynıdır; en geniş başlıklar, LZMA kodlu parçalar ve çok Block’lu XZ yalnızca bu aralık aşıldığında devreye girer. Çok Block’lu XZ SHA-256 sağlaması kullanır; yalnızca CRC sağlamasını destekleyen çözme kitaplıkları (ör. Rust’ın lzma-rs 0.3 sürümü) bu akışları okuyamaz. XZ Index 16 GiB’ı aşamadığından Block sayısı yaklaşık 8,6 milyardan sonra artmaz. 0.1.1 uç akışları 1 / 7 / 97 / 65536 baytlık parçalarla bağımsız çözmeyi geçti; bilerek kesilen akışlar eksik olarak algılandı. Ara yazılım, tüketilmemiş girdiyi döngüyle işlemeli ve akış sonunu, sağlama toplamlarını ve gerçek dosya uzunluğunu doğrulamalıdır. Bildirilen özgün arşiv ve ara yazılım bilgileri yoktur; o hatanın kök nedeni doğrulanmadı.
- Dosya baytları, yollar ve boş dizinler korunur; özgün zaman damgaları, ACL ve diğer dosya sistemi metaverileri tam korunmaz.
- Windows x64 / x86 çalıştırma testlerinden geçti; GUI doğrulaması ağırlıklı olarak x64 üzerindedir. Windows ARM64 çapraz derlendi, hedef cihazda test edilmedi. Android JNI, bağımsız çözme ve Unicode testleri Android 13 x86_64 emülatöründe geçti; ARM cihaz doğrulaması bekliyor. macOS uzak derleme/çalıştırma/paketleme sonuçları Actions’ta bulunur. Yerel Linux GUI uygulanmadı.

## 💖 Gizlilik ve destek

Dosyalar ve parolalar bilgisayarınızda işlenir. Yükleme, ağ bağlantısı veya telemetri yoktur. Yalnızca dil, tema ve vurgu rengi kaydedilir; parolalar saklanmaz.

Bu biraz tuhaf deney hoşunuza gittiyse Hakkında penceresindeki destek düğmesiyle yazara bir atıştırmalık ısmarlayabilirsiniz. Tamamen isteğe bağlıdır, özellikleri etkilemez. QR görseli EXE’ye gömülüdür; yalnızca EXE’yi kopyaladığınızda bile çevrimdışı görüntülenir.

## 📝 Değişiklikler

### 0.1.3

- **Yeni**: Hedef bayt boyutuna göre planlama ve arşiv oluşturma (`--target-size` / `--size-tolerance` ve arayüz birim seçicileri, @bupt-lxc’ye teşekkürler); arşiv değişiklik zamanı modları (`--mtime`: kaynak, şimdiki zaman, özel veya sabit `1980-01-01`).
- **İyileştirme**: Bloatli 11. seviye genişleme üst sınırı yükseltildi (@maxinglo’ya teşekkürler); `evihcra-bern` alt projesi teşekkürü ve paketleme sırasında Android APK sürüm doğrulaması eklendi.
- **Düzeltme**: Windows’ta yinelenen Office dosya uzantıları, 7z klasör üstverisi, eski Windows SDK `NOMINMAX` GDI+ derlemesi, CLI seçenek sınırları ve Office yeniden kodlama Huffman/CRC doğrulaması düzeltildi.

Tam sürüm geçmişi için [CHANGELOG.md](CHANGELOG.md) dosyasına bakın.


## 🌈 Topluluk

- [Linux.Do](https://linux.do) — bu proje LinuxDo topluluğuna değer verir!
- Yerel macOS arayüzü için [@mitian233](https://github.com/mitian233)’e teşekkürler. [@xinaovo](https://github.com/xinaovo)’nun Linux GUI / AppImage prototipi [Issue #2](https://github.com/Henglie/Evihcra/issues/2) üzerinden ayrıca takip ediliyor.
- Alt proje ve teşekkür: Rust bildirimsel yerel UI çatısı [Bern](https://github.com/AimesSoft/Bern) ile geliştirilip FFI üzerinden C/C++17 çekirdeğini yeniden kullanan ve macOS, Windows, Linux, Android ile iOS’u destekleyen üçüncü taraf yerel arayüz portu [evihcra-bern](https://github.com/MCDFsteve/evihcra-bern) için [@MCDFsteve](https://github.com/MCDFsteve)’e teşekkürler ([Issue #15](https://github.com/Henglie/Evihcra/issues/15)).

## ⭐ Yıldız geçmişi

[![GitHub yıldız geçmişi](https://api.star-history.com/svg?repos=Henglie/Evihcra&type=Date)](https://www.star-history.com/#Henglie/Evihcra&Date)

## 📚 Belgeler ve lisans

- [Çince tanıtım yazısı](介绍文章.md) · [Çince geliştirme rehberi](CONTRIBUTING.md) · [İngilizce sınır kanıtı](docs/BOUNDS_PROOF_EN.md)
- Açık depo: https://github.com/Henglie/Evihcra
- Yazar: 恒烈 / Henglie / EternalBlaze.
- [Apache License 2.0](LICENSE) lisanslıdır; gömülü bileşenler [NOTICE](NOTICE) içinde listelenir.
- Copyright © 2026 Henglie.
