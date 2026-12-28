#pragma once

#include <QGeoPositionInfoSource>
#include <QObject>
#include <QTimer>

// =============================================================================
//  Le GPS du système (Android).
// =============================================================================
//
// Sous Linux, la position vient de gpsd (GpsdClient). Android n'a pas gpsd :
// c'est le système qui tient le récepteur, et l'application lui demande la
// position, avec l'accord de l'utilisateur. Cette classe fait la même chose
// que GpsdClient par un autre chemin, et écrit les mêmes champs de VehicleData
// (Position::write) : ni la navigation ni les écrans ne voient la différence.
//
// Satellites seulement. Android sait aussi estimer une position par les
// antennes et le Wi-Fi, à quelques centaines de mètres près : sur la carte
// d'une zone industrielle, ce serait placer la navette dans la mauvaise rue.
class PositionSource : public QObject
{
    Q_OBJECT
public:
    static constexpr int kSilenceMs = 10000;
    // Au-delà, le récepteur lui-même dit qu'il ne sait pas où il est.
    static constexpr double kMaxErrorMeters = 100;

    explicit PositionSource(QObject *data, QObject *parent = nullptr);

    // Demande l'autorisation si besoin, puis écoute.
    void start();
    // Une position reçue. Public pour les tests.
    void apply(const QGeoPositionInfo &info);

private:
    void listen();
    void lose();

    QObject *m_data;
    QGeoPositionInfoSource *m_source = nullptr;
    QTimer m_silence;
    QTimer m_retry;
};
