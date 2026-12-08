// Pilot.cpp — vedi Pilot.h
#include "Pilot.h"
#include <QFile>
#include <QJsonObject>
#include <QRegularExpression>

namespace Pilot {

bool Cty::load(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    // Un record per paese: "Nome: CQ: ITU: Cont: lat: lon: fuso: prefisso:  alias,alias;"
    const QStringList records = QString::fromUtf8(f.readAll()).split(';', Qt::SkipEmptyParts);
    static const QRegularExpression extra(QStringLiteral("\\([^)]*\\)|\\[[^\\]]*\\]|<[^>]*>|\\{[^}]*\\}|~[^~]*~"));
    for (const QString& rec : records) {
        const QStringList part = rec.split(':');
        if (part.size() < 9) continue;
        const QString name = part.at(0).trimmed();
        if (part.at(7).trimmed().startsWith('*')) continue;   // zone WAE: non sono paesi DXCC
        const QStringList aliases = part.at(8).split(',', Qt::SkipEmptyParts);
        for (QString a : aliases) {
            a = a.remove(extra).trimmed().toUpper();
            if (a.isEmpty()) continue;
            if (a.startsWith('=')) m_exact.insert(a.mid(1), name);
            else m_prefix.insert(a, name);
        }
    }
    return !m_prefix.isEmpty();
}

// Pezzo di un nominativo composto che decide il paese: "F/IU8LMC" -> "F", "IU8LMC/P" -> "IU8LMC".
static QString locating(const QString& call) {
    QStringList p = call.toUpper().split('/', Qt::SkipEmptyParts);
    static const QSet<QString> suffix{QStringLiteral("P"), QStringLiteral("M"), QStringLiteral("QRP"),
                                      QStringLiteral("A"), QStringLiteral("R")};
    while (p.size() > 1 && (suffix.contains(p.last()) || p.last().size() == 1)) p.removeLast();
    if (p.size() < 2) return p.value(0);
    return p.at(0).size() <= p.at(1).size() ? p.at(0) : p.at(1);
}

QString Cty::entity(const QString& call) const {
    const QString full = call.toUpper().trimmed();
    if (m_exact.contains(full)) return m_exact.value(full);
    const QString c = locating(full);
    for (int n = c.size(); n > 0; --n) {
        const auto it = m_prefix.constFind(c.left(n));
        if (it != m_prefix.constEnd()) return it.value();
    }
    return QString();
}

QString baseCall(const QString& call) {
    QString best;
    const QStringList p = call.toUpper().trimmed().split('/', Qt::SkipEmptyParts);
    for (const QString& s : p)
        if (s.size() > best.size()) best = s;
    return best;
}

Worked readLogs(const QStringList& adifPaths, const Cty& cty) {
    Worked w;
    static const QRegularExpression field(QStringLiteral("<call:(\\d+)(?::[^>]*)?>"),
                                          QRegularExpression::CaseInsensitiveOption);
    for (const QString& path : adifPaths) {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) continue;
        const QString text = QString::fromLatin1(f.readAll());
        auto it = field.globalMatch(text);
        while (it.hasNext()) {
            const auto m = it.next();
            const QString call = text.mid(m.capturedEnd(), m.captured(1).toInt()).trimmed().toUpper();
            if (call.isEmpty()) continue;
            w.calls.insert(baseCall(call));
            const QString e = cty.entity(call);
            if (!e.isEmpty()) w.entities.insert(e);
        }
    }
    return w;
}

Choice choose(const QJsonArray& decodes, const Worked& worked, const Cty& cty,
              const QSet<QString>& skip, const QTime& nowUtc) {
    Choice best;
    static const QRegularExpression grid(QStringLiteral("\\b([A-R]{2}[0-9]{2})$"));
    for (const QJsonValue& v : decodes) {
        const QJsonObject d = v.toObject();
        if (!d.value("isCQ").toBool() || d.value("isTx").toBool() || d.value("isMyCall").toBool()) continue;
        const QString call = d.value("dxCallsign").toString().toUpper().trimmed();
        if (call.size() < 3) continue;
        const QString base = baseCall(call);
        if (worked.calls.contains(base) || skip.contains(base)) continue;
        // Orario del decode "HHMMSS" (UTC): scarta i CQ vecchi.
        const QTime t = QTime::fromString(d.value("time").toString(), QStringLiteral("HHmmss"));
        if (!t.isValid()) continue;
        int age = t.secsTo(nowUtc);
        if (age < -43200) age += 86400;   // a cavallo della mezzanotte
        if (age < -5 || age > 45) continue;

        Choice c;
        c.call = call;
        c.entity = cty.entity(call);
        c.snr = d.value("db").isString() ? d.value("db").toString().toInt() : d.value("db").toInt();
        c.newEntity = !c.entity.isEmpty() && !worked.entities.contains(c.entity);
        const auto g = grid.match(d.value("message").toString().trimmed().toUpper());
        if (g.hasMatch()) c.grid = g.captured(1);
        if (!best.valid() || (c.newEntity && !best.newEntity)
            || (c.newEntity == best.newEntity && c.snr > best.snr))
            best = c;
    }
    return best;
}

}
