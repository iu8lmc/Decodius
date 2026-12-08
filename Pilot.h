// Pilot.h — regole fisse del pilota automatico (nessun modello: si possono leggere e provare).
//   1) mai le stazioni già lavorate;  2) prima i paesi nuovi;  3) poi il segnale più forte.
#pragma once
#include <QHash>
#include <QJsonArray>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTime>

namespace Pilot {

// Prefisso -> paese DXCC, dal file cty.dat usato da Decodium/WSJT-X.
class Cty {
public:
    bool load(const QString& path);
    QString entity(const QString& call) const;   // vuoto = sconosciuto
private:
    QHash<QString, QString> m_prefix, m_exact;
};

struct Worked {
    QSet<QString> calls;       // nominativi base
    QSet<QString> entities;    // paesi già lavorati
};

struct Choice {
    QString call, grid, entity;
    int snr = 0;
    bool newEntity = false;
    bool valid() const { return !call.isEmpty(); }
};

QString baseCall(const QString& call);   // "F/IU8LMC/P" -> "IU8LMC"
Worked readLogs(const QStringList& adifPaths, const Cty& cty);

// Sceglie tra i CQ ascoltati negli ultimi 45 secondi. `skip` = già chiamate di recente.
Choice choose(const QJsonArray& decodes, const Worked& worked, const Cty& cty,
              const QSet<QString>& skip, const QTime& nowUtc);

}
