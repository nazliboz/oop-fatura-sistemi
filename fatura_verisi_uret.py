"""Otomobil fatura projesi için tekrar üretilebilir sentetik girdi (Python 3.8+).

Çalıştırma: python3 fatura_verisi_uret.py
    Fatura sayısı sorulur. Birden fazla sayı girilebilir (örn. 1000 10000 100000);
    her sayı için ayrı bir dosya üretilir: faturalar_1000.csv, faturalar_10000.csv ...
Komut satırından: python3 fatura_verisi_uret.py --adet 1000 10000 100000
Tek dosya, istenen adla: python3 fatura_verisi_uret.py --adet 10 --cikti ornek.csv
CSV: UTF-8, virgül ayırıcı, nokta ondalık ayırıcı. Fiyatlar vergisiz TL.
ekIskontoOrani kesirdir (0.02 = %2). Kurumsal indirim ve vade farkı
hesaplama aşamasında uygulanır. Boş alan ilgili kalemde kullanılmaz.
Aynı Python sürümü ve tohum ile aynı kayıtlar elde edilir.
"""
import argparse
import csv
import os
import random
import tempfile
from dataclasses import dataclass
from pathlib import Path
from typing import List, Optional


@dataclass(frozen=True)
class Model:
    ad: str
    sistem: str
    cc: Optional[int]
    kw: Optional[int]
    co2: Optional[int]
    menzil: Optional[int]
    baz_fiyat: int
    agirlik: int            # bireysel müşteri seçim ağırlığı
    kurumsal_agirlik: int   # kurumsal filo seçim ağırlığı


# Her satır kurgusal bir donanım/motor versiyonudur. Vergisiz katalog fiyatları ve
# seçim ağırlıkları deney amaçlıdır. Aynı versiyonda teknik değerler sabittir.
# Kurumsal filolar orta segment benzinli ve elektrikli modellere yönelir;
# premium modellerin kurumsal ağırlığı düşüktür.
MODELLER = (
    Model("1.0 Turbo Hatchback", "ICE", 999, None, None, None, 650000, 15, 20),
    Model("1.2 Turbo Crossover", "ICE", 1199, None, None, None, 965000, 12, 24),
    Model("1.4 Turbo SUV", "ICE", 1395, None, None, None, 1080000, 3, 6),
    Model("1.6 Ekonomik Sedan", "ICE", 1598, None, None, None, 820000, 3, 20),
    Model("1.5 Sedan", "ICE", 1498, None, None, None, 950000, 14, 36),
    Model("1.6 SUV", "ICE", 1598, None, None, None, 1435000, 7, 12),
    Model("1.6 Turbo Premium SUV", "ICE", 1598, None, None, None, 1620000, 2, 1),
    Model("2.0 Benzinli Sedan", "ICE", 1984, None, None, None, 1550000, 3, 4),
    Model("2.0 Dizel SUV", "ICE", 1995, None, None, None, 1860000, 4, 6),
    Model("3.0 Premium Sedan", "ICE", 2998, None, None, None, 3250000, 1, 1),
    Model("1.5 Hibrit Hatchback", "HEV", 1490, 59, None, None, 1000000, 8, 16),
    Model("1.8 Hafif Hibrit Sedan", "HEV", 1798, 45, None, None, 1150000, 2, 4),
    Model("1.8 Hibrit Sedan", "HEV", 1798, 72, None, None, 1255000, 7, 16),
    Model("2.5 Hibrit SUV", "HEV", 2487, 134, None, None, 1930000, 3, 1),
    Model("2.5 Hibrit Sedan", "HEV", 2487, 131, None, None, 1580000, 2, 2),
    Model("1.5 Plug-in Sedan", "PHEV", 1498, 120, 19, 92, 1400000, 4, 6),
    Model("1.8 Plug-in Crossover", "PHEV", 1798, 110, 23, 76, 1290000, 3, 4),
    Model("2.0 Plug-in SUV", "PHEV", 1998, 100, 38, 55, 1925000, 2, 1),
    Model("1.5 Kısa Menzilli Plug-in", "PHEV", 1498, 90, 20, 60, 1300000, 2, 2),
    Model("Elektrikli Şehir Aracı", "BEV", None, 45, None, None, 350000, 2, 6),
    Model("Elektrikli Kompakt", "BEV", None, 100, None, None, 985000, 9, 28),
    Model("Elektrikli Aile SUV", "BEV", None, 160, None, None, 1625000, 7, 16),
    Model("Elektrikli Performans Hatchback", "BEV", None, 200, None, None, 1450000, 3, 2),
    Model("Elektrikli Spor Sedan", "BEV", None, 230, None, None, 2035000, 4, 1),
)
AGIRLIKLAR = tuple(m.agirlik for m in MODELLER)
KURUMSAL_AGIRLIKLAR = tuple(m.kurumsal_agirlik for m in MODELLER)
# Proje senaryosunda araçla birlikte faturalanan isteğe bağlı kalemler.
# (açıklama, vergisiz birim fiyat, miktar). Kış lastiği adet bazında satılır.
EKSTRALAR = (
    ("Metalik boya", 18500, 1),
    ("Kış paspası seti", 3000, 1),
    ("Bagaj havuzu", 2500, 1),
    ("Boya koruma uygulaması", 12000, 1),
    ("Kış lastiği", 6500, 4),
)
SARJ_KABLOSU = ("Taşınabilir şarj kablosu", 11500, 1)


@dataclass
class FaturaKalemi:
    kalemId: int
    miktar: int
    vergisizBirimFiyat: int


@dataclass
class AracKalemi(FaturaKalemi):
    model: Model


@dataclass
class EkHizmetKalemi(FaturaKalemi):
    bagliAracKalemId: int
    aciklama: str


@dataclass
class Fatura:
    faturaId: int
    musteriTuru: str
    odemeTuru: str
    ekIskontoOrani: str  # CSV'de tam ondalık gösterim
    kalemler: List[FaturaKalemi]


def faturalar(adet, tohum):
    rng = random.Random(tohum)
    kalem_id = 0
    for fatura_id in range(1, adet + 1):
        kurumsal = rng.random() < 0.22
        musteri = "KURUMSAL" if kurumsal else "BIREYSEL"
        odeme = "TAKSITLI" if rng.random() < 0.40 else "PESIN"
        iskonto = rng.choices(("0.00", "0.01", "0.02", "0.03"),
                              weights=(60, 20, 15, 5))[0]
        arac_adedi = rng.choices((1, 2, 3, 5), weights=(70, 18, 9, 3))[0] if kurumsal else 1
        # Bir filo alımında aynı model ve birim fiyat kullanılır.
        model = rng.choices(MODELLER,
                            weights=KURUMSAL_AGIRLIKLAR if kurumsal else AGIRLIKLAR)[0]
        kalemler = []
        for _ in range(arac_adedi):
            kalem_id += 1
            arac_id = kalem_id
            kalemler.append(AracKalemi(arac_id, 1, model.baz_fiyat, model))
            secenekler = EKSTRALAR
            if model.sistem in ("BEV", "PHEV"):
                secenekler += (SARJ_KABLOSU,)
            ekstra_adedi = rng.choices((0, 1, 2, 3), weights=(40, 38, 17, 5))[0]
            for ad, birim_fiyat, miktar in rng.sample(secenekler, ekstra_adedi):
                kalem_id += 1
                kalemler.append(EkHizmetKalemi(kalem_id, miktar, birim_fiyat, arac_id, ad))
        yield Fatura(fatura_id, musteri, odeme, iskonto, kalemler)


BASLIK = ("faturaId", "musteriTuru", "odemeTuru", "ekIskontoOrani", "kalemId",
          "kalemTuru", "miktar", "vergisizBirimFiyat", "bagliAracKalemId",
          "motorSistemi", "motorSilindirHacmiCc", "elektrikMotorGucuKw",
          "co2EmisyonuGKm", "elektrikliMenzilKm", "modelAciklamasi", "aciklama")


def satirlar(fatura):
    ortak = (fatura.faturaId, fatura.musteriTuru, fatura.odemeTuru, fatura.ekIskontoOrani)
    for k in fatura.kalemler:
        if isinstance(k, AracKalemi):
            m = k.model
            yield ortak + (k.kalemId, "ARAC", k.miktar, k.vergisizBirimFiyat, None,
                           m.sistem, m.cc, m.kw, m.co2, m.menzil, m.ad, None)
        else:
            yield ortak + (k.kalemId, "EK_HIZMET", k.miktar, k.vergisizBirimFiyat,
                           k.bagliAracKalemId, None, None, None, None, None, None, k.aciklama)


def sayi_coz(metin):
    """'100000', '100.000', '100_000' veya '100,000' biçimlerini kabul eder."""
    temiz = metin.strip().replace(".", "").replace("_", "").replace(",", "")
    if not temiz.isdigit() or int(temiz) < 1:
        raise ValueError(f"geçersiz fatura sayısı: {metin!r}")
    return int(temiz)


def adetleri_sor():
    """Fatura sayısını kullanıcıdan ister; geçersiz girişte yeniden sorar."""
    while True:
        try:
            cevap = input(
                "Kaç fatura üretilsin? (birden fazla için boşlukla ayırın, "
                "örn. 1000 10000 100000): "
            )
        except EOFError:
            raise SystemExit("Fatura sayısı girilmedi.")
        try:
            adetler = [sayi_coz(parca) for parca in cevap.split()]
        except ValueError as hata:
            print(f"Hata: {hata}. Lütfen pozitif tam sayı girin.")
            continue
        if adetler:
            return adetler
        print("Lütfen en az bir sayı girin.")


def dosya_uret(adet, tohum, cikti):
    toplam = 0
    with tempfile.NamedTemporaryFile(dir=cikti.parent, delete=False) as gecici:
        yol = Path(gecici.name)
    try:
        with yol.open("w", encoding="utf-8", newline="") as dosya:
            yaz = csv.writer(dosya, lineterminator="\n")
            yaz.writerow(BASLIK)
            for fatura in faturalar(adet, tohum):
                yaz.writerows(satirlar(fatura))
                toplam += len(fatura.kalemler)
        # Geçici dosya yalnızca sahibine açık (0600) oluşur; herkes okuyabilsin.
        yol.chmod(0o644)
        os.replace(yol, cikti)
    finally:
        yol.unlink(missing_ok=True)
    print(f"{adet:,} fatura, {toplam:,} kalem yazıldı: {cikti}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--adet", nargs="+", type=str, default=None,
        help="Üretilecek fatura sayısı; birden fazla verilebilir. "
             "Verilmezse program sorar."
    )
    parser.add_argument("--tohum", type=int, default=42)
    parser.add_argument(
        "--cikti", type=Path, default=None,
        help="Tek bir sayı için çıktı dosyası. Verilmezse faturalar_<sayı>.csv"
    )
    args = parser.parse_args()

    if args.adet is None:
        adetler = adetleri_sor()
    else:
        try:
            adetler = [sayi_coz(a) for a in args.adet]
        except ValueError as hata:
            parser.error(str(hata))

    if args.cikti is not None and len(adetler) > 1:
        parser.error("--cikti yalnızca tek bir fatura sayısıyla kullanılabilir")

    for adet in adetler:
        cikti = args.cikti if args.cikti is not None else Path(f"faturalar_{adet}.csv")
        if not cikti.parent.is_dir():
            parser.error(f"çıktı klasörü yok: {cikti.parent}")
        dosya_uret(adet, args.tohum, cikti)


if __name__ == "__main__":
    main()
