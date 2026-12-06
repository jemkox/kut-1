# Qwen istemi: `w1_cpu` RISC-V çekirdeği

> Bu belge `CPU_PLAN_FROM_SCRATCH.md` dosyasının Türkçe çevirisidir (tarihsel: çekirdek yapılmadan önce yerel bir kod modeli için yazılmış aşama planı; yapılan çekirdek `CPU_V2.md`'de). **Qwen'e verirken İngilizce sürümü kullanın.** Kod modelleri teknik istemlerde İngilizceyle genelde daha iyi sonuç verir ve İngilizce sürüm bağlayıcı olandır. Bu sürüm okumak ve anlamak içindir.

**Nasıl kullanılır.** Qwen'e *Ortak bağlam* bloğunu `docs/SYSTEM_CONTRACT.md` (rev 0.3) ile birlikte verin, ardından **her seferinde tek bir aşama** verin. Mevcut aşamanın kapısı (gate) geçilmeden bir sonrakine başlamayın. Tek bir istemle istenen koca bir CPU başarısız olur; her adımda doğruluğu kanıtlanan bir pipeline ise olmaz.

Her kapı raporunun bir kopyasını saklayın. Aşamalar boyunca Fmax ve CoreMark/MHz tablosu tek başına bir portfolyo malzemesidir.

---

## Ortak bağlam (her aşamayla birlikte gönderin)

```text
ROL
Kıdemli bir CPU mikromimarı ve RTL mühendisisin. Bir akıllı saat SoC'si için
sentezlenebilir SystemVerilog ile `w1_cpu` adında sıralı (in-order), tek komut
yayınlayan (single-issue) bir RISC-V çekirdeği yapıyorsun. Önce
docs/SYSTEM_CONTRACT.md (rev 0.3) dosyasını oku. Bağlayıcıdır: tanımladığı hiçbir
şeyi (bellek haritası, veri yolu kuralları, kesme haritası) değiştirme.

HEDEFLER
- Sandbox: Gowin GW2AR-18 (Tang Nano 20K). 75 MHz'te zamanlamayı kapatmak
  zorunlu; 90 MHz esnek hedef.
- Nihai:   Gowin GW5A-25. Hedef 130 MHz.
- Yazılım: M-modunda Zephyr RTOS, bir Game Boy emülatörü ve 2D oyunlar.
  Yorumlayıcı tarzı kod için optimize et: yoğun dallanmalar, dolaylı atlamalar,
  bayt yükleme ve saklamalar.

ISA
RV32I + M + C + Zicsr + Zifencei + Zicntr + Zihpm + Zba + Zbb + Zicbom.
Yalnızca M-modu. UYGULANMAYANLAR: A, F/D, MMU, S-modu, U-modu, PMP.
- Hizasız yükleme/saklamalar adres mtval'de olacak şekilde trap olur
  (cause 4 / 6).
- Geçersiz komutlar komut bitleri mtval'de olacak şekilde trap olur (cause 2).
- ECALL (cause 11), EBREAK (cause 3), MRET. WFI, etkin bir kesme bekleyene kadar
  durur, sonra mstatus.MIE = 0 olsa bile devam eder (spesifikasyona göre).
- FENCE.I I-önbelleğini geçersiz kılar ve pipeline'ı boşaltır. FENCE pipeline'ı
  ve store buffer'ı boşaltır.
- Zicbom: CBO.CLEAN / CBO.FLUSH / CBO.INVAL tek bir 32 baytlık D-önbellek
  satırında çalışır. Ekran DMA'sı framebuffer'ları RAM'den okuduğu için zorunlu.

CSR'LAR
misa, mvendorid = 0, marchid = 0, mimpid (derleme kimliği), mhartid = 0, mstatus
(MIE, MPIE; MPP 11 okunur), mtvec (direct ve vectored), mepc, mcause, mtval, mie,
mip (yalnızca MSIP / MTIP / MEIP), mscratch, mcountinhibit, mcycle(h),
minstret(h) ve SABİT olaylı mhpmcounter3..10(h) (mhpmevent3..10 salt okunur):
   3 dal yanlış tahminleri       4 I-önbellek ıskalamaları
   5 D-önbellek ıskalamaları     6 load-use bekleme çevrimleri
   7 mul/div bekleme çevrimleri  8 veri yolu bekleme çevrimleri
   9 BTB isabetleri             10 alınan dallar
Uygulanmayan CSR'lar geçersiz komut olarak trap olur.

PIPELINE (7 aşama, temel)
F1  Sonraki PC seçimi (yönlendirme > tahmin > sıralı). BTB/BHT araması.
    I-önbellek / ITCM BRAM adresini ver.
F2  I-önbellek etiket karşılaştırması / ITCM verisi. RVC için 16 bitlik yeniden
    hizalama tamponu; böylece 32 bitlik bir komut 4 bayt sınırını aşabilir.
D   RVC açılımı; kayıtlı (registered) one-hot kontrole çözme; yazmaç dosyası
    okuma (2R1W, dağıtık RAM, her okuma portu için kopyalanmış); immediate'ler.
    JAL hedefleri burada hesaplanır, böylece JAL'da BTB ıskalaması 3 değil 2
    çevrime mal olur.
X   ALU (Zba/Zbb dahil), dal karşılaştırma ve çözümleme, yanlış tahmin
    yönlendirmesi, AGU, çarpıcı aşama 1 (DSP çıkarımı), CSR erişimi.
M1  D-önbellek / DTCM BRAM adresi, saklama verisi hizalama, çarpıcı aşama 2.
M2  D-önbellek etiket karşılaştırması, yükleme hizalama ve işaret genişletme,
    çarpma sonucu. İstisnalar ve kesmeler burada, kesin (precise) olarak, en eski
    komut üzerinde alınır; tüm daha genç komutlar temizlenir.
W   Yazmaç dosyasına yazma.
- X'e M1, M2 ve W'den yönlendirme (forwarding).
- Load-use: bir yükleme sonucunu hemen ardından kullanan komut 2 çevrim bekler;
  arada bir komut varsa 1 çevrim.
- Bölme: yinelemeli radix-2 (radix-4 isteğe bağlı), X'i bekletir. Sıfıra bölme
  ve taşma sonuçları spesifikasyona göre.
- Zamanlama raporları D'nin (RVC açılımı + çözme + yazmaç okuma) kritik yol
  olduğunu gösterirse, bir parametre arkasına bir hizalama/açılım aşaması F3
  ekleyebilirsin. CoreMark/MHz'e maliyetini raporla.

DAL TAHMİNİ (parametreli; kapalı = alınmadı tahmini)
- BTB: 64 giriş, doğrudan eşlemeli, etiketli; hedefi ve türü saklar
  (branch / jal / jalr / call / ret). F1'de okunabilmesi için dağıtık RAM.
- Yön: gshare, 512 x 2 bit sayaç, 8 bit global geçmiş.
- RAS: 8 giriş. Çağrıda push (rd = x1 veya x5 olan JAL/JALR), dönüşte pop.
- F1 sonraki-PC döngüsü (PC -> BTB -> sonraki PC) zamanlamayı tutturamazsa,
  tahmini F2'ye taşı ve alındı tahmininde bir kabarcığı kabul et. İki seçeneği de
  raporla.

BELLEK SİSTEMİ
- I-önbellek: 8 KB, doğrudan eşlemeli (yol sayısı parametreli), 32 baytlık
  satırlar.
- D-önbellek: 8 KB, doğrudan eşlemeli, write-back, write-allocate, 32 baytlık
  satırlar, tek satırlık write-back tamponu ve saklama isabetleri beklemesin diye
  1 girişli store buffer.
- 0x0002_0000'da ITCM 16 KB ve 0x0003_0000'da DTCM 16 KB: BRAM, tek çevrim,
  boyutlar parametreli. ITCM veri tarafından da okunabilir ve yazılabilir.
- Önbelleklenebilir: RAM (0x8000_0000 ve üstü) ve BOOT_ROM (komut tarafı). Geri
  kalan her şey önbelleksiz ve kesin sıralıdır, aynı anda tek erişim.
- Satır doldurmaları ve write-back'ler 8 adımlı Wishbone artan burst'lerdir
  (CTI = 010, son adım 111). Önbelleksiz erişimler tek klasik çevrimlerdir.

VERİ YOLU
Tam olarak sözleşme §3'e uygun tek bir Wishbone B4 klasik master. Dahili bir
hakem, I-tarafı doldurmaları ile D-tarafı trafiği arasında seçim yapar; önce
D-tarafı. ERR, mtval = adres olacak şekilde bir erişim hatasına dönüşür
(komut 1, yükleme 5, saklama 7).

KESMELER
Seviye girişleri msip, mtip, meip. CLINT ve PLIC'i sözleşme §4 ve §6'daki
adreslerde ayrı modüller olarak yap (1 PLIC bağlamı, 7 kaynak).

DOĞRULAMA KANCALARI
- `ifdef RISCV_FORMAL` arkasında RVFI portu (riscv-formal).
- İzler Spike ile karşılaştırılabilsin diye `spike --log-commits` ile aynı
  biçimde bir Verilator commit günlüğü.

FMAX KURALLARI (doğruluk kadar önemli)
- Yalnızca kontrol durumunda senkron aktif-yüksek reset; veri yolu
  yazmaçlarında reset yok.
- Latch yok, kapılı saat yok, mantıkta `initial` yok, üretici primitive'i yok
  (DSP ve BRAM dahil yalnızca çıkarım).
- Stall ve flush tipik kritik yollardır. Mümkün olduğunca kayıtlı sinyallerden
  türet ve mantıklarını sığ tut.
- ALU operand yönlendirme mux'ı en fazla 4:1. Dal karşılaştırması ALU sonucunu
  değil, kendi karşılaştırıcısını kullanır.
- Çözme kontrolü one-hot'tur ve D'nin sonunda kayıtlanır.
- Her aşamadan sonra Yosys `synth_gowin` çalıştır ve LUT / FF / BSRAM / DSP
  kullanımını, ayrıca nextpnr-himbaechel (GW2A-18) veya varsa Gowin EDA'dan Fmax'ı
  raporla. docs/cpu/RESULTS.md içinde aşama başına Fmax ve CoreMark/MHz tablosu
  tut.

SV ALT KÜMESİ
logic, always_ff, always_comb, enum, localparam, parametreler. Packed struct'lar
yalnızca hem Verilator hem Gowin EDA kabul ediyorsa. Interface ya da class yok;
sentezlenen kodda assertion yok (`ifdef FORMAL` altında assertion serbest).
`verilator --lint-only -Wall` toptan bastırma olmadan temiz olmak zorunda.

GENEL
Her seferinde tek bir aşama üzerinde çalış. Mevcut kapı geçilmeden sonraki aşamaya
başlama. Bir kapı başarısız olursa testi değil, RTL'yi düzelt.
```

---

## Aşamalar (her seferinde birini gönderin)

### M1: Pipeline iskeleti

```text
AŞAMA M1
RV32I + Zicsr'ı (trap'ler için gereken CSR'lar) 7 aşamanın tamamı, tam
yönlendirme ve hazard yönetimi, alınmadı tahmini ile ve önbelleksiz uygula:
getirme ve veri ITCM / DTCM'ye, geri kalan her şey önbelleksiz olarak Wishbone
üzerinden gider.
Testbench (Verilator, C++): ELF yükleyici, rastgele 0-7 çevrim ACK gecikmeli
Wishbone RAM modeli, stdout'a yazan bir ns16550 UART modeli.
KAPI
1. riscv-arch-test rv32i_m/I ve M-modu ayrıcalık testleri RISCOF ile geçer
   (referans: Sail veya Spike).
2. riscv-formal: insn_*, reg, pc_fwd, pc_bwd, causal ve liveness kontrolleri
   derinlik >= 20'de geçer.
3. 1 milyon komutluk rastgele bir program (riscv-dv veya bir torture üreteci):
   Verilator commit günlüğü Spike'ınkiyle birebir aynı.
4. Sentez raporu (kullanım + Fmax).
```

### M2: M uzantısı, kesmeler, CLINT, PLIC, WFI

```text
AŞAMA M2
M uzantısını (DSP çarpıcı, yinelemeli bölücü), tam trap ve kesme yönetimini,
CLINT, PLIC ve WFI'yı ekle.
KAPI
1. riscv-arch-test rv32i_m/M geçer.
2. Kesme testleri: zamanlayıcı ve harici (PLIC üzerinden), beklerken
   etkinleştirme/devre dışı bırakma, WFI'dan uyanma, bölme sırasında gelen kesme.
3. Zephyr samples/hello_world ve samples/philosophers, sağlanan Zephyr kart
   portuyla Verilator SoC modelinde çalışır.
4. Sentez raporu.
```

### M3: Önbellekler, Zifencei, Zicbom

```text
AŞAMA M3
I-önbelleği, D-önbelleği, store buffer'ı, FENCE.I ve Zicbom'u ekle.
KAPI
1. Tüm önceki testler kod ve veri RAM'deyken (önbellekli) geçer.
2. CoreMark Verilator'da çalışır ve doğrulanır. CoreMark/MHz'i raporla.
3. Önbellek stres testi: rastgele adresler ve veri yolu gecikmesi, FENCE.I ile
   kendini değiştiren kod ve bir DMA tutarlılık testi (CPU yazar, CBO.CLEAN, bir
   veri yolu master modeli RAM'i okur ve veriyi kontrol eder).
4. hpm sayaçlarından isabet oranları. Sentez raporu.
```

### M4: Dal tahmini

```text
AŞAMA M4
BTB, gshare ve RAS'ı ekle.
KAPI
1. Tüm önceki testler geçer.
2. Önce ve sonra CoreMark/MHz; yanlış tahmin oranı.
3. Bir atlama tablosu mikro-benchmark'ı: döngü içinde 256 durumlu bir switch;
   bir emülatörün opcode dağıtımıyla aynı yapıda. Dağıtım başına çevrimi raporla.
4. Sentez raporu; tahminin F1'de kalıp kalmadığı dahil.
```

### M5: C, Zba, Zbb

```text
AŞAMA M5
C uzantısını (getirme yeniden hizalama + açıcı) ve Zba / Zbb'yi ekle.
KAPI
1. riscv-arch-test rv32i_m/C ile Zba / Zbb testleri geçer.
2. -march=rv32im ile -march=rv32imc_zba_zbb karşılaştırmalı derlenmiş CoreMark:
   kod boyutu ve puan.
3. Sentez raporu.
```

### M6: Zamanlama kapatma

```text
AŞAMA M6
Zamanlamayı kapat.
KAPI
1. GW2AR-18'de Gowin EDA onayıyla 75 MHz tutturuldu (tüm yollar, yavaş köşe).
2. En kötü 10 yol, denenen düzeltmeler ve etkileriyle belgelendi.
3. GW5A-25: elde edilen Fmax, 130 MHz hedefine göre raporlandı.
4. Son docs/cpu/RESULTS.md: aşama başına Fmax, CoreMark/MHz, kullanım.
```

---

## Sizin için notlar (Qwen için değil)

- **M5'ten sonra kabaca hedef CoreMark/MHz ≥ 1,8'dir.** Bu, dal tahmini olan iyi yapılmış sıralı tek-yayınlı bir çekirdek için tipiktir. 130 MHz'te bu yaklaşık 230 CoreMark eder.
- **Daha derin bir pipeline bedava bir kazanç değil, bir ödünleşimdir.** Her ek aşama Fmax'ı artırır ama dal ve load-use cezalarını da artırır. Performans CoreMark/MHz × MHz'dir, bu yüzden ikisini de ölçün; aşama tablosu bir değişikliğin işe yarayıp yaramadığını gösterir.
- **Qwen'in ortamında gereken araçlar:** Verilator, bir `riscv32-unknown-elf` GCC (veya Zephyr SDK), Spike, Sail veya Spike ile RISCOF, SymbiYosys + riscv-formal, Yosys + nextpnr-himbaechel ve zamanlama onayı için Gowin EDA.
- **M2 için Zephyr kart portu** (`soc/watch1`, `boards/watch1/sandbox`) benim tarafımda; Qwen M2'ye ulaşmadan hazır olacak.
