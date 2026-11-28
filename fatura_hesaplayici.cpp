// C++17 counterpart of fatura_hesaplayici.py.
// Build: g++ -std=c++17 -O2 -Wall -Wextra -pedantic fatura_hesaplayici.cpp -o fatura_hesaplayici.exe
// Run:   fatura_hesaplayici.exe --girdi faturalar.csv --detay

#include <algorithm>
#include <cmath>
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
#include <vector>

using Decimal = long double;

constexpr Decimal KURUMSAL_ISKONTO_ORANI = 0.05L;
constexpr Decimal BIREYSEL_ISKONTO_ORANI = 0.00L;
constexpr Decimal TAKSITLI_VADE_FARKI = 0.10L;
constexpr Decimal PESIN_VADE_FARKI = 0.00L;
constexpr Decimal KDV_ORANI = 0.20L;
constexpr Decimal ASGARI_MAKTU_OTV = 100000.0L;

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
        return static_cast<Decimal>(miktar) * vergisizBirimFiyat;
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
        return static_cast<Decimal>(miktar) * vergisizBirimFiyat;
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
        return brutBedel * (1.0L - iskontoOrani);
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
            if (matrah <= 650000.0L) return 0.70L;
            if (matrah <= 900000.0L) return 0.75L;
            if (matrah <= 1100000.0L) return 0.80L;
            return 0.90L;
        }
        if (cc <= 1600) {
            if (matrah <= 850000.0L) return 0.75L;
            if (matrah <= 1100000.0L) return 0.80L;
            if (matrah <= 1650000.0L) return 0.90L;
            return 1.00L;
        }
        if (cc <= 2000) {
            return matrah <= 1650000.0L ? 1.50L : 1.70L;
        }
        return 2.20L;
    }
};

class HibritTarife final : public OtvTarifesi {
public:
    Decimal oranBul(const AracKalemi& arac, Decimal matrah) const override {
        if (!arac.motorSilindirHacmiCc) {
            throw std::invalid_argument("Silindir hacmi eksik");
        }
        if (*arac.motorSilindirHacmiCc <= 1800) {
            return matrah <= 1250000.0L ? 0.70L : 0.80L;
        }
        return matrah <= 1650000.0L ? 1.50L : 1.70L;
    }
};

class SarjEdilebilirHibritTarife final : public OtvTarifesi {
public:
    Decimal oranBul(const AracKalemi& arac, Decimal matrah) const override {
        if (!arac.motorSilindirHacmiCc) {
            throw std::invalid_argument("Silindir hacmi eksik");
        }
        if (*arac.motorSilindirHacmiCc <= 1600) {
            return matrah <= 1350000.0L ? 0.45L : 0.75L;
        }
        return 0.85L;
    }
};

class ElektrikliTarife final : public OtvTarifesi {
public:
    Decimal oranBul(const AracKalemi& arac, Decimal matrah) const override {
        if (!arac.elektrikMotorGucuKw) {
            throw std::invalid_argument("Elektrik motor gucu eksik");
        }
        if (*arac.elektrikMotorGucuKw <= 160.0L) {
            return matrah <= 1650000.0L ? 0.25L : 0.55L;
        }
        return matrah <= 1650000.0L ? 0.65L : 0.75L;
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
                arac.co2EmisyonuGKm && *arac.co2EmisyonuGKm < 25.0L &&
                arac.elektrikliMenzilKm && *arac.elektrikliMenzilKm >= 70;
            if (ozelPhev && cc) {
                if (*cc <= 1600 || (*cc <= 1800 && matrah <= 1350000.0L)) {
                    return std::make_unique<SarjEdilebilirHibritTarife>();
                }
            }
        }

        if (cc && kw) {
            if (*cc > 1600 && *cc <= 1800 && *kw > 50.0L) {
                return std::make_unique<HibritTarife>();
            }
            if (*cc > 2000 && *cc <= 2500 && *kw > 100.0L) {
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
        const Decimal uygulanacakOtv = std::max(nispiOtv, ASGARI_MAKTU_OTV);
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
    Decimal toplamOtv = 0.0L;
    Decimal toplamKdv = 0.0L;
    Decimal genelToplam = 0.0L;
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
    std::size_t used = 0;
    Decimal parsed = 0.0L;
    try {
        parsed = std::stold(value, &used);
    } catch (const std::exception&) {
        throw std::runtime_error("'" + fieldName + "' sayi olmali");
    }
    if (used != value.size() || !std::isfinite(parsed)) {
        throw std::runtime_error("'" + fieldName + "' sonlu bir sayi olmali");
    }
    return parsed;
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
    if (arac.vergisizBirimFiyat < 0.0L) {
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
        if (!arac.elektrikMotorGucuKw || *arac.elektrikMotorGucuKw <= 0.0L) {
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
        if (*arac.co2EmisyonuGKm < 0.0L || *arac.elektrikliMenzilKm < 0) {
            throw std::runtime_error("PHEV teknik degerleri negatif olamaz");
        }
    } else if (arac.co2EmisyonuGKm || arac.elektrikliMenzilKm) {
        throw std::runtime_error("CO2 ve menzil yalnizca PHEV icin kullanilir");
    }

    for (const auto& ek : arac.ekHizmetler) {
        if (ek->miktar <= 0 || ek->vergisizBirimFiyat < 0.0L) {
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

    if (fatura.ekIskontoOrani < 0.0L || fatura.ekIskontoOrani > 1.0L) {
        throw std::runtime_error(
            "faturaId=" + std::to_string(fatura.faturaId) +
            ": Ek iskonto 0 ile 1 arasinda olmali"
        );
    }
    const Decimal musteriIskontosu =
        fatura.musteriTuru == MusteriTuru::KURUMSAL
            ? KURUMSAL_ISKONTO_ORANI
            : BIREYSEL_ISKONTO_ORANI;
    if (musteriIskontosu + fatura.ekIskontoOrani > 1.0L) {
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
            if (birimFiyat < 0.0L) {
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

    std::vector<Fatura> result;
    result.reserve(faturalar.size());
    for (auto& pair : faturalar) {
        faturaDogrula(pair.second);
        result.push_back(std::move(pair.second));
    }
    return result;
}

int main(int argc, char* argv[]) {
    std::locale::global(std::locale::classic());
    std::string inputPath = "faturalar.csv";
    bool detay = false;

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
        } else if (argument == "--yardim" || argument == "--help") {
            std::cout
                << "Kullanim: fatura_hesaplayici.exe "
                   "[--girdi faturalar.csv] [--detay]\n";
            return 0;
        } else {
            std::cerr << "Hata: Bilinmeyen secenek: " << argument << '\n';
            return 2;
        }
    }

    try {
        auto faturalar = faturalariOku(inputPath);
        FaturaToplami genel;
        std::cout << std::fixed << std::setprecision(2);
        for (auto& fatura : faturalar) {
            const FaturaToplami totals = faturaHesapla(fatura);
            genel.toplamOtv += totals.toplamOtv;
            genel.toplamKdv += totals.toplamKdv;
            genel.genelToplam += totals.genelToplam;

            if (detay) {
                for (const auto& item : fatura.kalemler) {
                    const auto arac = std::dynamic_pointer_cast<AracKalemi>(item);
                    if (!arac) continue;
                    std::cout
                        << "  Arac kalemi " << arac->kalemId
                        << ": matrah=" << arac->otvSonucu->otvMatrahi
                        << " TL, OTV orani=%"
                        << arac->otvSonucu->otvOrani * 100.0L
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
        std::cout
            << faturalar.size() << " fatura hesaplandi. OTV="
            << genel.toplamOtv << " TL, KDV=" << genel.toplamKdv
            << " TL, genel toplam=" << genel.genelToplam << " TL\n";
    } catch (const std::exception& error) {
        std::cerr << "Hata: " << error.what() << '\n';
        return 2;
    }
    return 0;
}
