#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QVariant>

class QTcpServer;
class QTcpSocket;

// =============================================================================
//  La prise du véhicule.
// =============================================================================
//
// Le calculateur de la navette (ou la passerelle CAN qui le lit) se connecte
// à la tablette en TCP, sur 127.0.0.1, et envoie une ligne JSON par trame :
//
//     {"speed": 23.5, "batteryLevel": 78, "driveGear": "D"}
//     {"openings": {"Capot": true}, "hvFaults": {"bms": false}}
//     {"quality": {"speed": "MISSING"}}
//
// Chaque ligne reçoit une réponse : « ok » ou « erreur|raison ». Une trame
// refusée ne change rien — même pas les champs valides qu'elle contenait.
//
// Dans l'autre sens, quand le conducteur demande quelque chose à l'écran ou à
// la voix (phares, essuie-glaces, mode de conduite…), la tablette envoie :
//
//     {"commande": {"headlights": "on"}}
//
// C'est une *demande* : ce que le véhicule fait vraiment revient par une
// trame, et c'est elle qui s'affiche.
//
// Sans trame depuis kSilenceMs, la liaison est déclarée perdue : l'interface
// repasse en « - - ». Elle ne garde jamais une valeur périmée à l'écran.
//
// Seuls les champs de la liste blanche sont acceptés, avec leur type et leurs
// bornes : un client ne peut écrire ni les valeurs dérivées (alertes,
// autonomie), ni l'état de l'interface. Écoute sur la boucle locale
// seulement : rien n'arrive du réseau.
class VehicleLink : public QObject
{
    Q_OBJECT
public:
    static constexpr quint16 kDefaultPort = 7700;
    static constexpr int kSilenceMs = 2000;
    static constexpr int kMaxLine = 64 * 1024;

    // `data` : le singleton VehicleData.
    VehicleLink(QObject *data, quint16 port, QObject *parent = nullptr);
    bool listening() const;
    quint16 port() const { return m_port; }

    // Applique une trame. Rend une chaîne vide si elle est acceptée, sinon la
    // raison du refus. Public pour les tests.
    QString apply(const QByteArray &line);

private:
    void onNewConnection();
    void onReadyRead();
    void onDisconnected();
    void checkSilence();
    void watchCommands();
    void setLinkState(const QString &s);
    void send(const QJsonObject &o);
    QString check(const QString &key, const QJsonValue &v, QVariant *out) const;

    QObject *m_data;
    quint16 m_port;
    QTcpServer *m_server = nullptr;
    QPointer<QTcpSocket> m_client;
    QByteArray m_buffer;
    QElapsedTimer m_lastFrame;
    bool m_everReceived = false;
    QTimer m_silence;
    QTimer m_commands;
    // Dernier état connu des commandes, pour voir ce qui change à l'écran.
    QHash<QString, QVariant> m_commanded;
    bool m_applying = false;
};

// Écriture d'une position dans VehicleData. Un seul endroit, pour que gpsd
// (Linux) et le GPS d'Android suivent exactement les mêmes règles.
namespace Position {
// Vitesse en m/s, cap en degrés ; NaN si inconnus. Faux si la position n'en
// est pas une (rien n'est écrit).
bool write(QObject *data, double latitude, double longitude, double speed, double track);
void lose(QObject *data);
}

// =============================================================================
//  Le GPS, par gpsd.
// =============================================================================
//
// gpsd lit le récepteur (USB, série, ou le GNSS intégré à la tablette) et
// sert la position en JSON sur 127.0.0.1:2947. On s'y abonne, et on écrit
// latitude, longitude, cap, `gpsFix` et `gpsSpeed` dans VehicleData. gpsd
// absent ou muet : `gpsFix` faux, la navigation dit « recherche GPS ». On
// réessaie toutes les quelques secondes — gpsd peut démarrer après nous.
class GpsdClient : public QObject
{
    Q_OBJECT
public:
    static constexpr quint16 kDefaultPort = 2947;
    static constexpr int kSilenceMs = 5000;

    GpsdClient(QObject *data, quint16 port, QObject *parent = nullptr);
    void applyLine(const QByteArray &line);

private:
    void connectNow();
    void onReadyRead();
    void lose();

    QObject *m_data;
    quint16 m_port;
    QTcpSocket *m_socket;
    QByteArray m_buffer;
    QTimer m_retry;
    QTimer m_silence;
};
