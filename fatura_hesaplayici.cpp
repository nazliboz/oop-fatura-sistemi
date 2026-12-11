// C++17 counterpart of fatura_hesaplayici.py.
// Build: g++ -std=c++17 -O2 -Wall -Wextra -pedantic fatura_hesaplayici.cpp -o fatura_hesaplayici.exe
// Run:   fatura_hesaplayici.exe --girdi faturalar.csv --detay --tekrar 3
//
// Visual Studio: proje ayarlarinda C++ Language Standard = ISO C++17 secilmeli.
// Komut satirindan: cl /std:c++17 /EHsc /O2 fatura_hesaplayici.cpp
//
// Para ve oranlar Python'daki decimal.Decimal gibi tam ondalik tutulur
// (128 bitlik tam sayi + ondalik basamak sayisi); yuvarlama yapilmaz.

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <locale>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

// Her derleyicide (Visual Studio/MSVC, g++, clang) calisan 128 bitlik
// isaretli tam sayi. Iki adet 64 bitlik parcada, ikiye tumleyen bicimde tutulur.
// Tasma olursa hata firlatir; sessizce yanlis sonuc uretmez.
class Int128 {
public:
    Int128() = default;
    Int128(long long value)
        : hi_(value < 0 ? ~0ULL : 0ULL), lo_(static_cast<std::uint64_t>(value)) {}

    bool negatif() const { return (hi_ >> 63) != 0; }
    bool sifir() const { return hi_ == 0 && lo_ == 0; }

    friend Int128 operator-(const Int128& a) {
        Int128 r;
        r.lo_ = ~a.lo_ + 1;
        r.hi_ = ~a.hi_ + (r.lo_ == 0 ? 1 : 0);
        return r;
    }
    friend Int128 operator+(const Int128& a, const Int128& b) {
        Int128 r;
        r.lo_ = a.lo_ + b.lo_;
        r.hi_ = a.hi_ + b.hi_ + (r.lo_ < a.lo_ ? 1 : 0);
        if (a.negatif() == b.negatif() && r.negatif() != a.negatif()) {
            throw std::overflow_error("Sayi 128 bit sinirini asti");
        }
        return r;
    }
    friend Int128 operator-(const Int128& a, const Int128& b) { return a + (-b); }

    friend Int128 operator*(const Int128& a, const Int128& b) {
        const bool sonucNegatif = a.negatif() != b.negatif();
        Int128 x = a.negatif() ? -a : a;
        Int128 y = b.negatif() ? -b : b;
        if (x.hi_ != 0 && y.hi_ != 0) {
            throw std::overflow_error("Sayi 128 bit sinirini asti");
        }
        if (x.hi_ != 0) std::swap(x, y);  // artik x.hi_ == 0
        std::uint64_t ustKisim = 0;
        Int128 r;
        carp64(x.lo_, y.lo_, r.hi_, r.lo_);
        std::uint64_t carpimAlt = 0;
        carp64(x.lo_, y.hi_, ustKisim, carpimAlt);
        const std::uint64_t yeniHi = r.hi_ + carpimAlt;
        if (ustKisim != 0 || yeniHi < r.hi_ || (yeniHi >> 63) != 0) {
            throw std::overflow_error("Sayi 128 bit sinirini asti");
        }
        r.hi_ = yeniHi;
        return sonucNegatif ? -r : r;
    }

    friend bool operator<(const Int128& a, const Int128& b) {
        const auto ah = static_cast<std::int64_t>(a.hi_);
        const auto bh = static_cast<std::int64_t>(b.hi_);
        return ah != bh ? ah < bh : a.lo_ < b.lo_;
    }
    friend bool operator==(const Int128& a, const Int128& b) {
        return a.hi_ == b.hi_ && a.lo_ == b.lo_;
    }

    // Mutlak degerin onluk yazimi.
    std::string mutlakRakamlar() const {
        Int128 x = negatif() ? -*this : *this;
        std::uint64_t hi = x.hi_, lo = x.lo_;
        std::string rakamlar;
        do {
            // 128 bitlik sayiyi 10'a bol; 32 bitlik parcalarla, tasmadan.
            std::uint64_t kalan = hi % 10;
            hi /= 10;
            const std::uint64_t ust = (kalan << 32) | (lo >> 32);
            const std::uint64_t ustBolum = ust / 10;
            kalan = ust % 10;
            const std::uint64_t alt = (kalan << 32) | (lo & 0xFFFFFFFFULL);
            const std::uint64_t altBolum = alt / 10;
            kalan = alt % 10;
            lo = (ustBolum << 32) | altBolum;
            rakamlar.push_back(static_cast<char>('0' + kalan));
        } while (hi != 0 || lo != 0);
        std::reverse(rakamlar.begin(), rakamlar.end());
        return rakamlar;
    }

private:
    // 64 x 64 -> 128 bit carpim, 32 bitlik parcalarla.
    static void carp64(std::uint64_t a, std::uint64_t b,
                       std::uint64_t& hi, std::uint64_t& lo) {
        const std::uint64_t aL = a & 0xFFFFFFFFULL, aH = a >> 32;
        const std::uint64_t bL = b & 0xFFFFFFFFULL, bH = b >> 32;
        const std::uint64_t ll = aL * bL, lh = aL * bH, hl = aH * bL, hh = aH * bH;
        const std::uint64_t orta = (ll >> 32) + (lh & 0xFFFFFFFFULL) + (hl & 0xFFFFFFFFULL);
        lo = (orta << 32) | (ll & 0xFFFFFFFFULL);
        hi = hh + (lh >> 32) + (hl >> 32) + (orta >> 32);
    }

    std::uint64_t hi_ = 0;
    std::uint64_t lo_ = 0;
};

// Tam ondalik sayi: deger = mantis / 10^basamak.
// Python decimal.Decimal ile ayni kurallar: toplamada basamak sayisi buyuk
// olan alinir, carpmada basamak sayilari toplanir, yuvarlama yapilmaz.
class Decimal {
public:
    Decimal() = default;
    Decimal(long long value) : mantis_(value), basamak_(0) {}

    static Decimal parse(const std::string& text) {
        if (text.empty()) throw std::runtime_error("bos sayi");
        std::size_t i = 0;
        bool negatif = false;
        if (text[i] == '+' || text[i] == '-') {
            negatif = text[i] == '-';
            ++i;
        }
        Int128 mantis = 0;
        int basamak = 0;
        int rakamSayisi = 0;
        bool nokta = false;
        for (; i < text.size(); ++i) {
            const char ch = text[i];
            if (ch == '.' && !nokta) {
                nokta = true;
            } else if (ch >= '0' && ch <= '9') {
                if (++rakamSayisi > 36) throw std::runtime_error("sayi cok uzun");
                mantis = mantis * Int128(10) + Int128(ch - '0');
                if (nokta) ++basamak;
            } else {
                throw std::runtime_error("gecersiz sayi");
            }
        }
        if (rakamSayisi == 0) throw std::runtime_error("gecersiz sayi");
        Decimal d;
        d.mantis_ = negatif ? -mantis : mantis;
        d.basamak_ = basamak;
        return d;
    }

    friend Decimal operator+(const Decimal& a, const Decimal& b) {
        const int s = std::max(a.basamak_, b.basamak_);
        Decimal r;
        r.mantis_ = a.olcekle(s) + b.olcekle(s);
        r.basamak_ = s;
        return r;
    }
    friend Decimal operator-(const Decimal& a, const Decimal& b) {
        const int s = std::max(a.basamak_, b.basamak_);
        Decimal r;
        r.mantis_ = a.olcekle(s) - b.olcekle(s);
        r.basamak_ = s;
        return r;
    }
    friend Decimal operator*(const Decimal& a, const Decimal& b) {
        Decimal r;
        r.mantis_ = a.mantis_ * b.mantis_;
        r.basamak_ = a.basamak_ + b.basamak_;
        return r;
    }
    Decimal& operator+=(const Decimal& other) { return *this = *this + other; }

    friend bool operator<(const Decimal& a, const Decimal& b) {
        const int s = std::max(a.basamak_, b.basamak_);
        return a.olcekle(s) < b.olcekle(s);
    }
    friend bool operator>(const Decimal& a, const Decimal& b) { return b < a; }
    friend bool operator<=(const Decimal& a, const Decimal& b) { return !(b < a); }
    friend bool operator>=(const Decimal& a, const Decimal& b) { return !(a < b); }
    friend bool operator==(const Decimal& a, const Decimal& b) {
        return !(a < b) && !(b < a);
    }
    friend bool operator!=(const Decimal& a, const Decimal& b) { return !(a == b); }

    // Python str(Decimal) ile ayni yazim: tum ondalik basamaklar korunur.
    std::string metin() const {
        std::string rakamlar = mantis_.mutlakRakamlar();
        if (static_cast<int>(rakamlar.size()) <= basamak_) {
            rakamlar.insert(0, static_cast<std::size_t>(basamak_ + 1) - rakamlar.size(), '0');
        }
        if (basamak_ > 0) {
            rakamlar.insert(rakamlar.end() - basamak_, '.');
        }
        return (mantis_.negatif() ? "-" : "") + rakamlar;
    }
    friend std::ostream& operator<<(std::ostream& out, const Decimal& d) {
        return out << d.metin();
    }

private:
    Int128 olcekle(int hedefBasamak) const {
        static const std::vector<Int128> ONUN_KUVVETLERI = [] {
            std::vector<Int128> kuvvetler(38, Int128(1));
            for (std::size_t i = 1; i < kuvvetler.size(); ++i) {
                kuvvetler[i] = kuvvetler[i - 1] * Int128(10);
            }
            return kuvvetler;
        }();
        return mantis_ * ONUN_KUVVETLERI.at(
            static_cast<std::size_t>(hedefBasamak - basamak_));
    }

    Int128 mantis_ = 0;
    int basamak_ = 0;
};

Decimal D(const char* text) { return Decimal::parse(text); }

const Decimal KURUMSAL_ISKONTO_ORANI = D("0.05");
const Decimal BIREYSEL_ISKONTO_ORANI = D("0.00");
const Decimal TAKSITLI_VADE_FARKI = D("0.10");
const Decimal PESIN_VADE_FARKI = D("0.00");
const Decimal KDV_ORANI = D("0.20");
const Decimal ASGARI_MAKTU_OTV = D("100000");
const Decimal SIFIR = D("0");
const Decimal BIR = D("1");

// Tarife sinirlari ve oranlari (her cagrida yeniden olusturulmamasi icin).
const Decimal TL_650_BIN = D("650000"), TL_850_BIN = D("850000"),
              TL_900_BIN = D("900000"), TL_1_1_MILYON = D("1100000"),
              TL_1_25_MILYON = D("1250000"), TL_1_35_MILYON = D("1350000"),
              TL_1_65_MILYON = D("1650000");
const Decimal KW_50 = D("50"), KW_100 = D("100"), KW_160 = D("160");
const Decimal CO2_25 = D("25");
const Decimal ORAN_025 = D("0.25"), ORAN_045 = D("0.45"), ORAN_055 = D("0.55"),
              ORAN_065 = D("0.65"), ORAN_070 = D("0.70"), ORAN_075 = D("0.75"),
              ORAN_080 = D("0.80"), ORAN_085 = D("0.85"), ORAN_090 = D("0.90"),
              ORAN_100 = D("1.00"), ORAN_150 = D("1.50"), ORAN_170 = D("1.70"),
              ORAN_220 = D("2.20");

enum class MusteriTuru { BIREYSEL, KURUMSAL };
enum class OdemeTuru { PESIN, TAKSITLI };
enum class MotorSistemi { ICE, HEV, PHEV, BEV };

struct OtvSonucu {
    Decimal otvMatrahi;
    Decimal otvOrani;
    Decimal nispiOtv;
    Decimal uygulanacakOtv;
};

struct KdvSonucu {
    Decimal kdvMatrahi;
    Decimal kdvOrani;
    Decimal kdv;
    Decimal vergilerDahilToplam;
};

class FaturaKalemi {
public:
    int kalemId;
    int miktar;
    Decimal vergisizBirimFiyat;

    FaturaKalemi(int kalemId, int miktar, Decimal vergisizBirimFiyat)
        : kalemId(kalemId),
          miktar(miktar),
          vergisizBirimFiyat(vergisizBirimFiyat) {}

    virtual ~FaturaKalemi() = default;
    virtual Decimal kalemToplami() const = 0;
};

class EkHizmetKalemi final : public FaturaKalemi {
public:
    std::string aciklama;

    EkHizmetKalemi(
        int kalemId,
        int miktar,
        Decimal vergisizBirimFiyat,
        std::string aciklama
    )
        : FaturaKalemi(kalemId, miktar, vergisizBirimFiyat),
          aciklama(std::move(aciklama)) {}

    Decimal kalemToplami() const override {
        return Decimal(miktar) * vergisizBirimFiyat;
    }
};

class AracKalemi final : public FaturaKalemi {
public:
    MotorSistemi motorSistemi;
    std::optional<int> motorSilindirHacmiCc;
    std::optional<Decimal> elektrikMotorGucuKw;
    std::optional<Decimal> co2EmisyonuGKm;
    std::optional<int> elektrikliMenzilKm;
    std::string modelAciklamasi;
    std::vector<std::shared_ptr<EkHizmetKalemi>> ekHizmetler;
    std::optional<OtvSonucu> otvSonucu;
    std::optional<KdvSonucu> kdvSonucu;

    AracKalemi(
        int kalemId,
        int miktar,
        Decimal vergisizBirimFiyat,
        MotorSistemi motorSistemi
    )
        : FaturaKalemi(kalemId, miktar, vergisizBirimFiyat),
          motorSistemi(motorSistemi) {}

    Decimal kalemToplami() const override {
        return Decimal(miktar) * vergisizBirimFiyat;
    }
};

class Fatura {
public:
    int faturaId;
    MusteriTuru musteriTuru;
    OdemeTuru odemeTuru;
    Decimal ekIskontoOrani;
    std::vector<std::shared_ptr<FaturaKalemi>> kalemler;

    Fatura(
        int faturaId,
        MusteriTuru musteriTuru,
        OdemeTuru odemeTuru,
        Decimal ekIskontoOrani
    )
        : faturaId(faturaId),
          musteriTuru(musteriTuru),
          odemeTuru(odemeTuru),
          ekIskontoOrani(ekIskontoOrani) {}
};

class MatrahHesaplayici {
public:
    Decimal brutBedelHesapla(
        const AracKalemi& arac,
        const std::vector<std::shared_ptr<EkHizmetKalemi>>& ekHizmetler
    ) const {
        Decimal toplam = arac.kalemToplami();
        for (const auto& ek : ekHizmetler) {
            toplam += ek->kalemToplami();
        }
        return toplam;
    }

    Decimal iskontoOraniHesapla(
        MusteriTuru musteriTuru,
        Decimal ekIskonto
    ) const {
        const Decimal musteriIskontosu =
            musteriTuru == MusteriTuru::KURUMSAL
                ? KURUMSAL_ISKONTO_ORANI
                : BIREYSEL_ISKONTO_ORANI;
        return musteriIskontosu + ekIskonto;
    }

    Decimal netBedelHesapla(Decimal brutBedel, Decimal iskontoOrani) const {
        return brutBedel * (BIR - iskontoOrani);
    }

    Decimal vadeFarkiHesapla(Decimal netBedel, OdemeTuru odemeTuru) const {
        const Decimal oran = odemeTuru == OdemeTuru::TAKSITLI
            ? TAKSITLI_VADE_FARKI
            : PESIN_VADE_FARKI;
        return netBedel * oran;
    }

    Decimal otvMatrahiHesapla(Decimal netBedel, Decimal vadeFarki) const {
        return netBedel + vadeFarki;
    }
};

class OtvTarifesi {
public:
    virtual ~OtvTarifesi() = default;
    virtual Decimal oranBul(const AracKalemi& arac, Decimal matrah) const = 0;
};

class IcTenYanmaliTarife final : public OtvTarifesi {
public:
    Decimal oranBul(const AracKalemi& arac, Decimal matrah) const override {
        if (!arac.motorSilindirHacmiCc) {
            throw std::invalid_argument("Silindir hacmi eksik");
        }
        const int cc = *arac.motorSilindirHacmiCc;
        if (cc <= 1400) {
            if (matrah <= TL_650_BIN) return ORAN_070;
            if (matrah <= TL_900_BIN) return ORAN_075;
            if (matrah <= TL_1_1_MILYON) return ORAN_080;
            return ORAN_090;
        }
        if (cc <= 1600) {
            if (matrah <= TL_850_BIN) return ORAN_075;
            if (matrah <= TL_1_1_MILYON) return ORAN_080;
            if (matrah <= TL_1_65_MILYON) return ORAN_090;
            return ORAN_100;
        }
        if (cc <= 2000) {
            return matrah <= TL_1_65_MILYON ? ORAN_150 : ORAN_170;
        }
        return ORAN_220;
    }
};

class HibritTarife final : public OtvTarifesi {
public:
    Decimal oranBul(const AracKalemi& arac, Decimal matrah) const override {
        if (!arac.motorSilindirHacmiCc) {
            throw std::invalid_argument("Silindir hacmi eksik");
        }
        if (*arac.motorSilindirHacmiCc <= 1800) {
            return matrah <= TL_1_25_MILYON ? ORAN_070 : ORAN_080;
        }
        return matrah <= TL_1_65_MILYON ? ORAN_150 : ORAN_170;
    }
};

class SarjEdilebilirHibritTarife final : public OtvTarifesi {
public:
    Decimal oranBul(const AracKalemi& arac, Decimal matrah) const override {
        if (!arac.motorSilindirHacmiCc) {
            throw std::invalid_argument("Silindir hacmi eksik");
        }
        if (*arac.motorSilindirHacmiCc <= 1600) {
            return matrah <= TL_1_35_MILYON ? ORAN_045 : ORAN_075;
        }
        return ORAN_085;
    }
};

class ElektrikliTarife final : public OtvTarifesi {
public:
    Decimal oranBul(const AracKalemi& arac, Decimal matrah) const override {
        if (!arac.elektrikMotorGucuKw) {
            throw std::invalid_argument("Elektrik motor gucu eksik");
        }
        if (*arac.elektrikMotorGucuKw <= KW_160) {
            return matrah <= TL_1_65_MILYON ? ORAN_025 : ORAN_055;
        }
        return matrah <= TL_1_65_MILYON ? ORAN_065 : ORAN_075;
    }
};

class TarifeSecici {
public:
    std::unique_ptr<OtvTarifesi> tarifeSec(
        const AracKalemi& arac,
        Decimal matrah
    ) const {
        const auto cc = arac.motorSilindirHacmiCc;
        const auto kw = arac.elektrikMotorGucuKw;

        if (arac.motorSistemi == MotorSistemi::BEV) {
            return std::make_unique<ElektrikliTarife>();
        }
        if (arac.motorSistemi == MotorSistemi::ICE) {
            return std::make_unique<IcTenYanmaliTarife>();
        }

        if (arac.motorSistemi == MotorSistemi::PHEV) {
            const bool ozelPhev =
                arac.co2EmisyonuGKm && *arac.co2EmisyonuGKm < CO2_25 &&
                arac.elektrikliMenzilKm && *arac.elektrikliMenzilKm >= 70;
            if (ozelPhev && cc) {
                if (*cc <= 1600 || (*cc <= 1800 && matrah <= TL_1_35_MILYON)) {
                    return std::make_unique<SarjEdilebilirHibritTarife>();
                }
            }
        }

        if (cc && kw) {
            if (*cc > 1600 && *cc <= 1800 && *kw > KW_50) {
                return std::make_unique<HibritTarife>();
            }
            if (*cc > 2000 && *cc <= 2500 && *kw > KW_100) {
                return std::make_unique<HibritTarife>();
            }
        }
        return std::make_unique<IcTenYanmaliTarife>();
    }
};

class OtvHesaplayici {
public:
    OtvSonucu otvHesapla(Decimal matrah, Decimal oran) const {
        const Decimal nispiOtv = matrah * oran;
        const Decimal uygulanacakOtv =
            nispiOtv < ASGARI_MAKTU_OTV ? ASGARI_MAKTU_OTV : nispiOtv;
        return {matrah, oran, nispiOtv, uygulanacakOtv};
    }
};

class KdvHesaplayici {
public:
    KdvSonucu kdvHesapla(Decimal otvMatrahi, Decimal uygulanacakOtv) const {
        const Decimal kdvMatrahi = otvMatrahi + uygulanacakOtv;
        const Decimal kdv = kdvMatrahi * KDV_ORANI;
        return {kdvMatrahi, KDV_ORANI, kdv, kdvMatrahi + kdv};
    }
};

struct FaturaToplami {
    Decimal toplamOtv = SIFIR;
    Decimal toplamKdv = SIFIR;
    Decimal genelToplam = SIFIR;
};

struct EkHizmetBaglantisi {
    int faturaId;
    int aracKalemId;
    int satirNo;
    std::shared_ptr<EkHizmetKalemi> ek;
};

const std::vector<std::string> BASLIK = {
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
};

std::string trim(const std::string& value) {
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return "";
    const auto last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

std::vector<std::string> csvSatiriniAyir(const std::string& line) {
    std::vector<std::string> fields;
    std::string field;
    bool quoted = false;

    for (std::size_t i = 0; i < line.size(); ++i) {
        const char ch = line[i];
        if (quoted) {
            if (ch == '"') {
                if (i + 1 < line.size() && line[i + 1] == '"') {
                    field.push_back('"');
                    ++i;
                } else {
                    quoted = false;
                }
            } else {
                field.push_back(ch);
            }
        } else if (ch == ',') {
            fields.push_back(field);
            field.clear();
        } else if (ch == '"') {
            if (!field.empty()) {
                throw std::runtime_error("CSV icinde hatali tirnak kullanimi");
            }
            quoted = true;
        } else {
            field.push_back(ch);
        }
    }
    if (quoted) {
        throw std::runtime_error("CSV satirinda kapanmayan tirnak var");
    }
    fields.push_back(field);
    return fields;
}

std::map<std::string, std::size_t> baslikIndeksleri(
    std::vector<std::string> fields
) {
    if (fields.empty()) {
        throw std::runtime_error("CSV baslik satiri bulunamadi");
    }
    const std::string bom = "\xEF\xBB\xBF";
    if (fields[0].compare(0, bom.size(), bom) == 0) {
        fields[0].erase(0, bom.size());
    }

    std::map<std::string, std::size_t> indexes;
    for (std::size_t i = 0; i < fields.size(); ++i) {
        const std::string name = trim(fields[i]);
        if (!indexes.emplace(name, i).second) {
            throw std::runtime_error("CSV basliginda yinelenen sutun: " + name);
        }
    }
    for (const auto& name : BASLIK) {
        if (indexes.find(name) == indexes.end()) {
            throw std::runtime_error("CSV basliginda eksik sutun: " + name);
        }
    }
    return indexes;
}

const std::string& hucre(
    const std::vector<std::string>& row,
    const std::map<std::string, std::size_t>& indexes,
    const std::string& column
) {
    const auto it = indexes.find(column);
    if (it == indexes.end() || it->second >= row.size()) {
        throw std::runtime_error("CSV sutunu okunamadi: " + column);
    }
    return row[it->second];
}

std::string zorunluMetin(
    const std::vector<std::string>& row,
    const std::map<std::string, std::size_t>& indexes,
    const std::string& column
) {
    const std::string value = trim(hucre(row, indexes, column));
    if (value.empty()) {
        throw std::runtime_error("'" + column + "' bos olamaz");
    }
    return value;
}

bool hucreDolu(
    const std::vector<std::string>& row,
    const std::map<std::string, std::size_t>& indexes,
    const std::string& column
) {
    return !trim(hucre(row, indexes, column)).empty();
}

int tamsayiOku(const std::string& text, const std::string& fieldName) {
    const std::string value = trim(text);
    if (value.empty()) {
        throw std::runtime_error("'" + fieldName + "' bos olamaz");
    }
    std::size_t used = 0;
    long long parsed = 0;
    try {
        parsed = std::stoll(value, &used);
    } catch (const std::exception&) {
        throw std::runtime_error("'" + fieldName + "' tam sayi olmali");
    }
    if (used != value.size() ||
        parsed < std::numeric_limits<int>::min() ||
        parsed > std::numeric_limits<int>::max()) {
        throw std::runtime_error("'" + fieldName + "' gecerli bir tam sayi olmali");
    }
    return static_cast<int>(parsed);
}

std::optional<int> istegeBagliTamsayiOku(
    const std::string& text,
    const std::string& fieldName
) {
    if (trim(text).empty()) return std::nullopt;
    return tamsayiOku(text, fieldName);
}

Decimal ondalikOku(const std::string& text, const std::string& fieldName) {
    const std::string value = trim(text);
    if (value.empty()) {
        throw std::runtime_error("'" + fieldName + "' bos olamaz");
    }
    try {
        return Decimal::parse(value);
    } catch (const std::exception&) {
        throw std::runtime_error("'" + fieldName + "' sayi olmali");
    }
}

std::optional<Decimal> istegeBagliOndalikOku(
    const std::string& text,
    const std::string& fieldName
) {
    if (trim(text).empty()) return std::nullopt;
    return ondalikOku(text, fieldName);
}

MusteriTuru musteriTuruOku(const std::string& value) {
    if (value == "BIREYSEL") return MusteriTuru::BIREYSEL;
    if (value == "KURUMSAL") return MusteriTuru::KURUMSAL;
    throw std::runtime_error("'musteriTuru' BIREYSEL veya KURUMSAL olmali");
}

OdemeTuru odemeTuruOku(const std::string& value) {
    if (value == "PESIN") return OdemeTuru::PESIN;
    if (value == "TAKSITLI") return OdemeTuru::TAKSITLI;
    throw std::runtime_error("'odemeTuru' PESIN veya TAKSITLI olmali");
}

MotorSistemi motorSistemiOku(const std::string& value) {
    if (value == "ICE") return MotorSistemi::ICE;
    if (value == "HEV") return MotorSistemi::HEV;
    if (value == "PHEV") return MotorSistemi::PHEV;
    if (value == "BEV") return MotorSistemi::BEV;
    throw std::runtime_error("'motorSistemi' ICE, HEV, PHEV veya BEV olmali");
}

void aracDogrula(const AracKalemi& arac) {
    if (arac.miktar != 1) {
        throw std::runtime_error(
            "kalemId=" + std::to_string(arac.kalemId) +
            ": Her arac ayri kalem olmali (miktar 1)"
        );
    }
    if (arac.vergisizBirimFiyat < SIFIR) {
        throw std::runtime_error("Arac birim fiyati negatif olamaz");
    }

    const auto system = arac.motorSistemi;
    const bool hasEngine = system == MotorSistemi::ICE ||
        system == MotorSistemi::HEV || system == MotorSistemi::PHEV;
    if (hasEngine) {
        if (!arac.motorSilindirHacmiCc || *arac.motorSilindirHacmiCc <= 0) {
            throw std::runtime_error(
                "kalemId=" + std::to_string(arac.kalemId) +
                ": Silindir hacmi pozitif ve zorunlu"
            );
        }
    } else if (arac.motorSilindirHacmiCc) {
        throw std::runtime_error("BEV icin silindir hacmi bos olmali");
    }

    const bool hasElectricMotor = system == MotorSistemi::HEV ||
        system == MotorSistemi::PHEV || system == MotorSistemi::BEV;
    if (hasElectricMotor) {
        if (!arac.elektrikMotorGucuKw || *arac.elektrikMotorGucuKw <= SIFIR) {
            throw std::runtime_error(
                "kalemId=" + std::to_string(arac.kalemId) +
                ": Elektrik motor gucu pozitif ve zorunlu"
            );
        }
    } else if (arac.elektrikMotorGucuKw) {
        throw std::runtime_error("ICE icin elektrik motor gucu bos olmali");
    }

    if (system == MotorSistemi::PHEV) {
        if (!arac.co2EmisyonuGKm || !arac.elektrikliMenzilKm) {
            throw std::runtime_error(
                "PHEV icin CO2 emisyonu ve elektrikli menzil zorunlu"
            );
        }
        if (*arac.co2EmisyonuGKm < SIFIR || *arac.elektrikliMenzilKm < 0) {
            throw std::runtime_error("PHEV teknik degerleri negatif olamaz");
        }
    } else if (arac.co2EmisyonuGKm || arac.elektrikliMenzilKm) {
        throw std::runtime_error("CO2 ve menzil yalnizca PHEV icin kullanilir");
    }

    for (const auto& ek : arac.ekHizmetler) {
        if (ek->miktar <= 0 || ek->vergisizBirimFiyat < SIFIR) {
            throw std::runtime_error(
                "Ek hizmet miktari pozitif, birim fiyati negatif olmamali"
            );
        }
    }
}

void faturaDogrula(const Fatura& fatura) {
    std::set<int> faturaEkleri;
    std::set<int> bagliEkler;
    int aracSayisi = 0;

    if (fatura.ekIskontoOrani < SIFIR || fatura.ekIskontoOrani > BIR) {
        throw std::runtime_error(
            "faturaId=" + std::to_string(fatura.faturaId) +
            ": Ek iskonto 0 ile 1 arasinda olmali"
        );
    }
    const Decimal musteriIskontosu =
        fatura.musteriTuru == MusteriTuru::KURUMSAL
            ? KURUMSAL_ISKONTO_ORANI
            : BIREYSEL_ISKONTO_ORANI;
    if (musteriIskontosu + fatura.ekIskontoOrani > BIR) {
        throw std::runtime_error(
            "faturaId=" + std::to_string(fatura.faturaId) +
            ": Toplam iskonto yuzde 100'u asamaz"
        );
    }

    for (const auto& item : fatura.kalemler) {
        if (const auto extra = std::dynamic_pointer_cast<EkHizmetKalemi>(item)) {
            faturaEkleri.insert(extra->kalemId);
        } else if (const auto car = std::dynamic_pointer_cast<AracKalemi>(item)) {
            ++aracSayisi;
            aracDogrula(*car);
            for (const auto& extra : car->ekHizmetler) {
                if (!bagliEkler.insert(extra->kalemId).second) {
                    throw std::runtime_error("Ek hizmet birden fazla araca bagli");
                }
            }
        }
    }
    if (aracSayisi == 0) {
        throw std::runtime_error(
            "faturaId=" + std::to_string(fatura.faturaId) +
            ": En az bir arac kalemi gerekli"
        );
    }
    if (faturaEkleri != bagliEkler) {
        throw std::runtime_error(
            "faturaId=" + std::to_string(fatura.faturaId) +
            ": Her ek hizmet ayni faturadaki bir araca baglanmali"
        );
    }
}

FaturaToplami faturaHesapla(Fatura& fatura) {
    faturaDogrula(fatura);
    MatrahHesaplayici matrahHesaplayici;
    TarifeSecici tarifeSecici;
    OtvHesaplayici otvHesaplayici;
    KdvHesaplayici kdvHesaplayici;

    const Decimal iskontoOrani = matrahHesaplayici.iskontoOraniHesapla(
        fatura.musteriTuru, fatura.ekIskontoOrani
    );
    FaturaToplami totals;

    for (const auto& item : fatura.kalemler) {
        const auto arac = std::dynamic_pointer_cast<AracKalemi>(item);
        if (!arac) continue;

        const Decimal brutBedel =
            matrahHesaplayici.brutBedelHesapla(*arac, arac->ekHizmetler);
        const Decimal netBedel =
            matrahHesaplayici.netBedelHesapla(brutBedel, iskontoOrani);
        const Decimal vadeFarki =
            matrahHesaplayici.vadeFarkiHesapla(netBedel, fatura.odemeTuru);
        const Decimal otvMatrahi =
            matrahHesaplayici.otvMatrahiHesapla(netBedel, vadeFarki);
        const auto tarife = tarifeSecici.tarifeSec(*arac, otvMatrahi);
        const Decimal otvOrani = tarife->oranBul(*arac, otvMatrahi);
        arac->otvSonucu = otvHesaplayici.otvHesapla(otvMatrahi, otvOrani);
        arac->kdvSonucu = kdvHesaplayici.kdvHesapla(
            otvMatrahi, arac->otvSonucu->uygulanacakOtv
        );

        totals.toplamOtv += arac->otvSonucu->uygulanacakOtv;
        totals.toplamKdv += arac->kdvSonucu->kdv;
        totals.genelToplam += arac->kdvSonucu->vergilerDahilToplam;
    }
    return totals;
}

std::vector<Fatura> faturalariOku(const std::string& filePath) {
    std::ifstream input(filePath, std::ios::binary);
    if (!input) {
        throw std::runtime_error("CSV dosyasi acilamadi: " + filePath);
    }

    std::string line;
    std::vector<std::string> header;
    int lineNumber = 0;
    while (std::getline(input, line)) {
        ++lineNumber;
        if (!trim(line).empty()) {
            header = csvSatiriniAyir(line);
            break;
        }
    }
    if (header.empty()) {
        throw std::runtime_error("CSV dosyasi bos veya baslik satiri yok");
    }
    const auto indexes = baslikIndeksleri(header);

    std::map<int, Fatura> faturalar;
    std::map<int, std::pair<MusteriTuru, OdemeTuru>> faturaTurleri;
    std::map<int, Decimal> faturaIskontolari;
    std::map<int, int> kalemFaturaIdleri;
    std::map<int, std::shared_ptr<AracKalemi>> araclar;
    std::vector<EkHizmetBaglantisi> bekleyenEkler;

    while (std::getline(input, line)) {
        ++lineNumber;
        if (trim(line).empty()) continue;

        try {
            const auto row = csvSatiriniAyir(line);
            if (row.size() != header.size()) {
                throw std::runtime_error(
                    "CSV sutun sayisi baslikla eslesmiyor"
                );
            }
            const int faturaId = tamsayiOku(
                hucre(row, indexes, "faturaId"), "faturaId"
            );
            const int kalemId = tamsayiOku(
                hucre(row, indexes, "kalemId"), "kalemId"
            );
            const int miktar = tamsayiOku(
                hucre(row, indexes, "miktar"), "miktar"
            );
            const Decimal birimFiyat = ondalikOku(
                hucre(row, indexes, "vergisizBirimFiyat"),
                "vergisizBirimFiyat"
            );
            const auto musteri = musteriTuruOku(
                zorunluMetin(row, indexes, "musteriTuru")
            );
            const auto odeme = odemeTuruOku(
                zorunluMetin(row, indexes, "odemeTuru")
            );
            const Decimal ekIskonto = ondalikOku(
                hucre(row, indexes, "ekIskontoOrani"), "ekIskontoOrani"
            );

            if (faturaId <= 0 || kalemId <= 0 || miktar <= 0) {
                throw std::runtime_error("ID ve miktar pozitif olmali");
            }
            if (birimFiyat < SIFIR) {
                throw std::runtime_error("Birim fiyat negatif olamaz");
            }
            const auto types = std::make_pair(musteri, odeme);
            const auto existingTypes = faturaTurleri.find(faturaId);
            if (existingTypes != faturaTurleri.end() &&
                existingTypes->second != types) {
                throw std::runtime_error(
                    "Ayni faturadaki musteri ve odeme turleri eslesmeli"
                );
            }
            const auto existingDiscount = faturaIskontolari.find(faturaId);
            if (existingDiscount != faturaIskontolari.end() &&
                existingDiscount->second != ekIskonto) {
                throw std::runtime_error(
                    "Ayni faturadaki ek iskonto oranlari eslesmeli"
                );
            }
            faturaTurleri[faturaId] = types;
            faturaIskontolari[faturaId] = ekIskonto;

            auto invoice = faturalar.find(faturaId);
            if (invoice == faturalar.end()) {
                invoice = faturalar.emplace(
                    std::piecewise_construct,
                    std::forward_as_tuple(faturaId),
                    std::forward_as_tuple(faturaId, musteri, odeme, ekIskonto)
                ).first;
            }
            if (!kalemFaturaIdleri.emplace(kalemId, faturaId).second) {
                throw std::runtime_error(
                    "kalemId birden fazla kez kullanilmis: " +
                    std::to_string(kalemId)
                );
            }

            const std::string kalemTuru =
                zorunluMetin(row, indexes, "kalemTuru");
            std::shared_ptr<FaturaKalemi> item;
            if (kalemTuru == "ARAC") {
                const auto motor = motorSistemiOku(
                    zorunluMetin(row, indexes, "motorSistemi")
                );
                auto car = std::make_shared<AracKalemi>(
                    kalemId, miktar, birimFiyat, motor
                );
                car->motorSilindirHacmiCc = istegeBagliTamsayiOku(
                    hucre(row, indexes, "motorSilindirHacmiCc"),
                    "motorSilindirHacmiCc"
                );
                car->elektrikMotorGucuKw = istegeBagliOndalikOku(
                    hucre(row, indexes, "elektrikMotorGucuKw"),
                    "elektrikMotorGucuKw"
                );
                car->co2EmisyonuGKm = istegeBagliOndalikOku(
                    hucre(row, indexes, "co2EmisyonuGKm"),
                    "co2EmisyonuGKm"
                );
                car->elektrikliMenzilKm = istegeBagliTamsayiOku(
                    hucre(row, indexes, "elektrikliMenzilKm"),
                    "elektrikliMenzilKm"
                );
                car->modelAciklamasi =
                    trim(hucre(row, indexes, "modelAciklamasi"));
                if (hucreDolu(row, indexes, "bagliAracKalemId") ||
                    hucreDolu(row, indexes, "aciklama")) {
                    throw std::runtime_error(
                        "Arac satirinda ek hizmet alani bulunamaz"
                    );
                }
                if (!araclar.emplace(kalemId, car).second) {
                    throw std::runtime_error("Yinelenen arac kalemId");
                }
                item = car;
            } else if (kalemTuru == "EK_HIZMET") {
                const int aracKalemId = tamsayiOku(
                    hucre(row, indexes, "bagliAracKalemId"),
                    "bagliAracKalemId"
                );
                for (const auto& vehicleColumn : {
                         "motorSistemi", "motorSilindirHacmiCc",
                         "elektrikMotorGucuKw", "co2EmisyonuGKm",
                         "elektrikliMenzilKm", "modelAciklamasi"}) {
                    if (hucreDolu(row, indexes, vehicleColumn)) {
                        throw std::runtime_error(
                            "Ek hizmet satirinda arac alani bulunamaz"
                        );
                    }
                }
                auto extra = std::make_shared<EkHizmetKalemi>(
                    kalemId,
                    miktar,
                    birimFiyat,
                    zorunluMetin(row, indexes, "aciklama")
                );
                bekleyenEkler.push_back(
                    {faturaId, aracKalemId, lineNumber, extra}
                );
                item = extra;
            } else {
                throw std::runtime_error(
                    "kalemTuru ARAC veya EK_HIZMET olmali"
                );
            }
            invoice->second.kalemler.push_back(std::move(item));
        } catch (const std::exception& error) {
            throw std::runtime_error(
                "Satir " + std::to_string(lineNumber) + ": " + error.what()
            );
        }
    }

    if (faturalar.empty()) {
        throw std::runtime_error("CSV dosyasinda fatura kaydi yok");
    }
    for (const auto& link : bekleyenEkler) {
        const auto car = araclar.find(link.aracKalemId);
        const auto carInvoice = kalemFaturaIdleri.find(link.aracKalemId);
        if (car == araclar.end() || carInvoice == kalemFaturaIdleri.end() ||
            carInvoice->second != link.faturaId) {
            throw std::runtime_error(
                "Satir " + std::to_string(link.satirNo) +
                ": Bagli arac ayni faturada bulunamadi"
            );
        }
        car->second->ekHizmetler.push_back(link.ek);
    }

    // Dogrulama burada degil, faturaHesapla icinde bir kez yapilir.
    std::vector<Fatura> result;
    result.reserve(faturalar.size());
    for (auto& pair : faturalar) {
        result.push_back(std::move(pair.second));
    }
    return result;
}

struct CalistirmaSonucu {
    double okumaSn = 0.0;
    double hesaplamaSn = 0.0;
    std::size_t faturaSayisi = 0;
    FaturaToplami toplam;

    double toplamSn() const { return okumaSn + hesaplamaSn; }
    bool ayniSonuc(const CalistirmaSonucu& other) const {
        return faturaSayisi == other.faturaSayisi &&
            toplam.toplamOtv == other.toplam.toplamOtv &&
            toplam.toplamKdv == other.toplam.toplamKdv &&
            toplam.genelToplam == other.toplam.genelToplam;
    }
};

void detayYaz(const std::vector<Fatura>& faturalar) {
    for (const auto& fatura : faturalar) {
        FaturaToplami totals;
        for (const auto& item : fatura.kalemler) {
            const auto arac = std::dynamic_pointer_cast<AracKalemi>(item);
            if (!arac) continue;
            totals.toplamOtv += arac->otvSonucu->uygulanacakOtv;
            totals.toplamKdv += arac->kdvSonucu->kdv;
            totals.genelToplam += arac->kdvSonucu->vergilerDahilToplam;
            std::cout
                << "  Arac kalemi " << arac->kalemId
                << ": matrah=" << arac->otvSonucu->otvMatrahi
                << " TL, OTV orani=%"
                << arac->otvSonucu->otvOrani * Decimal(100)
                << ", OTV=" << arac->otvSonucu->uygulanacakOtv
                << " TL, KDV=" << arac->kdvSonucu->kdv
                << " TL, toplam="
                << arac->kdvSonucu->vergilerDahilToplam << " TL\n";
        }
        std::cout
            << "Fatura " << fatura.faturaId
            << ": OTV=" << totals.toplamOtv
            << " TL, KDV=" << totals.toplamKdv
            << " TL, genel toplam=" << totals.genelToplam << " TL\n";
    }
}

// Dosyayi okur ve tum faturalari hesaplar; iki asamanin suresini olcer.
// Ayrintili cikti sure olcumunden sonra yazilir, olcume karismaz.
CalistirmaSonucu calistir(const std::string& inputPath, bool detay) {
    using Saat = std::chrono::steady_clock;
    const auto t0 = Saat::now();
    auto faturalar = faturalariOku(inputPath);
    const auto t1 = Saat::now();
    FaturaToplami genel;
    for (auto& fatura : faturalar) {
        const FaturaToplami totals = faturaHesapla(fatura);
        genel.toplamOtv += totals.toplamOtv;
        genel.toplamKdv += totals.toplamKdv;
        genel.genelToplam += totals.genelToplam;
    }
    const auto t2 = Saat::now();

    if (detay) detayYaz(faturalar);
    CalistirmaSonucu sonuc;
    sonuc.okumaSn = std::chrono::duration<double>(t1 - t0).count();
    sonuc.hesaplamaSn = std::chrono::duration<double>(t2 - t1).count();
    sonuc.faturaSayisi = faturalar.size();
    sonuc.toplam = genel;
    return sonuc;
}

void satirYaz(const std::string& etiket, double okuma, double hesaplama, double toplam) {
    std::cout << std::left << std::setw(12) << etiket << std::right
              << std::setw(12) << okuma << std::setw(16) << hesaplama
              << std::setw(13) << toplam << '\n';
}

int main(int argc, char* argv[]) {
    std::locale::global(std::locale::classic());
    std::string inputPath = "faturalar.csv";
    bool detay = false;
    int tekrar = 3;

    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        if (argument == "--girdi") {
            if (i + 1 >= argc) {
                std::cerr << "Hata: --girdi icin dosya yolu gerekli\n";
                return 2;
            }
            inputPath = argv[++i];
        } else if (argument == "--detay") {
            detay = true;
        } else if (argument == "--tekrar") {
            if (i + 1 >= argc) {
                std::cerr << "Hata: --tekrar icin sayi gerekli\n";
                return 2;
            }
            try {
                tekrar = tamsayiOku(argv[++i], "--tekrar");
            } catch (const std::exception& error) {
                std::cerr << "Hata: " << error.what() << '\n';
                return 2;
            }
            if (tekrar < 1) {
                std::cerr << "Hata: --tekrar en az 1 olmalidir\n";
                return 2;
            }
        } else if (argument == "--yardim" || argument == "--help") {
            std::cout
                << "Kullanim: fatura_hesaplayici.exe "
                   "[--girdi faturalar.csv] [--detay] [--tekrar 3]\n";
            return 0;
        } else {
            std::cerr << "Hata: Bilinmeyen secenek: " << argument << '\n';
            return 2;
        }
    }

    std::vector<CalistirmaSonucu> sonuclar;
    try {
        for (int i = 0; i < tekrar; ++i) {
            sonuclar.push_back(calistir(inputPath, detay && i == 0));
        }
    } catch (const std::exception& error) {
        std::cerr << "Hata: " << error.what() << '\n';
        return 2;
    }

    std::cout << std::fixed << std::setprecision(3);
    std::cout << std::left << std::setw(12) << "Calistirma" << std::right
              << std::setw(12) << "Okuma (sn)" << std::setw(16) << "Hesaplama (sn)"
              << std::setw(13) << "Toplam (sn)" << '\n';
    double okuma = 0, hesaplama = 0, toplam = 0;
    double minOkuma = sonuclar[0].okumaSn, minHesaplama = sonuclar[0].hesaplamaSn,
           minToplam = sonuclar[0].toplamSn();
    double maxOkuma = minOkuma, maxHesaplama = minHesaplama, maxToplam = minToplam;
    for (std::size_t i = 0; i < sonuclar.size(); ++i) {
        const auto& s = sonuclar[i];
        satirYaz(std::to_string(i + 1), s.okumaSn, s.hesaplamaSn, s.toplamSn());
        okuma += s.okumaSn;
        hesaplama += s.hesaplamaSn;
        toplam += s.toplamSn();
        minOkuma = std::min(minOkuma, s.okumaSn);
        minHesaplama = std::min(minHesaplama, s.hesaplamaSn);
        minToplam = std::min(minToplam, s.toplamSn());
        maxOkuma = std::max(maxOkuma, s.okumaSn);
        maxHesaplama = std::max(maxHesaplama, s.hesaplamaSn);
        maxToplam = std::max(maxToplam, s.toplamSn());
    }
    const double n = static_cast<double>(sonuclar.size());
    satirYaz("Ortalama", okuma / n, hesaplama / n, toplam / n);
    satirYaz("En kisa", minOkuma, minHesaplama, minToplam);
    satirYaz("En uzun", maxOkuma, maxHesaplama, maxToplam);

    bool ayni = true;
    for (const auto& s : sonuclar) ayni = ayni && s.ayniSonuc(sonuclar[0]);
    std::cout << "Sonuclar " << sonuclar.size() << " calistirmada ayni: "
              << (ayni ? "EVET" : "HAYIR") << '\n';
    const auto& ilk = sonuclar[0];
    std::cout << ilk.faturaSayisi << " fatura hesaplandi. OTV="
              << ilk.toplam.toplamOtv << " TL, KDV=" << ilk.toplam.toplamKdv
              << " TL, genel toplam=" << ilk.toplam.genelToplam << " TL\n";
    return ayni ? 0 : 1;
}
