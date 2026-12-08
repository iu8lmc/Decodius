// DecisionModel.cpp — vedi DecisionModel.h
#include "DecisionModel.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

DecisionModel::DecisionModel(QObject* parent) : QObject(parent) {}

DecisionModel::~DecisionModel() {
    if (m_proc && m_proc->state() != QProcess::NotRunning) {
        m_proc->kill();
        m_proc->waitForFinished(2000);
    }
#ifdef Q_OS_WIN
    if (m_job) CloseHandle(static_cast<HANDLE>(m_job));
#endif
}

bool DecisionModel::start(const QString& configPath) {
    QFile f(configPath);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return false;
    QString server, model;
    const QStringList lines = QString::fromUtf8(f.readAll()).remove(QChar(0xFEFF)).split('\n');
    for (const QString& raw : lines) {
        const QString l = raw.trimmed();
        if (l.startsWith(QLatin1String("server="))) server = l.mid(7).trimmed();
        else if (l.startsWith(QLatin1String("model="))) model = l.mid(6).trimmed();
        else if (l.startsWith(QLatin1String("porta="))) m_port = l.mid(6).toInt();
        else if (l.startsWith(QLatin1String("registro="))) m_log = l.mid(9).trimmed() == QLatin1String("si");
    }
    // Configurato = i controlli sono obbligatori, anche se poi il server non parte.
    m_configured = true;

    if (QFileInfo::exists(server) && QFileInfo::exists(model)) {
        m_proc = new QProcess(this);
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("CUDA_VISIBLE_DEVICES"), QStringLiteral("-1"));   // la GPU è di Spartacus
        m_proc->setProcessEnvironment(env);
        m_proc->setStandardOutputFile(QProcess::nullDevice());
        m_proc->setStandardErrorFile(QProcess::nullDevice());
        m_proc->start(server, {QStringLiteral("-m"), model, QStringLiteral("--host"), QStringLiteral("127.0.0.1"),
                               QStringLiteral("--port"), QString::number(m_port),
                               QStringLiteral("-ngl"), QStringLiteral("0"), QStringLiteral("--device"), QStringLiteral("none"),
                               QStringLiteral("-t"), QStringLiteral("8"), QStringLiteral("-c"), QStringLiteral("4096"),
                               QStringLiteral("-b"), QStringLiteral("4096"), QStringLiteral("-ub"), QStringLiteral("4096")});
#ifdef Q_OS_WIN
        if (m_proc->waitForStarted(3000)) {
            HANDLE job = CreateJobObjectW(nullptr, nullptr);
            JOBOBJECT_EXTENDED_LIMIT_INFORMATION info{};
            info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
            SetInformationJobObject(job, JobObjectExtendedLimitInformation, &info, sizeof(info));
            if (HANDLE p = OpenProcess(PROCESS_SET_QUOTA | PROCESS_TERMINATE, FALSE, DWORD(m_proc->processId()))) {
                AssignProcessToJobObject(job, p);
                CloseHandle(p);
            }
            m_job = job;
        }
#endif
    }
    poll(0);
    return true;
}

void DecisionModel::poll(int attempt) {
    QNetworkReply* r = m_net.get(QNetworkRequest(QUrl(QStringLiteral("http://127.0.0.1:%1/health").arg(m_port))));
    QTimer::singleShot(2000, r, [r]() { if (r->isRunning()) r->abort(); });
    connect(r, &QNetworkReply::finished, this, [this, r, attempt]() {
        const bool ok = r->error() == QNetworkReply::NoError;
        r->deleteLater();
        if (ok) { m_ready = true; note(QStringLiteral("modello pronto")); return; }
        if (attempt < 90) QTimer::singleShot(1000, this, [this, attempt]() { poll(attempt + 1); });
        else note(QStringLiteral("modello non disponibile"));
    });
}

void DecisionModel::note(const QString& line) {
    if (!m_log) return;
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    QDir().mkpath(dir);
    QFile lg(dir + QStringLiteral("/decodius_decision.log"));
    if (lg.open(QIODevice::Append | QIODevice::Text))
        lg.write((QDateTime::currentDateTime().toString(Qt::ISODate) + QStringLiteral("  ") + line + '\n').toUtf8());
}

static QByteArray question(const QJsonObject& state, const QString& instructions,
                           const QString& noText, const QString& yesText) {
    const QJsonObject q{{"type", "choice"}, {"instructions", instructions},
                        {"criteria", QJsonObject{{"no", noText}, {"si", yesText}}}};
    return QJsonDocument(QJsonObject{{"state", state}, {"questions", QJsonObject{{"q", q}}}})
        .toJson(QJsonDocument::Compact);
}

void DecisionModel::ask(const QByteArray& body, std::function<void(bool, double)> done) {
    if (!m_ready) { done(false, 0.0); return; }
    QNetworkRequest req(QUrl(QStringLiteral("http://127.0.0.1:%1/v1/systemone").arg(m_port)));
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    QNetworkReply* r = m_net.post(req, body);
    QTimer::singleShot(6000, r, [r]() { if (r->isRunning()) r->abort(); });
    connect(r, &QNetworkReply::finished, this, [r, done]() {
        r->deleteLater();
        if (r->error() != QNetworkReply::NoError) { done(false, 0.0); return; }
        const QJsonValue p = QJsonDocument::fromJson(r->readAll()).object().value("answers").toObject()
                                 .value("q").toObject().value("probabilities").toObject().value("si");
        done(p.isDouble(), p.toDouble());
    });
}

static QStringList wordsOf(const QString& s) {
    static const QRegularExpression sep(QStringLiteral("[^\\p{L}\\p{N}]+"));
    return s.toLower().split(sep, Qt::SkipEmptyParts);
}

bool DecisionModel::isShortYes(const QString& phrase) {
    static const QStringList yes{QStringLiteral("sì"), QStringLiteral("si"), QStringLiteral("vai"),
        QStringLiteral("ok"), QStringLiteral("okay"), QStringLiteral("certo"), QStringLiteral("fallo"),
        QStringLiteral("confermo"), QStringLiteral("dai"), QStringLiteral("procedi"), QStringLiteral("esatto")};
    const QStringList w = wordsOf(phrase);
    return !w.isEmpty() && w.size() <= 5 && yes.contains(w.first());
}

void DecisionModel::authorize(const QString& phrase, const QString& previousReply, bool transmits,
                              std::function<void(Verdict)> done) {
    // Prima le regole certe, dove il modello nelle prove ha sbagliato: divieti e domande.
    static const QStringList asking{QStringLiteral("come"), QStringLiteral("cosa"), QStringLiteral("chi"),
        QStringLiteral("che"), QStringLiteral("perché"), QStringLiteral("perche"), QStringLiteral("quando"),
        QStringLiteral("quanto"), QStringLiteral("quanti"), QStringLiteral("quanta"), QStringLiteral("quale"),
        QStringLiteral("quali"), QStringLiteral("dove"), QStringLiteral("se"), QStringLiteral("spiegami")};
    const QStringList w = wordsOf(phrase);
    const bool confirming = isShortYes(phrase) && previousReply.trimmed().endsWith('?');
    // Per trasmettere la frase (o la domanda appena confermata) deve anche nominarlo.
    static const QRegularExpression txWords(QStringLiteral(
        "chiam|rispond|trasm|\\bcq\\b|\\btx\\b|\\bcw\\b|morse|lavor|aggancia|buttati|manda|collega|pilota"),
        QRegularExpression::CaseInsensitiveOption);

    QString why;
    if (w.isEmpty()) why = QStringLiteral("frase vuota");
    else if (w.contains(QStringLiteral("non")) || w.first() == QStringLiteral("no")) why = QStringLiteral("divieto");
    else if (asking.contains(w.first()) || phrase.toLower().startsWith(QStringLiteral("mi conviene")))
        why = QStringLiteral("domanda");
    else if (transmits && !txWords.match(confirming ? previousReply + ' ' + phrase : phrase).hasMatch())
        why = QStringLiteral("non nomina la trasmissione");
    if (!why.isEmpty()) {
        note(QStringLiteral("azione NEGATA (%1): %2").arg(why, phrase));
        done(Verdict::Denied);
        return;
    }

    const QByteArray body = confirming
        ? question(QJsonObject{{"domanda_assistente", previousReply.right(300)}, {"risposta_utente", phrase}},
                   QStringLiteral("L'assistente ha fatto una domanda e l'utente ha risposto. "
                                  "L'utente ha autorizzato un'azione sulla radio o sul log?"),
                   QStringLiteral("ha rifiutato, rimandato, oppure la domanda non proponeva un'azione"),
                   QStringLiteral("ha confermato l'azione proposta"))
        : question(QJsonObject{{"frase", phrase}},
                   QStringLiteral("Con questa frase l'utente ordina di fare subito qualcosa sulla radio o nel log?"),
                   QStringLiteral("e' una domanda, un racconto, oppure dice di non farlo"),
                   QStringLiteral("e' un ordine da eseguire adesso"));
    ask(body, [this, phrase, done](bool ok, double yes) {
        const Verdict v = !ok ? Verdict::Unavailable : (yes > 0.5 ? Verdict::Allowed : Verdict::Denied);
        note(QStringLiteral("azione %1 (%2): %3")
             .arg(v == Verdict::Allowed ? QStringLiteral("permessa") : v == Verdict::Denied
                  ? QStringLiteral("NEGATA") : QStringLiteral("BLOCCATA, modello assente"))
             .arg(yes, 0, 'f', 2).arg(phrase));
        done(v);
    });
}

void DecisionModel::addressed(const QString& phrase, std::function<void(bool)> done) {
    const QByteArray body = question(QJsonObject{{"frase", phrase}},
        QStringLiteral("Il microfono e' sempre acceso. La frase e' rivolta all'assistente della stazione radio?"),
        QStringLiteral("conversazione tra persone nella stanza o al telefono"),
        QStringLiteral("ordine o domanda per l'assistente radio"));
    ask(body, [this, phrase, done](bool ok, double yes) {
        const bool forMe = !ok || yes > 0.5;
        note(QStringLiteral("%1 (%2): %3").arg(forMe ? QStringLiteral("per me") : QStringLiteral("IGNORATA"))
             .arg(yes, 0, 'f', 2).arg(phrase));
        done(forMe);
    });
}

static bool boolArg(const QJsonValue& v) {
    if (v.isBool()) return v.toBool();
    const QString s = v.toString().toLower();
    return s == QStringLiteral("true") || s == QStringLiteral("1") || s == QStringLiteral("on");
}

bool DecisionModel::isStopAction(const QString& tool, const QJsonObject& args) {
    if (tool != QLatin1String("decodium_comando")) return false;
    const QString c = args.value("comando").toString().toLower().trimmed();
    return c == QLatin1String("tx_off")
        || ((c == QLatin1String("autocq") || c == QLatin1String("autospot") || c == QLatin1String("quickqso"))
            && !boolArg(args.value("attivo")));
}

bool DecisionModel::isTransmitAction(const QString& tool, const QJsonObject& args) {
    if (tool != QLatin1String("decodium_comando")) return false;
    const QString c = args.value("comando").toString().toLower().trimmed();
    return c == QLatin1String("tx_on") || c == QLatin1String("cw") || c == QLatin1String("rispondi")
        || (c == QLatin1String("autocq") && boolArg(args.value("attivo")));
}
