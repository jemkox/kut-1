#!/usr/bin/env python3
"""Generate KUT1_Deri_Atolye_Rehberi_TR.pdf — complete 6-page Turkish leathercraft
guidebook (A4, 1:1 true-scale vector patterns + real renders + full instructions)
using pure A4 SVGs -> cairosvg -> pdfunite.
"""
import base64
import io
import re
import subprocess
import tempfile
from html import escape
from pathlib import Path
import cairosvg
from PIL import Image

ROOT = Path("/home/jemko/watch1")
SCHEM_DIR = ROOT / "hw/watch1/render/strap_schematics"
OUT_PDF = SCHEM_DIR / "KUT1_Deri_Atolye_Rehberi_TR.pdf"


def img_data_uri(path, max_px=1600):
    im = Image.open(path)
    if max(im.size) > max_px:
        im.thumbnail((max_px, max_px), Image.LANCZOS)
    buf = io.BytesIO()
    if im.mode in ("RGBA", "P"):
        im.save(buf, format="PNG", optimize=True)
        mime = "image/png"
    else:
        im.convert("RGB").save(buf, format="JPEG", quality=88)
        mime = "image/jpeg"
    b64 = base64.b64encode(buf.getvalue()).decode("ascii")
    return f"data:{mime};base64,{b64}"


def svg_inner(path):
    txt = Path(path).read_text(encoding="utf-8")
    m = re.search(r"<svg[^>]*>(.*)</svg>", txt, flags=re.S)
    return m.group(1) if m else ""


def page_wrap(page_no, total, subtitle, body):
    return f'''<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink"
 width="210mm" height="297mm" viewBox="0 0 210 297">
  <defs>
    <style>
      .t {{ font-family: "DejaVu Sans", sans-serif; fill: #241c17; }}
      .b {{ font-family: "DejaVu Sans", sans-serif; font-weight: bold; fill: #241c17; }}
      .m {{ font-family: "DejaVu Sans", sans-serif; fill: #6b5c4f; }}
      .acc {{ font-family: "DejaVu Sans", sans-serif; font-weight: bold; fill: #945424; }}
      .red {{ font-family: "DejaVu Sans", sans-serif; font-weight: bold; fill: #b8291f; }}
      .blu {{ font-family: "DejaVu Sans", sans-serif; fill: #245c9e; }}
    </style>
  </defs>
  <rect x="0" y="0" width="210" height="297" fill="#fbf8f3"/>
  <rect x="0" y="0" width="210" height="14" fill="#241c17"/>
  <text x="14" y="9.4" font-family="DejaVu Sans, sans-serif" font-weight="bold" font-size="3.4" fill="#f2e0bd">KUT-1  •  DERİ ATÖLYESİ ÜRETİM REHBERİ</text>
  <text x="196" y="9.4" text-anchor="end" font-family="DejaVu Sans, sans-serif" font-size="3.0" fill="#d1c7b8">{escape(subtitle)}</text>
  {body}
  <line x1="14" y1="285" x2="196" y2="285" stroke="#d1c2ad" stroke-width="0.25"/>
  <text x="14" y="290" class="m" font-size="2.6">KUT-1 A10 Saat Kordonu (22 mm → 18 mm) &amp; Kam Davulu R2 Deri Kapak (Ø126 mm)  •  Tüm ölçüler mm cinsindendir</text>
  <text x="196" y="290" text-anchor="end" class="acc" font-size="2.8">Sayfa {page_no} / {total}</text>
</svg>'''


def heading(x, y, text):
    return (
        f'<text x="{x}" y="{y}" class="acc" font-size="4.4">{escape(text)}</text>'
        f'<line x1="{x}" y1="{y+2.0}" x2="196" y2="{y+2.0}" stroke="#b88a3d" stroke-width="0.4"/>'
    )


def ruler_100mm(x, y):
    out = [f'<rect x="{x}" y="{y}" width="100" height="9" fill="#ffffff" stroke="#241c17" stroke-width="0.3"/>']
    for i in range(101):
        h = 5.5 if i % 10 == 0 else (3.5 if i % 5 == 0 else 2.0)
        sw = 0.28 if i % 10 == 0 else 0.14
        out.append(f'<line x1="{x+i}" y1="{y}" x2="{x+i}" y2="{y+h}" stroke="#241c17" stroke-width="{sw}"/>')
        if i % 20 == 0:
            anchor = "start" if i == 0 else ("end" if i == 100 else "middle")
            dx = 0.6 if i == 0 else (-0.6 if i == 100 else 0)
            out.append(f'<text x="{x+i+dx}" y="{y+8.1}" text-anchor="{anchor}" class="b" font-size="2.3">{i}</text>')
    out.append(f'<text x="{x+103}" y="{y+3.8}" class="red" font-size="2.9">100.0 mm KALİBRASYON CETVELİ</text>')
    out.append(f'<text x="{x+103}" y="{y+7.8}" class="t" font-size="2.6">Yazdırırken %100 (Gerçek Boyut) seçin ve cetvelle ölçün!</text>')
    return "\n".join(out)


def wrap_lines(text, max_chars=96):
    out = []
    for para in text.split("\n"):
        cur = ""
        for w in para.split():
            if len(cur) + len(w) + 1 <= max_chars:
                cur = (cur + " " + w).strip()
            else:
                if cur:
                    out.append(cur)
                cur = w
        if cur:
            out.append(cur)
    return out


def build():
    hero_uri = img_data_uri(ROOT / "hw/watch1/render/out/kut1_hero_full_4k.png", max_px=1500)
    kam_uri = img_data_uri(ROOT / "hw/watch1/kam/Kam_Vaketa_Set.png", max_px=1100)
    motif_uri = img_data_uri(ROOT / "hw/watch1/kam/R2/Motif_126mm_referans.png", max_px=1200)
    ma2_inner = svg_inner(SCHEM_DIR / "KUT1_strap_MA2_short.svg")
    mb1_inner = svg_inner(SCHEM_DIR / "KUT1_strap_MB1_long.svg")

    pages = []
    TOTAL = 6

    # ------------------------------------------------------------------ PAGE 1
    p1 = [
        '<text x="14" y="25" class="b" font-size="6.0">KUT-1 Saat Kordonu &amp; Kam Davulu Kapağı</text>',
        '<text x="14" y="31.5" class="m" font-size="3.6">Deri Atölyesi İçin Eksiksiz Görünüm, Ölçü, Üretim ve 1:1 Kalıp Rehberi</text>',
        '<rect x="14" y="36" width="182" height="102" fill="#141414" stroke="#d1c2ad" stroke-width="0.35"/>',
        f'<image x="14.5" y="36.5" width="181" height="101" preserveAspectRatio="xMidYMid meet" href="{hero_uri}"/>',
        '<text x="14" y="143" class="acc" font-size="3.0">FİNAL KORDON GÖRÜNÜMÜ — Koyu kahve/kestane bitkisel vaketa, bronz-altın titanyum kasa uyumlu.</text>',
        '<rect x="14" y="148" width="92" height="74" fill="#ffffff" stroke="#d1c2ad" stroke-width="0.35"/>',
        f'<image x="15" y="149" width="90" height="72" preserveAspectRatio="xMidYMid meet" href="{kam_uri}"/>',
        '<text x="14" y="226.5" class="acc" font-size="2.9">KAM DAVULU R2 KUTU KAPAĞI — Ø126 mm kalıplı vaketa.</text>',
        '<rect x="110" y="148" width="86" height="74" fill="#f4efe6" stroke="#b88a3d" stroke-width="0.4"/>',
        '<text x="114" y="155.5" class="acc" font-size="3.1">ATÖLYE İÇİN KRİTİK GÖRSEL KURALLAR</text>',
    ]
    rules = [
        "1. Hilal yönü: Düz masada bakıldığında",
        "   HER İKİ HİLALİN İÇİ SAAT KASASINA",
        "   (ortaya) bakar:  (  O  )",
        "2. Göktürk yazıları sağdan sola okunur.",
        "   Klişe/baskı yönü Sayfa 5'teki 1:1",
        "   kalıpla birebir aynı olmalıdır.",
        "3. Kordon 22 mm kulaktan başlar, 18 mm",
        "   tokaya daralır; 2 köprü (1 sabit,",
        "   1 hareketli) ve geniş bronz/siyah toka.",
        "4. ÖNCE 170×170 mm temiz vaketayı",
        "   Kam Davulu kapağı için ayırın!",
    ]
    yy = 162
    for ln in rules:
        p1.append(f'<text x="114" y="{yy}" class="t" font-size="2.85">{escape(ln)}</text>')
        yy += 5.1

    p1.append('<rect x="14" y="233" width="182" height="45" fill="#fcf0db" stroke="#945424" stroke-width="0.4"/>')
    p1.append('<text x="18" y="240.5" class="acc" font-size="3.3">BU REHBERDE NELER VAR?</text>')
    toc = [
        "• Sayfa 2: Tam kesim listesi (M ve S beden), deri kalınlıkları, kritik inceltme (traşlama) ölçüleri ve metal donanım.",
        "• Sayfa 3: Saat kordonu için 8 adımlı eksiksiz üretim talimatı (kesim, işleme, inceltme, astar, dikiş, perdah).",
        "• Sayfa 4: Kam Davulu R2 deri kutu kapağı (Ø126 mm) teknik kesiti ve ıslak kalıplama / işleme talimatı.",
        "• Sayfa 5: 1:1 GERÇEK ÖLÇEK A4 Saat Kordonu kalıpları (MA2 kısa, MB1 uzun, ML1/ML2 astar, K köprüler + 100 mm cetvel).",
        "• Sayfa 6: 1:1 GERÇEK ÖLÇEK A4 Kam Davulu Kapak kalıbı (170×170 mm ham kesim, Ø126 mm dış, Ø124 mm ahşap + motif).",
    ]
    yy = 247
    for ln in toc:
        p1.append(f'<text x="18" y="{yy}" class="t" font-size="2.75">{escape(ln)}</text>')
        yy += 5.6
    pages.append(page_wrap(1, TOTAL, "Görünüm & Genel Bakış", "\n".join(p1)))

    # ------------------------------------------------------------------ PAGE 2
    p2 = [heading(14, 24, "1. Tam Kesim Listesi (1 Adet Saat Kordonu + 1 Adet Kutu Kapağı)")]
    cols = [14, 30, 74, 98, 128, 155, 176]
    headers = ["Kod", "Parça Adı", "Deri", "M Beden (mm)", "S Beden (mm)", "Dikiş", "Delik"]
    y0 = 30
    p2.append(f'<rect x="14" y="{y0}" width="182" height="7.5" fill="#241c17"/>')
    for i, h in enumerate(headers):
        p2.append(f'<text x="{cols[i]+1.5}" y="{y0+5.1}" font-family="DejaVu Sans, sans-serif" font-weight="bold" font-size="2.8" fill="#ffffff">{escape(h)}</text>')

    rows = [
        ("MB1", "Uzun kordon (dış)", "Vaketa", "22.0 × 134.0", "22.0 × 119.0", "69 / 61", "7 (Ø2.2)"),
        ("ML1", "Uzun kordon (astar)", "Astar", "22.0 × 116.0", "22.0 × 101.0", "69 / 61", "7 (Ø2.2)"),
        ("MA2", "Kısa kordon (dış)", "Vaketa", "22.0 × 103.0", "22.0 × 93.0", "38 / 32", "Toka yarığı"),
        ("ML2", "Kısa kordon (astar)", "Astar", "22.0 × 65.0", "22.0 × 55.0", "38 / 32", "—"),
        ("K ×2", "Kordon köprüsü (2 ad.)", "Vaketa", "57.0 × 6.0", "57.0 × 6.0", "El dikiş", "—"),
        ("KAPAK", "Kam Davulu kapak", "Vaketa", "170 × 170 (ham)", "→ Ø126 bitmiş", "Yok", "—"),
    ]
    yy = y0 + 7.5
    for idx, r in enumerate(rows):
        bg = "#f4efe6" if idx % 2 == 0 else "#ffffff"
        p2.append(f'<rect x="14" y="{yy}" width="182" height="7.2" fill="{bg}" stroke="#d1c2ad" stroke-width="0.2"/>')
        for i, val in enumerate(r):
            cls = "b" if i == 0 else "t"
            p2.append(f'<text x="{cols[i]+1.5}" y="{yy+4.9}" class="{cls}" font-size="2.75">{escape(val)}</text>')
        yy += 7.2

    p2.append(f'<text x="14" y="{yy+4.8}" class="m" font-size="2.7">Not: M (standart 16–20 cm bilek) ve S (ince 14–17 cm bilek) alternatiftir; yalnızca seçilen tek bedeni kesin. Sayfa 5 kalıpları M bedendir.</text>')

    p2.append(heading(14, 94, "2. Deri Kalınlıkları ve Kritik İnceltme (Traşlama / Skiving) Ölçüleri"))
    specs = [
        ("Kordon Dış Deri (MB1, MA2):", "1.4 – 1.6 mm bitkisel tabaklanmış vaketa (sıcak baskı/lazer/kakmaya uygun orta sertlik)."),
        ("Kordon Astar Deri (ML1, ML2):", "0.8 – 1.0 mm yumuşak dana veya keçi astarı (bilekte ter ve sürtünmeye dayanıklı)."),
        ("Toplam Kordon Gövdesi:", "Yapıştırılmış ve dikilmiş halde gövde 2.3 – 2.6 mm; bileğe rahat oturmalı."),
        ("KRİTİK — Kulak Katlama (0–22 mm):", "Dış deriyi kulak dönüş bölgesinde mutlaka 0.6 – 0.7 mm'ye inceltin!"),
        ("", "A10 titanyum kasa kulak boşluğu maks. Ø2.5 mm sarım çapına izin verir (0.10 mm boşluk)!"),
        ("Toka Katlama Ucu (MA2 alt 25 mm):", "0.7 – 0.8 mm'ye inceltin ki toka pimi etrafında düzgün katlansın."),
        ("Köprüler (K × 2):", "Gövde 0.9 – 1.1 mm; birleşme uçları 0.45 mm şevli inceltilip üst üste yapıştırılır."),
        ("Kam Davulu Kapak (03_Vaketa):", "1.0 – 1.2 mm vaketa (kalıplama sonrası bitmiş duvar kalınlığı 1.0 mm)."),
    ]
    yy = 102
    for k, v in specs:
        if k:
            cls = "red" if "KRİTİK" in k else "b"
            p2.append(f'<text x="14" y="{yy}" class="{cls}" font-size="2.85">{escape(k)}</text>')
            p2.append(f'<text x="76" y="{yy}" class="t" font-size="2.8">{escape(v)}</text>')
        else:
            p2.append(f'<text x="76" y="{yy}" class="red" font-size="2.8">{escape(v)}</text>')
        yy += 6.2

    # Skiving diagram
    p2.append(heading(14, 158, "3. Kulak Katlama & İnceltme Kesit Şeması (A10 Kasa Uyumu)"))
    p2.append('<rect x="14" y="164" width="182" height="42" fill="#ffffff" stroke="#d1c2ad" stroke-width="0.3"/>')
    bx, by = 24, 185
    p2.append(f'<circle cx="{bx+6}" cy="{by}" r="3.2" fill="#d1e5fa" stroke="#245c9e" stroke-width="0.4"/>')
    p2.append(f'<text x="{bx+6}" y="{by+0.9}" text-anchor="middle" class="blu" font-weight="bold" font-size="2.2">Ø1.8</text>')
    p2.append(f'<circle cx="{bx+6}" cy="{by}" r="6.0" fill="none" stroke="#945424" stroke-width="0.6"/>')
    p2.append(f'<rect x="{bx+6}" y="{by-6.0}" width="92" height="3.8" fill="#dbb88f" stroke="#945424" stroke-width="0.35"/>')
    p2.append(f'<rect x="{bx+6}" y="{by+2.2}" width="20" height="2.2" fill="#e5c7a3" stroke="#945424" stroke-width="0.35"/>')
    p2.append(f'<rect x="{bx+26}" y="{by-2.2}" width="72" height="2.8" fill="#f0e0c7" stroke="#6b5c4f" stroke-width="0.3"/>')
    p2.append(f'<text x="{bx+14}" y="{by-8.5}" class="acc" font-size="2.7">Dış vaketa (1.5 mm)  ←  katlama ucu 0.65 mm inceltilmiş</text>')
    p2.append(f'<text x="{bx+28}" y="{by+6.8}" class="m" font-size="2.65">Astar (0.9 mm) — katlama ucunun hemen bitiminden başlar</text>')
    p2.append(f'<text x="{bx-4}" y="{by+13.2}" class="red" font-size="2.7">Maks. sarım çapı Ø2.5 mm (A10 kasa boşluğu!)</text>')
    p2.append(f'<text x="{bx+105}" y="{by-5}" class="b" font-size="2.8">Toplam gövde:</text>')
    p2.append(f'<text x="{bx+105}" y="{by+0.5}" class="acc" font-size="3.2">2.3 – 2.6 mm</text>')
    p2.append(f'<text x="{bx+105}" y="{by+6}" class="t" font-size="2.65">Dikiş: 3.0 mm adım</text>')
    p2.append(f'<text x="{bx+105}" y="{by+11}" class="t" font-size="2.65">Kenar payı: 2.5 mm</text>')

    p2.append(heading(14, 217, "4. Metal Donanım & Sarf Malzeme Ölçüleri"))
    hw = [
        ("Kulak (Lug) Genişliği:", "Tam 22.0 mm (A10 kasa kulak içi açıklığı 22.0 mm). Kenar perdahı sonrası 22.0 mm'yi geçmemeli."),
        ("Yaylı Pim (Spring Bar):", "22 mm hızlı sökme (quick-release) yaylı pim, gövde Ø1.8 mm, pim ucu Ø0.8 mm."),
        ("Saat Tokası (Buckle):", "18.0 mm iç açıklıklı klasik/geniş dil tokası (bronz-altın veya mat siyah). Gerçek toka ile prova edin."),
        ("Dikiş İpliği & Adımı:", "0.55 – 0.65 mm mumlu keten/polyester iplik (koyu kahve veya sıcak bronz), 3.0 mm çatal adım."),
        ("Kenar & Yüzey Bitişi:", "400→800 zımpara + Tokonole/balmumu perdah. Yüzeye ince balmumu/neatsfoot yağı."),
    ]
    yy = 225
    for k, v in hw:
        p2.append(f'<text x="14" y="{yy}" class="b" font-size="2.85">{escape(k)}</text>')
        p2.append(f'<text x="58" y="{yy}" class="t" font-size="2.8">{escape(v)}</text>')
        yy += 7.0
    pages.append(page_wrap(2, TOTAL, "Kesim Listesi & Teknik Ölçüler", "\n".join(p2)))

    # ------------------------------------------------------------------ PAGE 3
    p3 = [heading(14, 24, "Saat Kordonu — 8 Adımlı Atölye Üretim Talimatı")]
    steps = [
        ("ADIM 1 — Kalıp Yazdırma ve Ölçek Doğrulama",
         "Sayfa 5'i A4 kağıda %100 (Gerçek Boyut / Sayfaya Sığdır KAPALI) yazdırın. Sayfa üstündeki 100.0 mm "
         "kalibrasyon cetvelini çelik cetvelle ölçün. Lazer kesim/işleme yapacaksanız doğrudan "
         "KUT1_strap_MA2_short.dxf ve KUT1_strap_MB1_long.dxf dosyalarını kullanın."),
        ("ADIM 2 — Deri Kesimi (Önce Kutu Kapağını Ayırın!)",
         "Deri plakasının en temiz, izsiz yerinden ÖNCE 170 × 170 mm Kam Davulu kapak karesini ayırın. Ardından "
         "kordon parçalarını (MB1 uzun dış, MA2 kısa dış, ML1/ML2 astar, K × 2 köprü) lif yönü kordon boyunca "
         "(uzunlamasına) gelecek şekilde kesin; böylece kordon zamanla esnemez."),
        ("ADIM 3 — Motif İşleme (Klişe / Sıcak Baskı / Lazer / El Kakma)",
         "Motifleri yapıştırma ve dikimden ÖNCE dış vaketa parçalarına (MA2 ve MB1) işleyin. Kritik yön kontrolü:\n"
         "• Saat kasasına bağlandığında HER İKİ HİLALİN İÇ KAVİSİ ORTAYA (saat kasasına) bakmalıdır:  (  O  )\n"
         "• Göktürk yazıları sağdan sola okunur; klişe yapıyorsanız tek sefer tersleme yapıldığını Sayfa 5 ile doğrulayın.\n"
         "• MB1 üzerinde hilal ile Göktürk yazıları arasında 2.17 mm temiz boşluk vardır, üst üste binmez."),
        ("ADIM 4 — İnceltme (Traşlama / Skiving)",
         "• MA2 ve MB1 kulak ucu (üst 22 mm katlama payı): 0.6 – 0.7 mm'ye kadar eşit inceltin (A10 kasa Ø2.5 mm sınırı!).\n"
         "• MA2 toka ucu (alt 25 mm katlama payı): 0.7 – 0.8 mm'ye inceltin.\n"
         "• Köprüler (K × 2): gövde 1.0 mm, uç 8 mm'lik birleşme yerleri 0.45 mm şevli inceltin."),
        ("ADIM 5 — Kulak Katlama ve Astarlama",
         "Kulak ucuna Ø1.8 mm geçici pim yerleştirip katlama payını (18–20 mm) arkaya kıvırıp yapıştırın. Hızlı sökme "
         "(quick-release) pimi kullanacaksanız, alt katlama yüzeyinde merkezden ~3 mm yana 4 × 1.8 mm oluk açın. "
         "Astarları (ML1, ML2) dış deriye hafif kavisli pozisyonda (bilek eğimini taklit ederek) kontak yapıştırıcıyla yapıştırın."),
        ("ADIM 6 — Dikiş (Saraç Dikişi / Saddle Stitch)",
         "Kenardan 2.5 mm içeriden dikiş çizgisini çekin. 3.0 mm aralıklı çatal zımba ile delikleri açın "
         "(MB1: ~69 delik, MA2: ~38 delik). Çift iğne saraç dikişi ile dikin; kulak ve toka birleşimlerinde "
         "2–3 adım geri dikiş (pekiştirme) yapın, ip uçlarını arka yüzde yakıp bastırın."),
        ("ADIM 7 — Toka Yarığı, Ayar Delikleri ve Köprüler",
         "• MA2 toka dil yarığı (3.5 × 10 mm): 18 mm tokanızı gerçek olarak takıp işaretledikten sonra delin.\n"
         "• MB1 ayar delikleri: 7 adet Ø2.2 mm delik, 6.0 mm aralıkla (ilk delik kulak katından 68 mm aşağıda).\n"
         "• Köprüler (57 × 6 mm): K1 toka katının içine sabit olarak dikilir; K2 hareketli bırakılır."),
        ("ADIM 8 — Kenar Perdahı, Boya ve Son Kontrol",
         "Kenarları 400→600→800 kum zımpara ile düzeltip kenar bıçağı (#0/#1) ile hafif pah kırın. Tokonole veya "
         "balmumu ile şimşirle parlatın. Son kontrolde kulak ucunun tam 22.0 mm olduğunu ve pim sarımının "
         "Ø2.5 mm'yi geçmediğini kumpasla doğrulayın."),
    ]
    yy = 31
    for title, body in steps:
        wl = wrap_lines(body, 96)
        bh = 7.2 + len(wl) * 4.2 + 2.2
        p3.append(f'<rect x="14" y="{yy}" width="182" height="{bh}" fill="#ffffff" stroke="#d1c2ad" stroke-width="0.25"/>')
        p3.append(f'<rect x="14" y="{yy}" width="3.0" height="{bh}" fill="#945424"/>')
        p3.append(f'<text x="19.5" y="{yy+5.0}" class="acc" font-size="3.0">{escape(title)}</text>')
        ty = yy + 9.6
        for ln in wl:
            p3.append(f'<text x="19.5" y="{ty}" class="t" font-size="2.75">{escape(ln)}</text>')
            ty += 4.2
        yy += bh + 2.5
    pages.append(page_wrap(3, TOTAL, "Saat Kordonu Üretim Adımları", "\n".join(p3)))

    # ------------------------------------------------------------------ PAGE 4
    p4 = [
        heading(14, 24, "Kam Davulu R2 Kutu Kapağı — Deri Kaplama Rehberi"),
        '<rect x="14" y="31" width="82" height="82" fill="#ffffff" stroke="#d1c2ad" stroke-width="0.35"/>',
        f'<image x="16" y="33" width="78" height="78" preserveAspectRatio="xMidYMid meet" href="{motif_uri}"/>',
        '<text x="16" y="117.5" class="acc" font-size="2.75">Ø126 mm kapak üst motifi (1:1 kalıp Sayfa 6\'dadır)</text>',
        '<rect x="100" y="31" width="96" height="82" fill="#f4efe6" stroke="#b88a3d" stroke-width="0.4"/>',
        '<text x="104" y="38.5" class="acc" font-size="3.1">KAPAK TEKNİK ÖLÇÜLERİ (model.py / R2)</text>',
    ]
    lid_specs = [
        ("Ham Kesim Deri:", "170 × 170 mm temiz vaketa (kare)"),
        ("Deri Kalınlığı:", "1.0 – 1.2 mm (bitmiş duvar 1.0 mm)"),
        ("Ahşap Çekirdek (02_Kayin):", "Dış çap Ø124.0 mm, yükseklik 13.5 mm"),
        ("Ahşap Üst Pahı:", "R2.5 mm yuvarlatılmış üst kenar"),
        ("Bitmiş Kapak Dış Çapı:", "Ø126.0 mm (124 + 2 × 1.0 mm)"),
        ("Bitmiş Etek Yüksekliği:", "14.5 mm (z = 28.0 → 42.5 mm)"),
        ("Bitmiş Üst Kenar Pahı:", "R3.5 mm yumuşak davul kenarı"),
        ("Alt Ceviz Gövde Uyumu:", "İç geçme Ø119.0 mm (01_Ceviz)"),
    ]
    yy = 46.5
    for k, v in lid_specs:
        p4.append(f'<text x="104" y="{yy}" class="b" font-size="2.75">{escape(k)}</text>')
        p4.append(f'<text x="147" y="{yy}" class="t" font-size="2.75">{escape(v)}</text>')
        yy += 7.8

    p4.append(heading(14, 127, "Kapak Kesit Şeması (02_Kayin Ahşap + 03_Vaketa Deri)"))
    p4.append('<rect x="14" y="133" width="182" height="39" fill="#ffffff" stroke="#d1c2ad" stroke-width="0.3"/>')
    cx, cy = 76, 165
    p4.append(f'<rect x="{cx-50.4}" y="{cy-19}" width="100.8" height="19" rx="3" fill="#d1a370" stroke="#945424" stroke-width="0.5"/>')
    p4.append(f'<rect x="{cx-48.0}" y="{cy-16.5}" width="96.0" height="16.5" rx="2" fill="#f0e3cc" stroke="#6b5c4f" stroke-width="0.35"/>')
    p4.append(f'<rect x="{cx-43.0}" y="{cy-12.5}" width="86.0" height="12.5" fill="#ffffff" stroke="#6b5c4f" stroke-width="0.25"/>')
    p4.append(f'<text x="{cx}" y="{cy-5.5}" text-anchor="middle" class="m" font-size="2.7">02_Kayin (Ø124.0 mm ahşap çekirdek)</text>')
    p4.append(f'<text x="{cx}" y="{cy-21.5}" text-anchor="middle" class="acc" font-size="2.9">Ø126.0 mm (03_Vaketa, 1.0 mm duvar)</text>')
    p4.append(f'<text x="133" y="{cy-14}" class="b" font-size="2.8">Etek boyu: 14.5 mm</text>')
    p4.append(f'<text x="133" y="{cy-8.5}" class="t" font-size="2.75">Üst pah: R3.5 mm</text>')
    p4.append(f'<text x="133" y="{cy-3.0}" class="t" font-size="2.75">Alt etek: z=28 mm hizasında</text>')
    p4.append(f'<text x="133" y="{cy+2.0}" class="t" font-size="2.75">sıfır kesim + perdah</text>')

    p4.append(heading(14, 182, "Kam Davulu Kapak — Adım Adım Kaplama Talimatı"))
    lid_steps = [
        ("1. Deri Hazırlığı & İnceltme:",
         "170 × 170 mm vaketanın et kalınlığını 1.0 – 1.2 mm'ye getirin. Kenardan 30 mm dış çemberi (etek dönüş bölgesi) 0.9 mm'ye hafif inceltmek kırışmayı önler."),
        ("2. Islak Kalıplama (Wet Molding):",
         "Vaketayı ılık suda 30–60 saniye ıslatıp nemi dengeleninceye kadar bekletin. Ø124 mm kayın ahşap kapağı (streç filmle sarılı) tam ortaya koyup deriyi merkezden dışa doğru kemik perdah ile gererek eteğe yatırın."),
        ("3. Kurutma & Şekil Sabitleme:",
         "Etek çevresini lastik bant veya ahşap kalıp halkası ile sarıp oda sıcaklığında 12–24 saat tam kurutun (kalorifer/fön kullanmayın, deri çatlar ve çeker)."),
        ("4. Motif İşleme (Ø126 mm Merkezleme):",
         "Sayfa 6'daki 1:1 Ø126 mm motif kalıbını üst yüzeye tam merkezleyip sıcak klişe, lazer veya nemli el kakma ile işleyin. Düz haldeyken işleyip kalıplarken merkez artısıyla hizalamak da mümkündür."),
        ("5. Yapıştırma, Sıfır Kesim ve Kenar Bitişi:",
         "Kalıplı deriyi kayın ahşap kapağa PVA ağaç tutkalı veya kontak yapıştırıcı ile yapıştırın. Alt etek fazlalığını ahşap alt kenarı (14.5 mm) hizasında sıfır kesin, zımparalayıp balmumu ile parlatın."),
    ]
    yy = 189
    for k, v in lid_steps:
        p4.append(f'<text x="14" y="{yy}" class="acc" font-size="2.9">{escape(k)}</text>')
        yy += 4.5
        for wl in wrap_lines(v, 100):
            p4.append(f'<text x="18" y="{yy}" class="t" font-size="2.75">{escape(wl)}</text>')
            yy += 4.2
        yy += 2.3
    pages.append(page_wrap(4, TOTAL, "Kam Davulu R2 Deri Kapak (03_Vaketa)", "\n".join(p4)))

    # ------------------------------------------------------------------ PAGE 5 (1:1 STRAP PATTERNS)
    p5 = [
        ruler_100mm(14, 18),
        '<text x="14" y="32.5" class="b" font-size="2.75">SAAT KORDONU 1:1 KESİM &amp; İŞLEME KALIPLARI (M BEDEN) — Kırmızı çizgi: KESİM  |  Kahverengi dolgu: İŞLEME (KESMEYİN!)</text>',
        # MA2 exact 1:1 (26 x 107 mm viewBox at x=16, y=40)
        f'<g transform="translate(16,40)">{ma2_inner}</g>',
        '<text x="17" y="38.5" class="red" font-size="2.3">▲ SAAT KULAĞI (22 mm)</text>',
        '<line x1="14" y1="62" x2="44" y2="62" stroke="#245c9e" stroke-width="0.25" stroke-dasharray="1.5,1.5"/>',
        '<text x="45" y="61.5" class="blu" font-size="2.2">← Kulak katı</text>',
        '<text x="45" y="64.5" class="blu" font-size="2.1">(20 mm, 0.65 mm)</text>',
        '<text x="17" y="151" class="acc" font-size="3.0">MA2 — Kısa Dış</text>',
        '<text x="17" y="155.3" class="t" font-size="2.7">22.0 × 103.0 mm (Vaketa 1.5 mm)</text>',

        # MB1 exact 1:1 (26 x 138 mm viewBox at x=84, y=40)
        f'<g transform="translate(84,40)">{mb1_inner}</g>',
        '<text x="85" y="38.5" class="red" font-size="2.3">▲ SAAT KULAĞI (22 mm)</text>',
        '<line x1="82" y1="62" x2="112" y2="62" stroke="#245c9e" stroke-width="0.25" stroke-dasharray="1.5,1.5"/>',
        '<text x="113" y="61.5" class="blu" font-size="2.2">← Kulak katı</text>',
        '<text x="113" y="64.5" class="blu" font-size="2.1">(20 mm, 0.65 mm)</text>',
        '<text x="85" y="182" class="acc" font-size="3.0">MB1 — Uzun Dış</text>',
        '<text x="85" y="186.3" class="t" font-size="2.7">22.0 × 134.0 mm • 7 delik (Ø2.2)</text>',

        # ML2 short lining exact 1:1 (22 x 65 mm at x=18, y=170)
        '<polygon points="18,170 40,170 40,182 38,202 38,235 20,235 20,202 18,182" fill="#f5ebdc" stroke="#b8291f" stroke-width="0.25"/>',
        '<text x="29" y="198" text-anchor="middle" class="acc" font-size="3.0">ML2</text>',
        '<text x="29" y="202.5" text-anchor="middle" class="t" font-size="2.4">Kısa Astar</text>',
        '<text x="29" y="206.5" text-anchor="middle" class="m" font-size="2.3">22×65 mm</text>',

        # ML1 long lining exact 1:1 (22 x 116 mm at x=162, y=72)
        '<polygon points="162,72 184,72 184,84 182,104 182,178 173,188 164,178 164,104 162,84" fill="#f5ebdc" stroke="#b8291f" stroke-width="0.25"/>',
        '<text x="173" y="122" text-anchor="middle" class="acc" font-size="3.0">ML1</text>',
        '<text x="173" y="126.5" text-anchor="middle" class="t" font-size="2.4">Uzun Astar</text>',
        '<text x="173" y="130.5" text-anchor="middle" class="m" font-size="2.3">22×116 mm</text>',
        '<text x="173" y="134.5" text-anchor="middle" class="m" font-size="2.2">(0.9 mm)</text>',

        # Keepers K1, K2 exact 1:1 (57.0 x 6.0 mm)
        '<rect x="18" y="248" width="57" height="6" fill="#edd6b8" stroke="#b8291f" stroke-width="0.25"/>',
        '<line x1="26" y1="248" x2="26" y2="254" stroke="#245c9e" stroke-width="0.2" stroke-dasharray="1,1"/>',
        '<line x1="67" y1="248" x2="67" y2="254" stroke="#245c9e" stroke-width="0.2" stroke-dasharray="1,1"/>',
        '<text x="78" y="252.2" class="t" font-size="2.7">K1 — Sabit Kordon Köprüsü (57.0 × 6.0 mm, uç 8 mm şevli inceltme)</text>',

        '<rect x="18" y="260" width="57" height="6" fill="#edd6b8" stroke="#b8291f" stroke-width="0.25"/>',
        '<line x1="26" y1="260" x2="26" y2="266" stroke="#245c9e" stroke-width="0.2" stroke-dasharray="1,1"/>',
        '<line x1="67" y1="260" x2="67" y2="266" stroke="#245c9e" stroke-width="0.2" stroke-dasharray="1,1"/>',
        '<text x="78" y="264.2" class="t" font-size="2.7">K2 — Hareketli Kordon Köprüsü (57.0 × 6.0 mm, uç 8 mm şevli inceltme)</text>',

        '<text x="18" y="276.5" class="acc" font-size="2.65">Not: Kordonlar saat kasasına bağlandığında MA2 ve MB1 üzerindeki iki hilalin içi birbirine (saat kasasına) bakar: ( O )</text>',
    ]
    pages.append(page_wrap(5, TOTAL, "1:1 Gerçek Ölçek — Saat Kordonu (M)", "\n".join(p5)))

    # ------------------------------------------------------------------ PAGE 6 (1:1 KAM DAVULU LID)
    cx, cy = 105.0, 128.0
    p6 = [
        ruler_100mm(14, 18),
        '<text x="14" y="32.5" class="b" font-size="2.75">KAM DAVULU R2 DERİ KAPAK 1:1 KALIBI — Kesikli kare: 170×170 mm ham vaketa  |  Kalın çember: Ø126.0 mm bitmiş kapak</text>',
        f'<rect x="{cx-85}" y="{cy-85}" width="170" height="170" fill="none" stroke="#b8291f" stroke-width="0.35" stroke-dasharray="3,2"/>',
        f'<text x="{cx-83}" y="{cy-80.5}" class="red" font-size="2.6">170.0 × 170.0 mm HAM KESİM SINIRI (ıslak kalıplama ve 14.5 mm etek payı dahil)</text>',
        f'<image x="{cx-63}" y="{cy-63}" width="126" height="126" preserveAspectRatio="xMidYMid meet" href="{motif_uri}"/>',
        f'<circle cx="{cx}" cy="{cy}" r="63.0" fill="none" stroke="#945424" stroke-width="0.5"/>',
        f'<circle cx="{cx}" cy="{cy}" r="62.0" fill="none" stroke="#245c9e" stroke-width="0.25" stroke-dasharray="2.5,1.5"/>',
        f'<line x1="{cx-7}" y1="{cy}" x2="{cx+7}" y2="{cy}" stroke="#b8291f" stroke-width="0.25"/>',
        f'<line x1="{cx}" y1="{cy-7}" x2="{cx}" y2="{cy+7}" stroke="#b8291f" stroke-width="0.25"/>',
        '<rect x="14" y="220" width="182" height="56" fill="#f4efe6" stroke="#b88a3d" stroke-width="0.4"/>',
        '<text x="18" y="227.5" class="acc" font-size="3.1">1:1 KALIP ÇİZGİ AÇIKLAMALARI</text>',
    ]
    leg = [
        "• Kırmızı kesikli kare (170.0 × 170.0 mm): Ham vaketa kesim ölçüsü (Ø124 mm ahşap kapağa ıslak kalıplama ve 14.5 mm etek payı dahil).",
        "• Kahverengi kalın çember (Ø126.0 mm): Bitmiş deri kapağın dış çapı (1.0 mm deri et kalınlığı).",
        "• Mavi kesikli çember (Ø124.0 mm): İçteki kayın ahşap çekirdeğin (02_Kayin) dış çapı.",
        "• Merkez artısı (+): Islak kalıplama ve motif işleme sırasında ahşap kapak merkezi ile birebir hizalama noktası.",
        "• Motif baskısı: Klişe/lazer veya el kakma işleminde üstteki Ø126.0 mm daire içindeki deseni birebir uygulayın.",
        "• Tam 3B kutu parçaları ve CNC dosyaları: hw/watch1/kam/R2/ (01_Ceviz, 02_Kayin, 03_Vaketa, Kam_Davulu_TR.pdf).",
    ]
    yy = 234
    for ln in leg:
        p6.append(f'<text x="18" y="{yy}" class="t" font-size="2.65">{escape(ln)}</text>')
        yy += 6.6
    pages.append(page_wrap(6, TOTAL, "1:1 Gerçek Ölçek — Kam Davulu Kapak (Ø126 mm)", "\n".join(p6)))

    with tempfile.TemporaryDirectory() as td:
        td_p = Path(td)
        page_pdfs = []
        for idx, svg_str in enumerate(pages, 1):
            pdf_p = td_p / f"p{idx}.pdf"
            cairosvg.svg2pdf(bytestring=svg_str.encode("utf-8"), write_to=str(pdf_p))
            page_pdfs.append(str(pdf_p))
        OUT_PDF.parent.mkdir(parents=True, exist_ok=True)
        subprocess.run(["pdfunite", *page_pdfs, str(OUT_PDF)], check=True)
    print(f"Wrote {OUT_PDF} ({OUT_PDF.stat().st_size // 1024} KB, {TOTAL} pages)")


if __name__ == "__main__":
    build()
