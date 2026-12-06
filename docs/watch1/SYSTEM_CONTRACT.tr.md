# Watch 1 — Sistem Sözleşmesi

> Bu belge `docs/SYSTEM_CONTRACT.md` dosyasının Türkçe çevirisidir. **Bağlayıcı olan İngilizce sürümdür.** İki sürüm arasında fark olursa İngilizce sürüm geçerlidir.

| | |
|---|---|
| Belge | `docs/SYSTEM_CONTRACT.tr.md` (kaynak: `docs/SYSTEM_CONTRACT.md`) |
| Revizyon | 0.3 (taslak, 2026-11-10) |
| Kapsam | FPGA SoC bellek haritası, Wishbone veri yolu kuralları, kesme haritası, ESP32-C3 ↔ FPGA yapılandırması, bağlantı ve güç protokolleri, NAND yerleşimi |
| Kullananlar | CPU/SoC RTL (Qwen), çevre birimi RTL (Qwen), ESP32-C3 Zephyr yazılımı, FPGA Zephyr SoC/kart portu, FPGA boot ROM, PCB şeması |
| İşletim sistemi | **Her iki işlemcide de Zephyr.** FPGA CPU'su Zephyr'i M-modunda çalıştırır; Linux yoktur. |

Bağlayıcı ifadeler şunlardır: **ZORUNDADIR** (İng. SHALL), **YASAKTIR** (SHALL NOT), **ÖNERİLİR** (SHOULD) ve **SERBESTTİR** (MAY). **TBC** (doğrulanacak) olarak işaretlenen her şey, ona güvenilmeden önce doğrulanmalıdır; tüm TBC maddeleri §13'te listelenir. ZORUNDADIR olarak işaretlenen bir şeyi değiştirmek, revizyon numarasını artırmayı ve değişikliği §15'e yazmayı gerektirir.

---

## 1. Sistem topolojisi

```
 sürekli açık alan                                      │  anahtarlı alan (FPGA_PWR_EN)
                                                        │
 I2C: BMI270 · CST816S · DRV2605L · MAX17048 · TCA6416A │  Gowin FPGA  (GW2AR-18 sandbox / GW5A-25 nihai)
        │                                               │   w1_cpu · I$/D$ · ITCM/DTCM · CLINT · PLIC
        ▼                                               │   UART0 (konsol) · UART1 (bağlantı)
 ┌──────────────────────────┐                           │   NAND_CTRL · DISP_DMA · 2D motor (TBC)
 │ ESP32-C3 (Zephyr)        │── SPI2 (açılış) ──────────┼──► SSPI yapılandırma portu
 │  güç yöneticisi, BLE /   │── SPI2 (açılış) ──────────┼──► QSPI NAND ◄── NAND_CTRL
 │  Gadgetbridge, OTA,      │◄─ UART1 bağlantı ─────────┼──► UART1
 │  FPGA yükleyici, Lite UI │                           │
 │                          │── SPI2 (Lite) ──┐         │
 │                          │── LEDC PWM ─► arka ışık   │
 └──────────────────────────┘                 ▼         │
                                     GC9A01 + dokunmatik ◄── veri yolu anahtarı ◄── DISP_DMA
                                     (sürekli açık hat)      (yalnızca FPGA beslenirken kapalı)
```

**Lite modu:** FPGA kapalıdır, ekranı ESP32 sürer. **Full modu:** oyunlar ve uygulamalar için FPGA açıktır, ekranı FPGA sürer.

### 1.1 Sahiplik kuralları

| Kaynak | Sahibi | Kural |
|---|---|---|
| FPGA gücü, yapılandırması, reset | ESP32 | FPGA kendi gücünü asla kontrol etmez. Bağlantı üzerinden *ister* (§10). |
| I2C cihazları: BMI270 IMU, CST816S dokunmatik, DRV2605L titreşim, MAX17048 yakıt göstergesi, TCA6416A genişletici | ESP32 | FPGA kapalıyken de çalışmak zorundadırlar. FPGA, IMU ve dokunma verilerini alır ve titreşim efektlerini bağlantı mesajlarıyla ister. |
| Şarj cihazı, pil, Qi durumu | ESP32 | |
| Arka ışık | ESP32 (LEDC PWM) | FPGA bir seviyeyi `BACKLIGHT` ile ister (§10.4). |
| Telefon (BLE, Gadgetbridge) | ESP32 | Bildirimler, aramalar ve hava durumu Full modunda FPGA'ya iletilir (§10.4). |
| Gerçek saat | ESP32 | RTC'yi ESP32 tutar. FPGA, `TIME_SYNC` ile senkronize edilir. |
| QSPI NAND | **Özel kullanım, devredilir** | FPGA kapalıyken veya yapılandırılırken sahibi ESP32'dir. `HELLO_RSP`'den (§8, adım 6) güç kesilene kadar sahibi FPGA'dır. **İkisinin veri yolunu aynı anda sürmesi YASAKTIR.** |
| GC9A01 ekran | **Özel kullanım, devredilir** | Lite modunda ESP32. Full modunda, açılıştan `PWR_DOWN_ACK`'e kadar FPGA. FPGA'nın ekran pinleri, yalnızca FPGA beslenirken kapalı olan bir veri yolu anahtarından geçer (§7.3). |

---

## 2. Saatler ve resetler

| Öğe | Sandbox (Tang Nano 20K) | Nihai (GW5A) |
|---|---|---|
| Referans | 27 MHz kristal | TBC |
| `sys_clk` | **75 MHz** (PLL, 27 × 25 / 9) | **130 MHz hedef**, 100 MHz yedek (D-7) |
| `mtime` adımı | 1 MHz (÷75) | 1 MHz (÷130) |

- CPU, Wishbone ara bağlantısı ve tüm çevre birimleri tek `sys_clk` saat alanında çalışmak **ZORUNDADIR**. Yalnızca RAM denetleyicisinin kendi PHY saati olması **SERBESTTİR**; bu durumda saat alanı geçişini kendi içinde yapmak **ZORUNDADIR** ve Wishbone portu `sys_clk` üzerinde olur.
- `SYSCTL.SYS_CLK_HZ` (§5.1), yazılım bu değeri asla sabit kodlamasın diye gerçek `sys_clk` değerini bildirmek **ZORUNDADIR**.
- Reset: `rst` senkron ve aktif-yüksektir. Yapılandırma tamamlandığı andan PLL kilitlenene kadar, sonra en az 16 çevrim daha aktif tutulur ve senkron olarak bırakılır. `SYSCTL.SOFT_RESET`, FPGA'yı yeniden yapılandırmadan CPU'yu ve tüm çevre birimlerini resetler.
- Reset vektörü `0x0001_0000` (boot ROM) olmak **ZORUNDADIR**.

---

## 3. Wishbone veri yolu sözleşmesi

### 3.1 Sinyaller

Wishbone B4, **klasik çevrimler** (pipelined değil); burst'ler için registered-feedback etiketleri kullanılır.

| Sinyal | Genişlik | Notlar |
|---|---|---|
| `ADR` | 32 | **Bayt adresi.** Slave'ler `ADR[1:0]`'ı yok sayar. |
| `DAT_MOSI` / `DAT_MISO` | 32 | Little-endian. |
| `SEL` | 4 | `SEL[0]` = `+0` adresindeki bayt. |
| `WE`, `CYC`, `STB`, `ACK` | 1 | |
| `ERR` | 1 | Her slave'de ve ara bağlantıda zorunludur. |
| `CTI` | 3 | `000` klasik, `010` artan burst, `111` burst sonu. |
| `BTE` | 2 | Yalnızca `00` (doğrusal) kullanılır. |
| `RTY` | — | Kullanılmaz. |

### 3.2 Kurallar

1. **Master'lar:** M0 = CPU (komut ve veri; hakemliği CPU içinde ya da ara bağlantıda yapılır); M1 = ekran DMA'sı (yalnızca okuma).
2. **Hakemlik:** sabit öncelik, M1 M0'dan önce gelir ve **her burst'ten sonra** yeniden hakemlik yapılır. Burst'lerin en fazla 8 adım olması **ZORUNDADIR**. Bu, CPU'nun DMA yüzünden ne kadar bekleyebileceğine bir üst sınır koyar.
3. **Adres çözme:** §4'teki hiçbir bölgeye ait olmayan bir adres tek çevrimde `ERR` döndürmek **ZORUNDADIR**. Takılı RAM boyutunun ötesindeki adresler de `ERR` döndürmek **ZORUNDADIR**; başka adreslere yansıması (alias) **YASAKTIR**. CPU, `ERR`'yi hatalı adresi `mtval`'e koyarak bir erişim hatası istisnasına (komut, yükleme veya saklama) çevirmek **ZORUNDADIR**; böylece Zephyr'in ölümcül hata işleyicisi bunu raporlayabilir.
4. **Watchdog:** bir slave `STB`'den sonraki 1024 çevrim içinde `ACK`/`ERR` vermezse, ara bağlantı `ERR` döndürmek ve `SYSCTL.BUS_TIMEOUT`'u ayarlamak **ZORUNDADIR**.
5. **Çevre birimi yazmaçlarına** 32 bitlik kelimeler olarak (`SEL = 4'b1111`) erişilmek **ZORUNDADIR**. UART'lar (§5.2) dışında, yazmaçlara kelimeden küçük erişimlerin davranışı tanımsızdır.
6. Bir çevre biriminin 4 KB'lık penceresindeki **kullanılmayan ofsetler** 0 okunmak ve yazmaları yok saymak **ZORUNDADIR** (`ERR` değil, `ACK` ile).
7. **Atomik işlemler:** CPU A uzantısını uygulamaz (D-2) ve veri yolunda kilitli çevrim yoktur.

---

## 4. FPGA bellek haritası

| Başlangıç | Bitiş | Boyut | Bölge | Notlar |
|---|---|---|---|---|
| `0x0000_0000` | `0x0000_FFFF` | 64 KB | — | Eşlenmemiştir; böylece null işaretçi erişimleri hata verir. |
| `0x0001_0000` | `0x0001_3FFF` | 16 KB | **BOOT_ROM** | Bitstream'den yüklenen BRAM, salt okunur (yazmalar `ERR` döndürür). Reset vektörü. |
| `0x0002_0000` | `0x0002_3FFF` | 16 KB | **ITCM** | Komut TCM'si (BRAM): tek çevrimde getirme; kod yüklenebilsin diye veri tarafından da okunup yazılabilir. Boyut bir RTL parametresidir. |
| `0x0003_0000` | `0x0003_3FFF` | 16 KB | **DTCM** | Veri TCM'si (BRAM): tek çevrim, hiç ıskalama yok. Boot ROM yığını, emülatörün sık kullanılan verileri. Boyut bir RTL parametresidir. |
| `0x0200_0000` | `0x0200_FFFF` | 64 KB | **CLINT** | SiFive yerleşimi: `msip` +0x0000, `mtimecmp` +0x4000, `mtime` +0xBFF8. |
| `0x0C00_0000` | `0x0FFF_FFFF` | 64 MB | **PLIC** | `riscv,plic0` yerleşimi, 7 kaynak, 1 bağlam (§6). |
| `0x1000_0000` | `0x1000_0FFF` | 4 KB | **UART0** | Hata ayıklama konsolu, ns16550a. |
| `0x1000_1000` | `0x1000_1FFF` | 4 KB | **UART1** | ESP32 bağlantısı, ns16550a (§10). |
| `0x1000_2000` | `0x1000_2FFF` | 4 KB | **DISP_DMA** | Ekran SPI DMA'sı (§5.3). |
| `0x1000_3000` | `0x1000_3FFF` | 4 KB | **NAND_CTRL** | QSPI NAND denetleyici yazmaçları (§5.4). |
| `0x1000_4000` | `0x1000_4FFF` | 4 KB | ayrılmış | Eskiden PWM'di; rev 0.3'te kaldırıldı (§5.5). |
| `0x1000_5000` | `0x1000_5FFF` | 4 KB | **SYSCTL** | Kimlik, saat, yazılımsal reset, hata ayıklama (§5.1). |
| `0x1000_8000` | `0x1000_8FFF` | 4 KB | **NAND_BUF** | NAND sayfa tamponu penceresi (§5.4). |
| `0x8000_0000` | nota bakın | ≤ 64 MB | **RAM** | Sandbox: 8 MB (GW2AR gömülü SDRAM, `0x807F_FFFF`'te biter). Nihai: PSRAM boyutu TBC. |

Yeni çevre birimleri `0x1000_6000`'dan başlayarak sıradaki boş 4 KB'lık yuvayı almak **ZORUNDADIR**.

**Önbelleklenebilirlik:** RAM ve BOOT_ROM önbelleklenebilir. Geri kalan her şey önbelleksiz ve kesin sıralıdır (strongly ordered). TCM'ler önbelleğe alınmaz (zaten tek çevrimdir).

---

## 5. Çevre birimi yazmaç özetleri

Aksi belirtilmedikçe tüm yazmaçlar 32 bittir ve reset değeri 0'dır. RO = salt okunur, W1C = 1 yazarak temizlenir, WO = salt yazılır.

### 5.1 SYSCTL — `0x1000_5000`

| Ofset | Ad | Erişim | Açıklama |
|---|---|---|---|
| 0x00 | `ID` | RO | `0x5731_0001` ("W1", platform rev 1). |
| 0x04 | `VERSION` | RO | Bitstream derlemesi: `[31:24]` ana, `[23:16]` alt, `[15:0]` derleme. |
| 0x08 | `SYS_CLK_HZ` | RO | `sys_clk` frekansı (Hz). |
| 0x0C | `STATUS` | RO/W1C | `[0]` `BUS_TIMEOUT` (W1C), `[1]` `RAM_READY` (RO). |
| 0x10 | `SOFT_RESET` | WO | `0xDEAD_0001` yazmak CPU'yu ve çevre birimlerini resetler. |
| 0x14 | `SCRATCH` | RW | Yazılımsal resetten etkilenmez. |
| 0x18 | `LEDS` | RW | `[5:0]` sandbox LED'lerini sürer (yazılımda aktif-yüksek). Nihai donanımda etkisizdir. |

### 5.2 UART0 / UART1 — `0x1000_0000` / `0x1000_1000`

- **ns16550a uyumlu** olmak **ZORUNDADIRLAR**: 16 baytlık TX ve RX FIFO'ları, standart yazmaç seti (`RBR/THR/IER/IIR/FCR/LCR/MCR/LSR/MSR/SCR`, `LCR.DLAB` üzerinden DLL/DLM). Böylece Zephyr'in hazır `ns16550` sürücüsü **özel sürücü gerekmeden** onları kullanabilir.
- Yazmaç aralığı 4 bayttır (`reg-shift = 2`, `reg-io-width = 4`). Veriyi yalnızca 0. bayt hattı taşır.
- UART saati = `sys_clk`. Baud = `sys_clk / (16 × bölen)`.

| UART | Kullanım | Sandbox (75 MHz) | Nihai (130 MHz) |
|---|---|---|---|
| UART0 | Konsol | 115 200 (bölen 41, −%0,8) | 115 200 (bölen 71, −%0,7) |
| UART1 | ESP32 bağlantısı | **937 500** (bölen 5, tam) | **1 015 625** (bölen 8, tam) |

Bağlantı hızının yalnızca iki uçta aynı olması gerekir. ESP32 UART'ı aynı değere kesirli böleniyle ulaşır; standart bir baud hızı değildir.

### 5.3 DISP_DMA — `0x1000_2000`

Yazmaç haritası Qwen DMA istemiyle (rev 1) tanımlanmıştır ve **dondurulmuştur**:
`CTRL 0x00`, `STATUS 0x04`, `SRC 0x08`, `LEN 0x0C`, `CLKDIV 0x10`, `PIO 0x14`, `GPIO 0x18`.

Sistem düzeyindeki eklemeler:

- `irq` → PLIC kaynağı 3.
- `GPIO[0]` (`lcd_rst_n`) ve `GPIO[1]` (`lcd_bl_en`) yazmaç haritasında kalır, ancak pinleri bağlı değildir. Panel reseti GPIO genişleticidedir, arka ışık ise ESP32'ye aittir (rev 0.3).
- `lcd_sclk`, `lcd_mosi`, `lcd_cs_n` ve `lcd_dc` panele yalıtım veri yolu anahtarı üzerinden ulaşır (§7.3).
- Yazılım, bir framebuffer'dan DMA başlatmadan önce o alan için D-önbelleğini temizlemek (`cbo.clean`) **ZORUNDADIR**.
- Framebuffer'lar RAM'de ve 4 bayta hizalı olmak **ZORUNDADIR**. Önerilen yerleşim, RAM'in en üstünde 115 200 baytlık iki tampondur (çift tamponlama); devicetree'de ayrılır.

### 5.4 NAND_CTRL — `0x1000_3000` (spesifikasyon TBC)

Tam yazmaç haritası, DMA istemiyle aynı biçimde ayrı bir çevre birimi istemi olarak yazılacaktır. Şimdiden sabit olan gereksinimler:

- Yazılım `CTRL.BUS_EN`'i ayarlayana kadar **tüm NAND pinlerini yapılandırmadan sonra high-Z tutmak** **ZORUNDADIR**. Boot ROM bu biti **yalnızca** `HELLO_RSP`'yi aldıktan sonra ayarlar (§8). Bu, NAND devrinin donanım yarısıdır.
- Komut tabanlıdır: sayfayı tampona okuma, tampondan sayfaya programlama, blok silme, durum okuma, kimlik okuma, özellik okuma/yazma. 2112 baytlık bir sayfa tamponu (2048 veri + 64 yedek; geometri TBC) `NAND_BUF` `0x1000_8000`'e eşlenir.
- Okumalar Quad Output (`0x6B`) veya Quad I/O kullanır; yedek olarak 1-1-1 modu vardır.
- Bir işlem tamamlandığında `irq` → PLIC kaynağı 4.
- Donanım ECC'si gerekmez: Winbond SPI-NAND'in yonga üstü ECC'si vardır. Denetleyici ECC durum bitlerini bildirmek **ZORUNDADIR**.

### 5.5 PWM — kaldırıldı

Rev 0.3'te kaldırıldı. Çift modda arka ışığın FPGA kapalıyken de çalışması gerekir, bu yüzden ESP32'nin LEDC PWM'ine taşındı. Full modunda FPGA bir seviyeyi `BACKLIGHT` ile ister (§10.4) ve boştayken kısma kararı yazılımda verilir. `0x1000_4000` ayrılmış olarak kalır.

---

## 6. Kesme haritası

### 6.1 PLIC kaynakları

| ID | Kaynak | Notlar |
|---|---|---|
| 0 | — | PLIC spesifikasyonu tarafından ayrılmış. |
| 1 | UART0 | Konsol |
| 2 | UART1 | ESP32 bağlantısı |
| 3 | DISP_DMA | DONE / BUS_ERR |
| 4 | NAND_CTRL | İşlem tamamlandı / hata |
| 5–7 | ayrılmış | 0'a bağlanır. `riscv,ndev = 7`. |

Tüm kaynaklar seviye tetiklemeli ve aktif-yüksektir. Öncelikler 1–7 arasıdır ve eşikler bağlam başınadır.

### 6.2 PLIC bağlamları (hart 0)

| Bağlam | Hedef | CPU kesmesi |
|---|---|---|
| 0 | M-modu | MEIP (11) |

Zephyr tamamen M-modunda çalıştığı için yalnızca 0. bağlam uygulanır.

### 6.3 CLINT

`msip[0]` → MSIP (3), `mtimecmp[0]` → MTIP (7). `mtime` 64 bittir, 1 MHz'te sayar ve RV32'de hi–lo–hi sırasıyla güvenli biçimde okunmak **ZORUNDADIR**. Zephyr'in `riscv,machine-timer` sürücüsü `mtime` / `mtimecmp`'yi doğrudan kullanır.

---

## 7. ESP32-C3 ↔ FPGA donanım arayüzü

### 7.1 Sinyal listesi

ESP32-C3FH4'te paket içi flash GPIO12–17'yi kullanır; geriye **15 kullanılabilir GPIO** kalır. Yavaş sinyaller TCA6416A genişletici üzerinden geçer (§7.4) ve pil ADC'sinin yerini yakıt göstergesi alır. **15 pinin hepsi kullanılıyor, boş pin yok.** İleride bir pin gerekirse iki yedek yol var: panelde `LCD_CS_N`'yi sabit düşük bağlamak ya da `LCD_BL_PWM` yerine I2C üzerinden kısılan bir arka ışık sürücüsü kullanmak.

| # | Sinyal | Yön (ESP) | Alan | Notlar |
|---|---|---|---|---|
| 1 | `SPI2_SCLK` | çıkış | anahtarlı | Açılış veri yolu: NAND + FPGA SSPI (§7.2) |
| 2 | `SPI2_MOSI` | çıkış | anahtarlı | → NAND IO0, FPGA SSPI SI |
| 3 | `SPI2_MISO` | giriş | anahtarlı | ← NAND IO1 |
| 4 | `NAND_CS_N` | çıkış | anahtarlı | İki taraf da sürer; pull-up anahtarlı hatta |
| 5 | `FPGA_SSPI_CS_N` | çıkış | anahtarlı | Pull-up anahtarlı hatta |
| 6 | `LINK_TX` | çıkış | anahtarlı | → FPGA UART1 RX |
| 7 | `LINK_RX` | giriş | anahtarlı | ← FPGA UART1 TX |
| 8 | `LCD_SCLK` | çıkış | sürekli açık | Lite modu ekran veri yolu. SPI2, GPIO matrisi üzerinden açılış pinleriyle bu pinler arasında taşınır; asla ikisinde birden olmaz. |
| 9 | `LCD_MOSI` | çıkış | sürekli açık | |
| 10 | `LCD_CS_N` | çıkış | sürekli açık | Pull-up |
| 11 | `LCD_DC` | çıkış | sürekli açık | |
| 12 | `LCD_BL_PWM` | çıkış | sürekli açık | LEDC, 20 kHz |
| 13 | `I2C_SDA` | g/ç | sürekli açık | §7.4 |
| 14 | `I2C_SCL` | çıkış | sürekli açık | §7.4 |
| 15 | `EXP_INT_N` | giriş | sürekli açık | Genişletici kesmesi (eğme, dokunma, şarj, `FPGA_DONE`). Derin uykudan uyandırabilen bir pin olmak zorundadır. |

GPIO numaraları şema aşamasında atanır. Strapping pinleri (GPIO2, 8, 9) yalnızca dış pull'ları açılış strap gereksinimlerine uyan sinyalleri taşımak **ZORUNDADIR**.

### 7.2 Paylaşılan NAND / SSPI veri yolu

NAND'in `SCK`, `IO0`, `IO1` ve `CS#` hatları üç tarafa bağlanır: ESP32 SPI2 pinleri, FPGA'nın NAND denetleyici pinleri (kullanıcı G/Ç) ve FPGA'nın SSPI pinleri (özel). `IO2` ve `IO3` yalnızca FPGA'ya bağlanır ve pull-up'lıdır; böylece 1 bit modunda `WP#` ve `HOLD#` pasif kalır.

| Aşama | ESP32 pinleri | FPGA NAND pinleri | FPGA SSPI pinleri |
|---|---|---|---|
| KAPALI | **Düşük sürülür veya high-Z** (§7.3) | beslemesiz | beslemesiz |
| YAPILANDIRMA | ESP master'dır (NAND okur, SSPI'ye yazar) | high-Z (henüz yapılandırılmadı) | yapılandırma girişi |
| DEVİR → ÇALIŞMA | **high-Z** | `CTRL.BUS_EN`'e kadar high-Z, sonra master | normal G/Ç, RTL'de yalnızca giriş |

- Bitstream, "SSPI'yi normal G/Ç olarak kullan" çift amaçlı pin seçeneğini etkinleştirmek, RTL de bu pinleri giriş olarak bırakmak **ZORUNDADIR** (Gowin belgelerine göre TBC).
- Paylaşılan ve aktif sürülen her hatta, her sürücünün yakınına 33 Ω seri direnç koyun. Bir çakışma hatası olursa akımı sınırlar.

### 7.3 Geri besleme kuralı (donanım ve yazılım)

`FPGA_PWR_EN = 0` iken ESP32'nin anahtarlı alandaki herhangi bir hattı **yüksek sürmesi YASAKTIR**. Aksi halde FPGA ve NAND, ESD diyotları üzerinden beslenir. Yazılım, `FPGA_PWR_EN`'i sıfırlamadan *önce* bu pinleri giriş veya düşük yapmak **ZORUNDADIR**. Anahtarlı alandaki her pull-up anahtarlı hatta bağlanmak **ZORUNDADIR**. **NAND anahtarlı hatta olmak ZORUNDADIR.**

**Ekran yalıtımı.** GC9A01 ve dokunmatik denetleyicisi sürekli açık hattadır, çünkü Lite modunda onları ESP32 sürer. FPGA'nın dört ekran pini, ekran hatlarına yalnızca `FPGA_PWR_EN = 1` iken kapalı olan dörtlü bir veri yolu anahtarı üzerinden bağlanmak **ZORUNDADIR** (parça TBC, D-10). Bu olmazsa Lite modundaki çizim, beslemesiz FPGA'yı bu pinler üzerinden geri besler.

### 7.4 I2C veri yolu (sürekli açık, 400 kHz)

| Cihaz | 7 bit adres | İşlev |
|---|---|---|
| BMI270 | 0x68 | IMU: bilek eğme, dokunma, hareket, jest örnekleri |
| CST816S | 0x15 | Dokunmatik |
| DRV2605L | 0x5A | LRA için titreşim sürücüsü |
| MAX17048 | 0x36 | Yakıt göstergesi (pil seviyesi) |
| TCA6416A | 0x20 | 16 bit GPIO genişletici |

Adresler yaygın varsayılanlardır; kullanılan parça ve modüllere göre doğrulayın.

| Genişletici pini | Sinyal | Yön | Notlar |
|---|---|---|---|
| P0_0 | `FPGA_PWR_EN` | çıkış | Dış pull-down. Genişletici tüm pinler giriş olarak açılır, böylece FPGA kapalı kalır. |
| P0_1 | `FPGA_RECONFIG_N` | open-drain (düşük sür veya giriş) | Pull-up anahtarlı hatta |
| P0_2 | `FPGA_DONE` | giriş | Pull-down |
| P0_3 | `LCD_RST_N` | çıkış | |
| P0_4 | `TOUCH_RST_N` | çıkış | |
| P0_5 | `TOUCH_INT` | giriş | |
| P0_6 | `IMU_INT1` | giriş | Bilek eğme / dokunma |
| P0_7 | `CHG_STAT` | giriş | |
| P1_0–P1_7 | boş | — | |

Genişletici üzerinden dokunma gecikmesi (kesme, genişletici okuma, dokunmatik okuma) yaklaşık 0,2 ms'dir; 16 ms'lik bir karenin çok altındadır.

---

## 8. FPGA yapılandırma sırası (ESP32 yönetir)

| Adım | İşlem | Zaman aşımı / hata |
|---|---|---|
| 1 | Lite modu çizimini durdur ve ESP32'nin LCD pinlerini high-Z yap (panel görüntüsünü korur). Pinleri güvenli duruma getir (§7.3). Genişletici üzerinden `FPGA_PWR_EN = 1` yap. | — |
| 2 | Hatları bekle: 5 ms (eklenirse `PGOOD`). | — |
| 3 | `FPGA_RECONFIG_N`'yi ≥ 1 ms düşük tut (veri sayfasına göre TBC), sonra bırak. `T_INIT` = 10 ms bekle (geçici, TBC). | — |
| 4 | Bir yuva seç (§9.3). İmaj başlığını oku; `magic`, `header_crc32` ve `image_type = 1`'i kontrol et. | Geçersiz → sonraki yuva |
| 5 | Bitstream'i aktar: bir NAND sayfasını RAM tamponuna oku, sonra Gowin SSPI komut dizisiyle (config-enable / write-SRAM / config-disable; opkodlar Gowin belgelerine göre, TBC) SSPI üzerinden yaz (`FPGA_SSPI_CS_N`). Aktarırken CRC-32 hesapla. | CRC uyuşmazlığı → iptal, sonraki yuva |
| 6 | `FPGA_DONE = 1`'i bekle. Sonra ESP'nin tüm NAND/SSPI pinlerini **high-Z** yap, UART1'i yapılandır ve `HELLO` gelir gelmez `HELLO_RSP` gönder (§10.4). | `DONE` 200 ms içinde yükselmezse → gücü kapat-aç, sonraki yuva |
| 7 | Boot ROM `HELLO(stage=0)`. | `DONE`'dan sonra 500 ms içinde gelmezse → başarısız açılış |
| 8 | Zephyr uygulaması `HELLO(stage=2)`. | 2 s içinde gelmezse → başarısız açılış |
| 9 | ÇALIŞMA durumuna geç (§11). | |

Boot ROM'un `HELLO_RSP`'yi almadan NAND'e dokunması **YASAKTIR**. Bu mesaj, NAND devrinin yazılım yarısıdır.

---

## 9. NAND yerleşimi ve imaj biçimi

### 9.1 Geometri (nihai parça numarasına göre TBC)

Varsayım: 2048 baytlık sayfa + 64 bayt yedek, blok başına 64 sayfa (128 KB blok), yonga üstü ECC etkin. Blok 0'ın sağlam olduğu üretici tarafından garanti edilir.

### 9.2 Sabit bölüm yerleşimi

| Ofset | Boyut | Bölüm | Yazan |
|---|---|---|---|
| `0x0000_0000` | 1 MB | `ident`: seri numarası, donanım revizyonu, kalibrasyon | fabrika |
| `0x0010_0000` | 4 MB | `bit_golden`: kurtarma bitstream'i | yalnızca fabrika |
| `0x0050_0000` | 4 MB | `bit_a`: bitstream, A yuvası | ESP32 OTA |
| `0x0090_0000` | 4 MB | `bit_b`: bitstream, B yuvası | ESP32 OTA |
| `0x00D0_0000` | 4 MB | `fw_a`: Zephyr yazılımı, A yuvası | ESP32 OTA |
| `0x0110_0000` | 4 MB | `fw_b`: Zephyr yazılımı, B yuvası | ESP32 OTA |
| `0x0150_0000` | 11 MB | ayrılmış | — |
| `0x0200_0000` | 32 MB | `save`: oyun kayıtları ve ayarlar | yalnızca FPGA |
| `0x0400_0000` | kalan | `assets`: içerik paketleri (oyunlar, GIF'ler, kendi ROM dökümleriniz) | ESP32 (BLE ile yükleme) |

- `save` dışındaki tüm bölümler **bozuk bloğu atlayan** doğrusal depolama kullanır. Fabrika bozuk blok işareti (0. sayfanın 0. yedek baytı) `0xFF` olmayan bir blok atlanır ve imaj bir sonraki sağlam blokta devam eder. Bölüm boyutları beklenen imaj boyutunun en az 3 katı pay bırakır (bitstream: GW2AR-18'de yaklaşık 0,5 MB, GW5A'da yaklaşık 1 MB).
- ESP32 yalnızca `bit_*`, `fw_*` ve `assets` bölümlerine, yalnızca FPGA kapalıyken yazmak **ZORUNDADIR**. **ESP32 `save`'e asla dokunmaz.**
- `assets` dizin biçimi ve `save` yuva biçimi SDK ile birlikte tanımlanacaktır (D-8).

### 9.3 Yuva seçimi

Bir yuva çifti A = (`bit_a`, `fw_a`) veya B = (`bit_b`, `fw_b`)'dir; birlikte güncellenirler. ESP32 `{active_slot, boot_attempts[2], slot_bad[2]}` bilgisini NAND'de değil, **kendi NVS'inde** tutar.

1. Başlıkları geçerli olan ve `slot_bad` işareti taşımayan yuvalar arasından en yüksek `generation` değerine sahip olanı kullan.
2. Her başarısız açılış (§8 adım 5–8) `boot_attempts`'i artırır. 3 başarısızlıktan sonra `slot_bad`'i ayarla ve diğer yuvaya geç.
3. İki yuva da bozuksa `bit_golden`'ı yükle. Onun boot ROM'u bir kurtarma ekranı gösterir ve BLE OTA bekler.
4. `HELLO(stage=2)`, o yuvanın `boot_attempts` değerini 0'a sıfırlar.

### 9.4 İmaj başlığı (64 bayt, little-endian, her ham imajın ilk sayfasında)

| Ofset | Alan | Tür | Değer |
|---|---|---|---|
| 0x00 | `magic` | u32 | `0x4D49_3157` ("W1IM") |
| 0x04 | `header_version` | u16 | 1 |
| 0x06 | `image_type` | u16 | 1 = bitstream, 2 = Zephyr yazılımı, 3 = içerik paketi |
| 0x08 | `length` | u32 | Yük baytları (başlık dahil değil) |
| 0x0C | `crc32` | u32 | Yükün CRC-32/IEEE değeri |
| 0x10 | `generation` | u32 | Monoton artar; yüksek olan kazanır |
| 0x14 | `version` | u32 | `[31:24]` ana, `[23:16]` alt, `[15:0]` derleme |
| 0x18 | `flags` | u32 | `[0]` golden |
| 0x1C | `load_addr` | u32 | Yazılım: yükün kopyalanacağı RAM adresi. Diğerlerinde 0. |
| 0x20 | `entry` | u32 | Yazılım: atlama adresi. Diğerlerinde 0. |
| 0x24 | ayrılmış | 24 B | 0 |
| 0x3C | `header_crc32` | u32 | 0x00–0x3B üzerinde CRC-32/IEEE |

Yük **bir sonraki sayfada** başlar.

**Yazılım yükü** (`image_type = 2`) düz bir `zephyr.bin` dosyasıdır. Boot ROM onu `load_addr`'e (normalde `0x8000_0000`) kopyalar, `crc32`'yi kontrol eder, sonra kesmeler kapalıyken M-modunda `entry`'ye atlar.

---

## 10. ESP32 ↔ FPGA bağlantı protokolü (UART1)

### 10.1 Fiziksel katman

8N1, donanım akış denetimi yok, hızlar §5.2'deki gibi. FPGA tarafında 16550'nin 16 baytlık FIFO'su vardır; bu, 937 500 baud'da yaklaşık **170 µs**'lik bir RX kesme gecikmesi payı verir. Kaçırılan bir bayt yalnızca bir yeniden gönderime mal olur (§10.3).

### 10.2 Çerçeveleme

Her çerçeve **COBS ile kodlanır** ve `0x00` ayracıyla biter. Kodlamadan önce bir çerçeve şöyle görünür:

```
| type u8 | seq u8 | len u16 LE | payload[len] | crc16 u16 LE |
```

- `len` ≤ 256.
- `crc16`, `type..payload` üzerinde CRC-16/CCITT-FALSE'tur (polinom 0x1021, başlangıç 0xFFFF).
- Alıcı, CRC'si ya da uzunluğu hatalı veya COBS hatası olan her çerçeveyi atar ve yanıt vermez.

### 10.3 Güvenilirlik

- **Her yönde bağımsız olarak dur-ve-bekle.** `ACK` dışındaki her çerçeve, 20 ms içinde kendi `seq` değerini taşıyan bir `ACK` ile onaylanmak **ZORUNDADIR**. Aksi halde gönderen en fazla 3 kez yeniden gönderir, sonra bir bağlantı hatası bildirir.
- `seq` her yönde yeni çerçeve başına 1 artar (ve başa sarar). Aynı `seq`'i art arda iki kez gören alıcı onu yeniden onaylar ama iki kez teslim etmez.
- Gönderen, `HELLO` / `HELLO_RSP`'de `seq`'i 0'a sıfırlar.

### 10.4 Mesajlar

| Tür | Ad | Yön | Yük |
|---|---|---|---|
| 0x00 | `ACK` | ↔ | `acked_seq u8, status u8` (0 = tamam, 1 = bilinmeyen tür, 2 = meşgul) |
| 0x01 | `HELLO` | F→E | `stage u8` (0 = boot ROM, 1 = Zephyr çekirdeği açık, 2 = uygulama hazır), `sysctl_version u32` |
| 0x02 | `HELLO_RSP` | E→F | `boot_slot u8` (0 = A, 1 = B, 2 = golden), `esp_fw_version u32`, `unix_ms u64`, `wake_reason u8` |
| 0x10 | `TIME_SYNC` | E→F | `unix_ms u64, tz_offset_min i16` |
| 0x11 | `BATTERY` | E→F | `mv u16, soc_pct u8, flags u8` (`[0]` şarj oluyor, `[1]` Qi var, `[2]` düşük) |
| 0x12 | `IMU_EVENT` | E→F | `event u8` (1 bilek eğme, 2 dokunma, 3 çift dokunma, 4 herhangi hareket, 5 hareketsizlik), `t_ms u32` |
| 0x13 | `IMU_SAMPLES` | E→F | `count u8, odr_hz u16, {ax,ay,az,gx,gy,gz i16} × count` (count ≤ 21) |
| 0x14 | `IMU_STREAM_CTRL` | F→E | `enable u8, odr_hz u16` (uygulamalar için jest girişi) |
| 0x15 | `TOUCH_EVENT` | E→F | `event u8` (1 basma, 2 bırakma, 3 sürükleme, 4 uzun basma, 5–8 yukarı/aşağı/sola/sağa kaydırma), `x u8, y u8, t_ms u32` |
| 0x16 | `HAPTIC` | F→E | `effect u8` (DRV2605L kütüphane efekt kimliği), `repeat u8` |
| 0x17 | `BACKLIGHT` | F→E | `level u8, fade_ms u16` |
| 0x18 | `WEATHER` | E→F | `temp_c_x10 i16, condition u16` (Gadgetbridge'in gönderdiği şekliyle), `humidity u8`, ardından UTF-8 konum |
| 0x20 | `BLE_RX` | E→F | `channel u8, data[]` |
| 0x21 | `BLE_TX` | F→E | `channel u8, data[]` |
| 0x22 | `NOTIFICATION` | E→F | `id u32, kind u8` (1 mesaj, 2 gelen arama, 3 diğer), `n_replies u8`, ardından NUL ile ayrılmış UTF-8 alanlar: uygulama, başlık, gövde (sığacak kadar kısaltılır) |
| 0x23 | `NOTIFY_ACTION` | F→E | `id u32, action u8` (1 kapat, 2 aramayı kabul et, 3 aramayı reddet, 4 hazır yanıt), `reply_index u8` |
| 0x30 | `PWR_DOWN_REQ` | E→F | `reason u8` (1 pil düşük, 2 uyku kabul edildi, 3 kullanıcı, 4 OTA), `grace_ms u16` |
| 0x31 | `PWR_DOWN_ACK` | F→E | boş. Kayıt verileri yazıldı, güç kesilebilir. |
| 0x32 | `SLEEP_REQ` | F→E | `wake_mask u32` (`[0]` eğme, `[1]` dokunma, `[2]` BLE, `[3]` Qi, `[4]` zamanlayıcı), `wake_after_s u32` |
| 0x33 | `HEARTBEAT` | F→E | `uptime_s u32, load_pct u8` |
| 0x40 | `LOG` | F→E | UTF-8 metin. ESP32 bunu BLE üzerinden iletir. **Portsuz saatteki tek konsol budur.** |
| 0x7F | `ERROR` | ↔ | `code u16, detail[]` |

Bilinmeyen türler `status = 1` ile onaylanmak ve yok sayılmak **ZORUNDADIR**; böylece iki taraf da diğerini bozmadan mesaj ekleyebilir.

---

## 11. Güç durum makinesi (ESP32)

```
            uyanma: eğme / dokunma / BLE / Qi / zamanlayıcı
   ┌───────┐ ─────────────────────────────────► ┌──────────┐  DONE   ┌─────────┐ HELLO(2) ┌────────┐
   │KAPALI │                                    │ YAPILAND.│ ──────► │ AÇILIŞ  │ ───────► │ÇALIŞMA │
   └───────┘ ◄────────────┐                     │ (§8 1–6) │         │ (§8 7–8)│          └────────┘
      ▲                   │ 3× hata → sonraki   └──────────┘         └─────────┘             │
      │                   │ yuva / golden            │ hata               │ hata             │
      │                   └──────────────────────────┴────────────────────┘                  │
      │   PWR_EN=0     ┌──────────┐   PWR_DOWN_REQ   (SLEEP_REQ, pil düşük,                  │
      └─────────────── │ KAPANIŞ  │ ◄────────────────  OTA ya da 5 heartbeat kaçırıldı) ─────┘
                       └──────────┘
```

- **ÇALIŞMA:** her 1 s'de bir `HEARTBEAT`. Art arda 5 tanesi kaçırılırsa ESP32 bunu donma sayar: gücü zorla kapatıp açar ve başarısız açılış olarak sayar.
- **KAPANIŞ:** `PWR_DOWN_REQ` gönder (varsayılan `grace_ms` = 2000). `PWR_DOWN_ACK` gelince ya da bekleme süresi dolunca §7.3'teki güvenli pin durumunu uygula, sonra `FPGA_PWR_EN = 0`. `save` alanı copy-on-write yuvaları kullanır; bu yüzden bir zaman aşımı en fazla o anda yazılan kaydı kaybettirir, eski kayıtları asla.
- **KAPALI = Lite modu:** FPGA beslemesizdir. Ekranın (saat kadranı, bildirimler, hava durumu, arama ekranı) ve BLE bağlantısının sahibi ESP32'dir; güncellemeler arasında hafif uykuya geçer ve `EXP_INT_N` (eğme, dokunma, şarj), BLE ve kendi RTC zamanlayıcısıyla uyanır. Bir oyun veya uygulama açmak YAPILANDIRMA'ya geçirir.
- **Kapanışta ekran devri:** FPGA, `PWR_DOWN_ACK` göndermeden önce devam eden ekran DMA'sını bitirmek ve ekranı sürmeyi bırakmak **ZORUNDADIR**. `FPGA_PWR_EN = 0` olduktan sonra ekranı ESP32 geri alır.

---

## 12. Zephyr portu (FPGA tarafı)

### 12.1 Port yapısı

| Parça | Yol | Durum |
|---|---|---|
| SoC | `soc/watch1/` | Yeni. Kconfig, CPU'nun gerçekten uyguladığı RISC-V ISA uzantılarını seçer; MMU yok, S-modu yok. |
| Kart | `boards/watch1/sandbox/`, sonra `boards/watch1/watch/` | Yeni |
| Zamanlayıcı, PLIC, UART | — | **Hazır Zephyr sürücüleri**: `riscv,machine-timer`, `sifive,plic-1.0.0`, `ns16550` |
| Ekran | `drivers/mipi_dbi/` | Yeni: **DISP_DMA için bir MIPI-DBI sürücüsü**. Zephyr'in hazır `galaxycore,gc9x01x` panel sürücüsü ve LVGL bunun üstünde çalışır. |
| NAND | `drivers/flash/` | Yeni: `watch1,spinand-ctrl` |
| ESP32 bağlantısı | `modules/w1link/` | Yeni: UART1 üzerinden §10 protokolü. ESP32 tarafıyla ortak C kodu. |
| TCM yerleşimi | SoC linker betiği | Sık kullanılan kod ve veriler için `.itcm` / `.dtcm` çıktı bölümleri |
| 2D grafik motoru | TBC | Spesifikasyonu bekleniyor |

### 12.2 Sandbox devicetree iskeleti

Özellik adları güncel Zephyr binding'lerini izler; sabitlediğiniz Zephyr sürümüne göre kontrol edin.

```dts
/dts-v1/;
#include <zephyr/dt-bindings/display/panel.h>

/ {
	#address-cells = <1>;
	#size-cells = <1>;
	compatible = "watch1,sandbox";
	model = "Watch 1 sandbox (Tang Nano 20K)";

	chosen {
		zephyr,console = &uart0;
		zephyr,shell-uart = &uart0;
		zephyr,sram = &ram;
		zephyr,display = &lcd;
	};

	cpus {
		#address-cells = <1>;
		#size-cells = <0>;
		cpu0: cpu@0 {
			device_type = "cpu";
			compatible = "watch1,rv32", "riscv";
			reg = <0>;
			riscv,isa = "rv32imc_zicsr_zifencei_zba_zbb";
			clock-frequency = <75000000>;
			cpu0_intc: interrupt-controller {
				compatible = "riscv,cpu-intc";
				#address-cells = <0>;
				#interrupt-cells = <1>;
				interrupt-controller;
			};
		};
	};

	soc {
		#address-cells = <1>;
		#size-cells = <1>;
		compatible = "simple-bus";
		ranges;

		ram: memory@80000000 {
			compatible = "mmio-sram";
			reg = <0x80000000 0x00800000>;
		};

		mtimer: timer@200bff8 {
			compatible = "riscv,machine-timer";
			reg = <0x0200bff8 0x8 0x02004000 0x8>;
			reg-names = "mtime", "mtimecmp";
			interrupts-extended = <&cpu0_intc 7>;
		};

		plic: interrupt-controller@c000000 {
			compatible = "sifive,plic-1.0.0";
			reg = <0x0c000000 0x00001000
			       0x0c002000 0x00001000
			       0x0c200000 0x00010000>;
			reg-names = "prio", "irq_en", "reg";
			#address-cells = <0>;
			#interrupt-cells = <2>;
			interrupt-controller;
			interrupts-extended = <&cpu0_intc 11>;
			riscv,max-priority = <7>;
			riscv,ndev = <7>;
		};

		uart0: serial@10000000 {
			compatible = "ns16550";
			reg = <0x10000000 0x1000>;
			reg-shift = <2>;
			clock-frequency = <75000000>;
			current-speed = <115200>;
			interrupt-parent = <&plic>;
			interrupts = <1 1>;
		};

		uart1: serial@10001000 {
			compatible = "ns16550";
			reg = <0x10001000 0x1000>;
			reg-shift = <2>;
			clock-frequency = <75000000>;
			current-speed = <937500>;
			interrupt-parent = <&plic>;
			interrupts = <2 1>;
		};

		dbi: mipi-dbi@10002000 {
			compatible = "watch1,disp-dma";
			reg = <0x10002000 0x1000>;
			interrupt-parent = <&plic>;
			interrupts = <3 1>;
			#address-cells = <1>;
			#size-cells = <0>;

			lcd: display@0 {
				compatible = "galaxycore,gc9x01x";
				reg = <0>;
				mipi-max-frequency = <37500000>;
				pixel-format = <PANEL_PIXEL_FORMAT_RGB_565>;
				width = <240>;
				height = <240>;
			};
		};

		nand: flash-controller@10003000 {
			compatible = "watch1,spinand-ctrl";
			reg = <0x10003000 0x1000 0x10008000 0x1000>;
			reg-names = "regs", "buf";
			interrupt-parent = <&plic>;
			interrupts = <4 1>;
		};
	};
};
```

---

## 13. Açık kararlar ve TBC'ler

| ID | Konu | Öneri |
|---|---|---|
| **D-1** | Boştaki güç / çift mod | **Kabul edildi (rev 0.3).** Lite modu: FPGA kapalı, ekranı ESP32 sürer. Full modu: oyunlar ve uygulamalar için FPGA + Zephyr. Bkz. §1, §7, §11. |
| D-2 | CPU ISA'sı ve modları | **RV32IMC + Zicsr, Zifencei, Zicntr, Zihpm, Zba, Zbb, Zicbom**, yalnızca M-modu. A yok (Zephyr, RV32IMC olan ESP32-C3'te olduğu gibi onsuz çalışır), F yok, MMU yok. İlk aşama planı `docs/watch1/CPU_PLAN_FROM_SCRATCH.md`; yapılan çekirdek `CPU_V2.md`'de anlatılıyor. |
| D-3 | NAND parça numarası ve geometrisi | Tam Winbond 8 Gb parçasını, sayfa/blok boyutunu ve bozuk blok işaretinin yerini doğrulayın. §9.1'i güncelleyin. |
| D-4 | Tang Nano 20K SSPI erişimi | Şemada MODE ve SSPI pinlerine erişilip erişilemediğini kontrol edin. Yedek: ESP32 JTAG üzerinden yapılandırır (aynı imaj biçimi, farklı aktarım) ya da ilk denemelerde kart üstü NOR'dan MSPI. |
| D-5 | Gowin SSPI ayrıntıları | `T_INIT`, `RECONFIG_N` darbe genişliği, SSPI opkodları ve çift amaçlı pin seçeneği; GW2A/GW5A programlama kılavuzlarından. |
| D-6 | Sandbox RAM'i | **Çözüldü:** 8 MB; Zephyr, iki framebuffer ve oyun verileri için fazlasıyla yeterli. |
| D-7 | Nihai `sys_clk` | **GW5A'da 130 MHz hedef**, 100 MHz yedek. Ekran SPI saati `sys_clk / (2 × (DIV+1))`'dir: 130 MHz'te 65 veya 32,5 MHz, 100 MHz'te 50 MHz. 32,5 MHz tam kareleri yaklaşık 35 fps ile sınırlar; bu yüzden ya panel 65 MHz'i kabul etmeli ya da ekran yolunun kesirli bir saat üretecine ihtiyacı var (DMA rev 2 / 2D motor). |
| D-8 | `assets` ve `save` biçimleri | İçerik paketi dizini (salt okunur, bozuk bloğu atlayan) ve copy-on-write kayıt yuvası biçimi. SDK ile tanımlanacak. |
| D-9 | Telefon protokolü | Android (Galaxy S25 FE), **Gadgetbridge** üzerinden. ESP32'nin uygulayacağı Gadgetbridge cihaz protokolünü seçin (örneğin Nordic UART üzerinden JSON kullanan Bangle.js protokolü) ve hazır yanıtları destekleyip desteklemediğini kontrol edin. |
| D-10 | Ekran yalıtım anahtarı | Dörtlü FET veri yolu anahtarı (SN74CBTLV3125 sınıfı; enable girişleri aktif-düşüktür, bu yüzden ters çevrilmiş `FPGA_PWR_EN` ile sürün). |
| D-11 | Nihai FPGA boyutu | GW5A-25'e CPU ve 2D motor sığar. Donanımda GBA emülasyonu kabaca 60K LUT sınıfı bir parça gerektirir (GW5AT-60 veya üstü); bu da daha büyük kılıf ve daha fazla statik güç demektir. Watch 1 için planlanmıyor. |

---

## 14. Sandbox farkları (Tang Nano 20K)

| Alan | Nihai | Sandbox |
|---|---|---|
| FPGA | GW5A | GW2AR-18, 75 MHz |
| RAM | PSRAM, boyut TBC | `0x8000_0000`'da 8 MB gömülü SDRAM |
| Güç kesme | `FPGA_PWR_EN` üzerinde yük anahtarı | Fiziksel değil. Güç kapat-aç yerine bir RECONFIG_N darbesi kullanılır. |
| Yapılandırma | ESP32 → SSPI | Erişilebilirse SSPI, değilse JTAG veya kart üstü NOR (D-4) |
| NAND | PCB üzerinde | Header'a bağlı Winbond SPI-NAND modülü |
| Konsol | BLE üzerinden `LOG` | Kart üstü BL616 USB-UART üzerinden UART0 |
| ESP32 | PCB üzerinde C3FH4 | ESP32-C3 geliştirme kartı. GPIO18/19 USB'de kalır, bu yüzden `LCD_BL_PWM` ve `LCD_CS_N` çıkarılır (arka ışık hep açık, CS sabit düşük). |
| Ekran | Saat PCB'sinde | CST816S dokunmatikli 1,28″ GC9A01 modülü |
| I2C cihazları | Saat PCB'sinde | BMI270, DRV2605L + LRA, MAX17048, TCA6416A modülleri |

---

## 15. Revizyon geçmişi

| Rev | Tarih | Değişiklik |
|---|---|---|
| 0.1 | 2026-11-10 | İlk taslak |
| 0.2 | 2026-11-10 | Linux çıkarıldı; FPGA'da Zephyr (yalnızca M-modu, 1 PLIC bağlamı). Açılış paketi yerine düz bir Zephyr imajı (başlığa `load_addr` / `entry` eklendi). NAND: `boot_*` → `fw_*` (4 MB), `ubi` → `save` + `assets`. Linux DT yerine Zephyr port planı ve devicetree. |
| 0.3 | 2026-11-10 | Çift mod kabul edildi. Dokunmatik, titreşim, yakıt göstergesi ve GPIO genişletici I2C'ye eklendi. Arka ışık ESP32'ye taşındı (PWM bloğu kaldırıldı). ESP32 pin listesi yeniden yazıldı (15/15), ekran yalıtım anahtarı, SRAM yerine ITCM/DTCM, önbelleklenebilirlik kuralı, ISA A'sız RV32IMC + Zba/Zbb/Zicbom olarak belirlendi, nihai hedef 130 MHz, dokunma, titreşim, arka ışık, hava durumu ve bildirimler için bağlantı mesajları. |
