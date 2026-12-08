// DecisionModel.h — piccolo modello di decisione locale (T-Decision su llama-server, solo CPU).
// Non scrive testo: sceglie tra due risposte. Serve a due cose:
//   1) autorizzare un'azione sulla radio o sul log solo se l'utente l'ha ordinata;
//   2) capire, col microfono sempre acceso, se la frase è rivolta a Decodius.
// Attivo solo se esiste decodius_decision.txt (server=, model=, porta=, registro=si).
#pragma once
#include <QObject>
#include <QNetworkAccessManager>
#include <QJsonObject>
#include <QString>
#include <functional>

class QProcess;

class DecisionModel : public QObject {
    Q_OBJECT
public:
    enum class Verdict { Allowed, Denied, Unavailable };

    explicit DecisionModel(QObject* parent = nullptr);
    ~DecisionModel() override;

    bool start(const QString& configPath);   // false = non configurato
    bool isConfigured() const { return m_configured; }
    bool isReady() const { return m_ready; }

    // L'utente ha ordinato di agire? Se il modello non risponde: Unavailable (non si agisce).
    void authorize(const QString& phrase, const QString& previousReply, bool transmits,
                   std::function<void(Verdict)> done);
    // La frase è per Decodius? Se il modello non risponde: sì (come prima).
    void addressed(const QString& phrase, std::function<void(bool)> done);

    // Risposta breve di conferma ("sì, fallo") a una domanda appena fatta.
    static bool isShortYes(const QString& phrase);
    // Azioni che FERMANO la trasmissione: passano sempre, senza controllo.
    static bool isStopAction(const QString& tool, const QJsonObject& args);
    // Azioni che possono mandare in trasmissione.
    static bool isTransmitAction(const QString& tool, const QJsonObject& args);

private:
    void poll(int attempt);
    void ask(const QByteArray& body, std::function<void(bool ok, double yes)> done);
    void note(const QString& line);

    QNetworkAccessManager m_net;
    QProcess* m_proc = nullptr;
    void* m_job = nullptr;      // Windows: il server muore insieme a Decodius, anche dopo un crash
    int  m_port = 5074;
    bool m_configured = false;
    bool m_ready = false;
    bool m_log = false;
};
