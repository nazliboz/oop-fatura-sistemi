"""Otomobil faturalarını CSV'den hesaplar.

Önce veri üretin:
    python fatura_verisi_uret.py --adet 100 --cikti faturalar.csv

Ardından hesaplayın:
    python fatura_hesaplayici.py --girdi faturalar.csv
    python fatura_hesaplayici.py --girdi faturalar.csv --detay
    python fatura_hesaplayici.py --girdi faturalar.csv --tekrar 3

Program aynı veriyle --tekrar kez (varsayılan 3) çalışır. Her çalıştırmada okuma
ve hesaplama süreleri ayrı ölçülür; sonunda ortalama, en kısa ve en uzun süre
yazılır ve tüm çalıştırmaların sonuçlarının aynı olduğu kontrol edilir.
"""
import argparse
import csv
import time
from abc import ABC, abstractmethod
from dataclasses import dataclass, field
from decimal import Decimal, InvalidOperation
from enum import Enum
from pathlib import Path
from typing import Dict, List, Optional, Tuple


KURUMSAL_ISKONTO_ORANI = Decimal("0.05")
BIREYSEL_ISKONTO_ORANI = Decimal("0.00")
TAKSITLI_VADE_FARKI = Decimal("0.10")
PESIN_VADE_FARKI = Decimal("0.00")
KDV_ORANI = Decimal("0.20")
ASGARI_MAKTU_OTV = Decimal("100000")

BASLIK = (
    "faturaId",
    "musteriTuru",
    "odemeTuru",
    "ekIskontoOrani",
    "kalemId",
    "kalemTuru",
    "miktar",
    "vergisizBirimFiyat",
    "bagliAracKalemId",
    "motorSistemi",
    "motorSilindirHacmiCc",
    "elektrikMotorGucuKw",
    "co2EmisyonuGKm",
    "elektrikliMenzilKm",
    "modelAciklamasi",
    "aciklama",
)


class MusteriTuru(str, Enum):
    BIREYSEL = "BIREYSEL"
    KURUMSAL = "KURUMSAL"


class OdemeTuru(str, Enum):
    PESIN = "PESIN"
    TAKSITLI = "TAKSITLI"


class MotorSistemi(str, Enum):
    ICE = "ICE"
    HEV = "HEV"
    PHEV = "PHEV"
    BEV = "BEV"


@dataclass
class FaturaKalemi(ABC):
    kalemId: int
    miktar: int
    vergisizBirimFiyat: Decimal

    @abstractmethod
    def kalemToplami(self) -> Decimal:
        raise NotImplementedError


@dataclass
class EkHizmetKalemi(FaturaKalemi):
    aciklama: str

    def kalemToplami(self) -> Decimal:
        return Decimal(self.miktar) * self.vergisizBirimFiyat


@dataclass
class OtvSonucu:
    otvMatrahi: Decimal
    otvOrani: Decimal
    nispiOtv: Decimal
    uygulanacakOtv: Decimal


@dataclass
class KdvSonucu:
    kdvMatrahi: Decimal
    kdvOrani: Decimal
    kdv: Decimal
    vergilerDahilToplam: Decimal


@dataclass
class AracKalemi(FaturaKalemi):
    motorSistemi: MotorSistemi
    motorSilindirHacmiCc: Optional[int] = None
    elektrikMotorGucuKw: Optional[Decimal] = None
    co2EmisyonuGKm: Optional[Decimal] = None
    elektrikliMenzilKm: Optional[int] = None
    modelAciklamasi: str = ""
    ekHizmetler: List[EkHizmetKalemi] = field(default_factory=list)
    otvSonucu: Optional[OtvSonucu] = None
    kdvSonucu: Optional[KdvSonucu] = None

    def kalemToplami(self) -> Decimal:
        return Decimal(self.miktar) * self.vergisizBirimFiyat


@dataclass
class Fatura:
    faturaId: int
    musteriTuru: MusteriTuru
    odemeTuru: OdemeTuru
    ekIskontoOrani: Decimal
    kalemler: List[FaturaKalemi] = field(default_factory=list)


class MatrahHesaplayici:
    def brutBedelHesapla(
        self, arac: AracKalemi, ekHizmetler: List[EkHizmetKalemi]
    ) -> Decimal:
        return arac.kalemToplami() + sum(
            (ek.kalemToplami() for ek in ekHizmetler), Decimal("0")
        )

    def iskontoOraniHesapla(
        self, musteriTuru: MusteriTuru, ekIskonto: Decimal
    ) -> Decimal:
        musteriIskontosu = (
            KURUMSAL_ISKONTO_ORANI
            if musteriTuru == MusteriTuru.KURUMSAL
            else BIREYSEL_ISKONTO_ORANI
        )
        return musteriIskontosu + ekIskonto

    def netBedelHesapla(
        self, brutBedel: Decimal, iskontoOrani: Decimal
    ) -> Decimal:
        return brutBedel * (Decimal("1") - iskontoOrani)

    def vadeFarkiHesapla(
        self, netBedel: Decimal, odemeTuru: OdemeTuru
    ) -> Decimal:
        oran = (
            TAKSITLI_VADE_FARKI
            if odemeTuru == OdemeTuru.TAKSITLI
            else PESIN_VADE_FARKI
        )
        return netBedel * oran

    def otvMatrahiHesapla(
        self, netBedel: Decimal, vadeFarki: Decimal
    ) -> Decimal:
        return netBedel + vadeFarki


class OtvTarifesi(ABC):
    @abstractmethod
    def oranBul(self, arac: AracKalemi, matrah: Decimal) -> Decimal:
        raise NotImplementedError


class IcTenYanmaliTarife(OtvTarifesi):
    def oranBul(self, arac: AracKalemi, matrah: Decimal) -> Decimal:
        cc = arac.motorSilindirHacmiCc
        if cc is None:
            raise ValueError("ICE/HEV/PHEV araçta silindir hacmi bulunmalı")
        if cc <= 1400:
            if matrah <= 650000:
                return Decimal("0.70")
            if matrah <= 900000:
                return Decimal("0.75")
            if matrah <= 1100000:
                return Decimal("0.80")
            return Decimal("0.90")
        if cc <= 1600:
            if matrah <= 850000:
                return Decimal("0.75")
            if matrah <= 1100000:
                return Decimal("0.80")
            if matrah <= 1650000:
                return Decimal("0.90")
            return Decimal("1.00")
        if cc <= 2000:
            return Decimal("1.50") if matrah <= 1650000 else Decimal("1.70")
        return Decimal("2.20")


class HibritTarife(OtvTarifesi):
    def oranBul(self, arac: AracKalemi, matrah: Decimal) -> Decimal:
        cc = arac.motorSilindirHacmiCc
        if cc is None:
            raise ValueError("Hibrit araçta silindir hacmi bulunmalı")
        if cc <= 1800:
            return Decimal("0.70") if matrah <= 1250000 else Decimal("0.80")
        return Decimal("1.50") if matrah <= 1650000 else Decimal("1.70")


class SarjEdilebilirHibritTarife(OtvTarifesi):
    def oranBul(self, arac: AracKalemi, matrah: Decimal) -> Decimal:
        cc = arac.motorSilindirHacmiCc
        if cc is None:
            raise ValueError("PHEV araçta silindir hacmi bulunmalı")
        if cc <= 1600:
            return Decimal("0.45") if matrah <= 1350000 else Decimal("0.75")
        return Decimal("0.85")


class ElektrikliTarife(OtvTarifesi):
    def oranBul(self, arac: AracKalemi, matrah: Decimal) -> Decimal:
        kw = arac.elektrikMotorGucuKw
        if kw is None:
            raise ValueError("BEV araçta elektrik motor gücü bulunmalı")
        if kw <= 160:
            return Decimal("0.25") if matrah <= 1650000 else Decimal("0.55")
        return Decimal("0.65") if matrah <= 1650000 else Decimal("0.75")


class TarifeSecici:
    def tarifeSec(self, arac: AracKalemi, matrah: Decimal) -> OtvTarifesi:
        cc = arac.motorSilindirHacmiCc
        kw = arac.elektrikMotorGucuKw

        if arac.motorSistemi == MotorSistemi.BEV:
            return ElektrikliTarife()
        if arac.motorSistemi == MotorSistemi.ICE:
            return IcTenYanmaliTarife()

        if arac.motorSistemi == MotorSistemi.PHEV:
            ozel_phev = (
                arac.co2EmisyonuGKm is not None
                and arac.co2EmisyonuGKm < 25
                and arac.elektrikliMenzilKm is not None
                and arac.elektrikliMenzilKm >= 70
            )
            if ozel_phev and cc is not None:
                if cc <= 1600 or (cc <= 1800 and matrah <= 1350000):
                    return SarjEdilebilirHibritTarife()

        if cc is not None and kw is not None:
            if 1600 < cc <= 1800 and kw > 50:
                return HibritTarife()
            if 2000 < cc <= 2500 and kw > 100:
                return HibritTarife()
        return IcTenYanmaliTarife()


class OtvHesaplayici:
    def otvHesapla(self, matrah: Decimal, oran: Decimal) -> OtvSonucu:
        nispiOtv = matrah * oran
        uygulanacakOtv = max(nispiOtv, ASGARI_MAKTU_OTV)
        return OtvSonucu(matrah, oran, nispiOtv, uygulanacakOtv)


class KdvHesaplayici:
    def kdvHesapla(
        self, otvMatrahi: Decimal, uygulanacakOtv: Decimal
    ) -> KdvSonucu:
        kdvMatrahi = otvMatrahi + uygulanacakOtv
        kdv = kdvMatrahi * KDV_ORANI
        return KdvSonucu(
            kdvMatrahi=kdvMatrahi,
            kdvOrani=KDV_ORANI,
            kdv=kdv,
            vergilerDahilToplam=kdvMatrahi + kdv,
        )


def aracDogrula(arac: AracKalemi) -> None:
    if arac.miktar != 1:
        raise ValueError(
            f"kalemId={arac.kalemId}: Her araç ayrı kalem olmalı (miktar 1)"
        )
    if arac.vergisizBirimFiyat < 0:
        raise ValueError(f"kalemId={arac.kalemId}: Birim fiyat negatif olamaz")

    sistem = arac.motorSistemi
    if sistem in (MotorSistemi.ICE, MotorSistemi.HEV, MotorSistemi.PHEV):
        if arac.motorSilindirHacmiCc is None:
            raise ValueError(f"kalemId={arac.kalemId}: Silindir hacmi zorunlu")
        if arac.motorSilindirHacmiCc <= 0:
            raise ValueError(f"kalemId={arac.kalemId}: Silindir hacmi pozitif olmalı")
    elif arac.motorSilindirHacmiCc is not None:
        raise ValueError(f"kalemId={arac.kalemId}: BEV için silindir hacmi boş olmalı")

    if sistem in (MotorSistemi.HEV, MotorSistemi.PHEV, MotorSistemi.BEV):
        if arac.elektrikMotorGucuKw is None:
            raise ValueError(f"kalemId={arac.kalemId}: Elektrik motor gücü zorunlu")
        if arac.elektrikMotorGucuKw <= 0:
            raise ValueError(f"kalemId={arac.kalemId}: Motor gücü pozitif olmalı")
    elif arac.elektrikMotorGucuKw is not None:
        raise ValueError(f"kalemId={arac.kalemId}: ICE için motor gücü boş olmalı")

    if sistem == MotorSistemi.PHEV:
        if arac.co2EmisyonuGKm is None or arac.elektrikliMenzilKm is None:
            raise ValueError(
                f"kalemId={arac.kalemId}: PHEV için CO2 ve elektrikli menzil zorunlu"
            )
        if arac.co2EmisyonuGKm < 0 or arac.elektrikliMenzilKm < 0:
            raise ValueError(f"kalemId={arac.kalemId}: Teknik değerler negatif olamaz")
    elif arac.co2EmisyonuGKm is not None or arac.elektrikliMenzilKm is not None:
        raise ValueError(f"kalemId={arac.kalemId}: CO2/menzil yalnızca PHEV'de olmalı")

    for ek in arac.ekHizmetler:
        if ek.miktar <= 0 or ek.vergisizBirimFiyat < 0:
            raise ValueError(
                f"kalemId={ek.kalemId}: Ek hizmet miktarı pozitif, fiyatı negatif "
                "olmamalı"
            )


def faturaDogrula(fatura: Fatura) -> None:
    araclar = [kalem for kalem in fatura.kalemler if isinstance(kalem, AracKalemi)]
    if not araclar:
        raise ValueError(f"faturaId={fatura.faturaId}: En az bir araç kalemi gerekli")
    if not Decimal("0") <= fatura.ekIskontoOrani <= Decimal("1"):
        raise ValueError(
            f"faturaId={fatura.faturaId}: Ek iskonto 0 ile 1 arasında olmalı"
        )
    toplam_iskonto = fatura.ekIskontoOrani
    if fatura.musteriTuru == MusteriTuru.KURUMSAL:
        toplam_iskonto += KURUMSAL_ISKONTO_ORANI
    if toplam_iskonto > 1:
        raise ValueError(
            f"faturaId={fatura.faturaId}: Toplam iskonto %100'ü aşamaz"
        )

    fatura_ekleri = {
        kalem.kalemId
        for kalem in fatura.kalemler
        if isinstance(kalem, EkHizmetKalemi)
    }
    bagli_ekler = []
    for arac in araclar:
        aracDogrula(arac)
        bagli_ekler.extend(ek.kalemId for ek in arac.ekHizmetler)
    if len(bagli_ekler) != len(set(bagli_ekler)) or set(bagli_ekler) != fatura_ekleri:
        raise ValueError(
            f"faturaId={fatura.faturaId}: Her ek hizmet aynı faturadaki bir araca "
            "bağlanmalı"
        )


def faturaHesapla(
    fatura: Fatura,
) -> Tuple[Decimal, Decimal, Decimal]:
    faturaDogrula(fatura)
    matrahHesaplayici = MatrahHesaplayici()
    tarifeSecici = TarifeSecici()
    otvHesaplayici = OtvHesaplayici()
    kdvHesaplayici = KdvHesaplayici()
    iskontoOrani = matrahHesaplayici.iskontoOraniHesapla(
        fatura.musteriTuru, fatura.ekIskontoOrani
    )
    toplamOtv = Decimal("0")
    toplamKdv = Decimal("0")
    genelToplam = Decimal("0")

    for arac in (
        kalem for kalem in fatura.kalemler if isinstance(kalem, AracKalemi)
    ):
        brutBedel = matrahHesaplayici.brutBedelHesapla(arac, arac.ekHizmetler)
        netBedel = matrahHesaplayici.netBedelHesapla(brutBedel, iskontoOrani)
        vadeFarki = matrahHesaplayici.vadeFarkiHesapla(
            netBedel, fatura.odemeTuru
        )
        otvMatrahi = matrahHesaplayici.otvMatrahiHesapla(netBedel, vadeFarki)
        tarife = tarifeSecici.tarifeSec(arac, otvMatrahi)
        otvOrani = tarife.oranBul(arac, otvMatrahi)
        arac.otvSonucu = otvHesaplayici.otvHesapla(otvMatrahi, otvOrani)
        arac.kdvSonucu = kdvHesaplayici.kdvHesapla(
            otvMatrahi, arac.otvSonucu.uygulanacakOtv
        )

        toplamOtv += arac.otvSonucu.uygulanacakOtv
        toplamKdv += arac.kdvSonucu.kdv
        genelToplam += arac.kdvSonucu.vergilerDahilToplam

    return toplamOtv, toplamKdv, genelToplam


def _metin(row: Dict[str, Optional[str]], alan: str, satir_no: int) -> str:
    deger = row.get(alan)
    if deger is None or not deger.strip():
        raise ValueError(f"Satır {satir_no}: '{alan}' boş olamaz")
    return deger.strip()


def _tamsayi(
    row: Dict[str, Optional[str]],
    alan: str,
    satir_no: int,
    bos_olabilir: bool = False,
) -> Optional[int]:
    deger = row.get(alan)
    if deger is None or not deger.strip():
        if bos_olabilir:
            return None
        raise ValueError(f"Satır {satir_no}: '{alan}' boş olamaz")
    try:
        return int(deger)
    except ValueError as exc:
        raise ValueError(f"Satır {satir_no}: '{alan}' tam sayı olmalı") from exc


def _ondalik(
    row: Dict[str, Optional[str]],
    alan: str,
    satir_no: int,
    bos_olabilir: bool = False,
) -> Optional[Decimal]:
    deger = row.get(alan)
    if deger is None or not deger.strip():
        if bos_olabilir:
            return None
        raise ValueError(f"Satır {satir_no}: '{alan}' boş olamaz")
    try:
        sonuc = Decimal(deger.strip())
    except InvalidOperation as exc:
        raise ValueError(f"Satır {satir_no}: '{alan}' sayı olmalı") from exc
    if not sonuc.is_finite():
        raise ValueError(f"Satır {satir_no}: '{alan}' sonlu bir sayı olmalı")
    return sonuc


def _zorunlu_tamsayi(
    row: Dict[str, Optional[str]], alan: str, satir_no: int
) -> int:
    deger = _tamsayi(row, alan, satir_no)
    if deger is None:
        raise ValueError(f"Satır {satir_no}: '{alan}' boş olamaz")
    return deger


def _zorunlu_ondalik(
    row: Dict[str, Optional[str]], alan: str, satir_no: int
) -> Decimal:
    deger = _ondalik(row, alan, satir_no)
    if deger is None:
        raise ValueError(f"Satır {satir_no}: '{alan}' boş olamaz")
    return deger


def _enum_degeri(enum_sinifi: type, deger: str, alan: str, satir_no: int):
    try:
        return enum_sinifi(deger)
    except ValueError as exc:
        izin_verilenler = ", ".join(item.value for item in enum_sinifi)
        raise ValueError(
            f"Satır {satir_no}: '{alan}' değeri {izin_verilenler} olmalı"
        ) from exc


def faturalariOku(dosyaYolu: Path) -> List[Fatura]:
    faturalar: Dict[int, Fatura] = {}
    kalem_idleri = set()
    araclar: Dict[int, AracKalemi] = {}
    bekleyen_ekler: List[Tuple[int, int, EkHizmetKalemi]] = []
    fatura_meta: Dict[int, Tuple[MusteriTuru, OdemeTuru, Decimal]] = {}

    with dosyaYolu.open("r", encoding="utf-8-sig", newline="") as dosya:
        okuyucu = csv.DictReader(dosya)
        if okuyucu.fieldnames is None:
            raise ValueError("CSV dosyası boş veya başlık satırı yok")
        eksik_basliklar = [alan for alan in BASLIK if alan not in okuyucu.fieldnames]
        if eksik_basliklar:
            raise ValueError(
                "CSV başlıklarında eksik sütun(lar): " + ", ".join(eksik_basliklar)
            )

        for satir_no, row in enumerate(okuyucu, start=2):
            if row is None:
                continue
            if None in row:
                raise ValueError(f"Satır {satir_no}: Fazladan CSV sütunu bulundu")
            if not any(deger and deger.strip() for deger in row.values()):
                continue
            try:
                fatura_id = _zorunlu_tamsayi(row, "faturaId", satir_no)
                kalem_id = _zorunlu_tamsayi(row, "kalemId", satir_no)
                miktar = _zorunlu_tamsayi(row, "miktar", satir_no)
                birim_fiyat = _zorunlu_ondalik(
                    row, "vergisizBirimFiyat", satir_no
                )
                musteri = _enum_degeri(
                    MusteriTuru, _metin(row, "musteriTuru", satir_no),
                    "musteriTuru", satir_no
                )
                odeme = _enum_degeri(
                    OdemeTuru, _metin(row, "odemeTuru", satir_no),
                    "odemeTuru", satir_no
                )
                ek_iskonto = _zorunlu_ondalik(row, "ekIskontoOrani", satir_no)
                if fatura_id <= 0 or kalem_id <= 0 or miktar <= 0:
                    raise ValueError("ID ve miktar değerleri pozitif olmalı")
                if birim_fiyat < 0:
                    raise ValueError("vergisizBirimFiyat negatif olamaz")

                meta = (musteri, odeme, ek_iskonto)
                if fatura_id in fatura_meta and fatura_meta[fatura_id] != meta:
                    raise ValueError(
                        f"faturaId={fatura_id} satırlarında müşteri, ödeme ve "
                        "iskonto bilgileri aynı olmalı"
                    )
                fatura_meta[fatura_id] = meta
                fatura = faturalar.setdefault(
                    fatura_id, Fatura(fatura_id, musteri, odeme, ek_iskonto)
                )
                if kalem_id in kalem_idleri:
                    raise ValueError(f"kalemId={kalem_id} birden fazla kullanılmış")
                kalem_idleri.add(kalem_id)

                kalem_turu = _metin(row, "kalemTuru", satir_no)
                if kalem_turu == "ARAC":
                    motor_sistemi = _enum_degeri(
                        MotorSistemi, _metin(row, "motorSistemi", satir_no),
                        "motorSistemi", satir_no
                    )
                    arac = AracKalemi(
                        kalemId=kalem_id,
                        miktar=miktar,
                        vergisizBirimFiyat=birim_fiyat,
                        motorSistemi=motor_sistemi,
                        motorSilindirHacmiCc=_tamsayi(
                            row, "motorSilindirHacmiCc", satir_no, True
                        ),
                        elektrikMotorGucuKw=_ondalik(
                            row, "elektrikMotorGucuKw", satir_no, True
                        ),
                        co2EmisyonuGKm=_ondalik(
                            row, "co2EmisyonuGKm", satir_no, True
                        ),
                        elektrikliMenzilKm=_tamsayi(
                            row, "elektrikliMenzilKm", satir_no, True
                        ),
                        modelAciklamasi=(row.get("modelAciklamasi") or "").strip(),
                    )
                    if _var_mi(row, "bagliAracKalemId") or _var_mi(row, "aciklama"):
                        raise ValueError("Araç satırında ek hizmet bilgisi bulunamaz")
                    araclar[kalem_id] = arac
                    kalem = arac
                elif kalem_turu == "EK_HIZMET":
                    bagli_arac_id = _zorunlu_tamsayi(
                        row, "bagliAracKalemId", satir_no
                    )
                    if any(
                        _var_mi(row, alan)
                        for alan in (
                            "motorSistemi",
                            "motorSilindirHacmiCc",
                            "elektrikMotorGucuKw",
                            "co2EmisyonuGKm",
                            "elektrikliMenzilKm",
                            "modelAciklamasi",
                        )
                    ):
                        raise ValueError("Ek hizmet satırında araç bilgisi bulunamaz")
                    kalem = EkHizmetKalemi(
                        kalemId=kalem_id,
                        miktar=miktar,
                        vergisizBirimFiyat=birim_fiyat,
                        aciklama=_metin(row, "aciklama", satir_no),
                    )
                    bekleyen_ekler.append((fatura_id, bagli_arac_id, kalem))
                else:
                    raise ValueError("kalemTuru ARAC veya EK_HIZMET olmalı")

                fatura.kalemler.append(kalem)
            except ValueError as exc:
                raise ValueError(f"Satır {satir_no}: {exc}") from exc

    if not faturalar:
        raise ValueError("CSV dosyasında fatura kaydı bulunamadı")

    kalem_faturalari = {
        kalem.kalemId: fatura_id
        for fatura_id, fatura in faturalar.items()
        for kalem in fatura.kalemler
    }
    for fatura_id, arac_id, ek in bekleyen_ekler:
        arac = araclar.get(arac_id)
        if arac is None or kalem_faturalari.get(arac_id) != fatura_id:
            raise ValueError(
                f"kalemId={ek.kalemId}: Bağlı araç aynı faturada bulunamadı"
            )
        arac.ekHizmetler.append(ek)

    # Doğrulama burada değil, faturaHesapla içinde bir kez yapılır.
    return list(faturalar.values())


def _var_mi(row: Dict[str, Optional[str]], alan: str) -> bool:
    deger = row.get(alan)
    return deger is not None and bool(deger.strip())


@dataclass
class CalistirmaSonucu:
    okumaSn: float
    hesaplamaSn: float
    faturaSayisi: int
    toplamOtv: Decimal
    toplamKdv: Decimal
    genelToplam: Decimal

    @property
    def toplamSn(self) -> float:
        return self.okumaSn + self.hesaplamaSn

    def sonuc(self) -> Tuple[int, Decimal, Decimal, Decimal]:
        return (self.faturaSayisi, self.toplamOtv, self.toplamKdv, self.genelToplam)


def detayYaz(faturalar: List[Fatura]) -> None:
    for fatura in faturalar:
        faturaOtv = Decimal("0")
        faturaKdv = Decimal("0")
        faturaToplam = Decimal("0")
        for kalem in fatura.kalemler:
            if isinstance(kalem, AracKalemi):
                sonuc_otv = kalem.otvSonucu
                sonuc_kdv = kalem.kdvSonucu
                faturaOtv += sonuc_otv.uygulanacakOtv
                faturaKdv += sonuc_kdv.kdv
                faturaToplam += sonuc_kdv.vergilerDahilToplam
                print(
                    f"  Arac kalemi {kalem.kalemId}: "
                    f"matrah={sonuc_otv.otvMatrahi} TL, "
                    f"OTV orani=%{sonuc_otv.otvOrani * 100}, "
                    f"OTV={sonuc_otv.uygulanacakOtv} TL, "
                    f"KDV={sonuc_kdv.kdv} TL, "
                    f"toplam={sonuc_kdv.vergilerDahilToplam} TL"
                )
        print(
            f"Fatura {fatura.faturaId}: OTV={faturaOtv} TL, "
            f"KDV={faturaKdv} TL, genel toplam={faturaToplam} TL"
        )


def calistir(girdi: Path, detay: bool) -> CalistirmaSonucu:
    """Dosyayı okur ve tüm faturaları hesaplar; iki aşamanın süresini ölçer.

    Ayrıntılı çıktı süre ölçümünden sonra yazılır, böylece ekrana yazdırma
    süresi ölçüme karışmaz.
    """
    t0 = time.perf_counter()
    faturalar = faturalariOku(girdi)
    t1 = time.perf_counter()
    toplamOtv = Decimal("0")
    toplamKdv = Decimal("0")
    genelToplam = Decimal("0")
    for fatura in faturalar:
        otv, kdv, toplam = faturaHesapla(fatura)
        toplamOtv += otv
        toplamKdv += kdv
        genelToplam += toplam
    t2 = time.perf_counter()

    if detay:
        detayYaz(faturalar)
    return CalistirmaSonucu(
        t1 - t0, t2 - t1, len(faturalar), toplamOtv, toplamKdv, genelToplam
    )


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--girdi", type=Path, default=Path("faturalar.csv"),
        help="fatura_verisi_uret.py tarafından oluşturulan CSV dosyası"
    )
    parser.add_argument(
        "--detay", action="store_true",
        help="İlk çalıştırmada her araç ve her fatura için sonucu göster"
    )
    parser.add_argument(
        "--tekrar", type=int, default=3,
        help="Aynı veriyle kaç kez çalıştırılacağı (varsayılan 3)"
    )
    args = parser.parse_args()
    if args.tekrar < 1:
        parser.error("--tekrar en az 1 olmalıdır")

    try:
        sonuclar: List[CalistirmaSonucu] = []
        for i in range(args.tekrar):
            sonuclar.append(calistir(args.girdi, args.detay and i == 0))
    except (OSError, csv.Error, ValueError) as exc:
        parser.exit(2, f"Hata: {exc}\n")

    print(f"{'Calistirma':<12}{'Okuma (sn)':>12}{'Hesaplama (sn)':>16}{'Toplam (sn)':>13}")
    for no, s in enumerate(sonuclar, start=1):
        print(f"{no:<12}{s.okumaSn:>12.3f}{s.hesaplamaSn:>16.3f}{s.toplamSn:>13.3f}")
    n = len(sonuclar)
    print(
        f"{'Ortalama':<12}"
        f"{sum(s.okumaSn for s in sonuclar) / n:>12.3f}"
        f"{sum(s.hesaplamaSn for s in sonuclar) / n:>16.3f}"
        f"{sum(s.toplamSn for s in sonuclar) / n:>13.3f}"
    )
    print(
        f"{'En kisa':<12}{min(s.okumaSn for s in sonuclar):>12.3f}"
        f"{min(s.hesaplamaSn for s in sonuclar):>16.3f}"
        f"{min(s.toplamSn for s in sonuclar):>13.3f}"
    )
    print(
        f"{'En uzun':<12}{max(s.okumaSn for s in sonuclar):>12.3f}"
        f"{max(s.hesaplamaSn for s in sonuclar):>16.3f}"
        f"{max(s.toplamSn for s in sonuclar):>13.3f}"
    )

    ayni = all(s.sonuc() == sonuclar[0].sonuc() for s in sonuclar)
    print(f"Sonuclar {n} calistirmada ayni: {'EVET' if ayni else 'HAYIR'}")
    ilk = sonuclar[0]
    print(
        f"{ilk.faturaSayisi} fatura hesaplandi. "
        f"OTV={ilk.toplamOtv} TL, KDV={ilk.toplamKdv} TL, "
        f"genel toplam={ilk.genelToplam} TL"
    )
    return 0 if ayni else 1


if __name__ == "__main__":
    raise SystemExit(main())
