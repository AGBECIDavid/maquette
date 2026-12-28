#include "gpssource.h"
#include "vehiclelink.h"

#include <QCoreApplication>
#include <QGuiApplication>
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
#include <QPermissions>
#endif

PositionSource::PositionSource(QObject *data, QObject *parent)
    : QObject(parent), m_data(data)
{
    m_silence.setSingleShot(true);
    m_silence.setInterval(kSilenceMs);
    connect(&m_silence, &QTimer::timeout, this, &PositionSource::lose);

    // Localisation coupée dans les réglages, puis rallumée : on réessaie.
    // Seulement après une vraie erreur — relancer un récepteur qui cherche ses
    // satellites lui ferait tout recommencer.
    m_retry.setSingleShot(true);
    m_retry.setInterval(5000);
    connect(&m_retry, &QTimer::timeout, this, &PositionSource::listen);
}

void PositionSource::start()
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0) && QT_CONFIG(permissions)
    QLocationPermission precise;
    precise.setAccuracy(QLocationPermission::Precise);
    precise.setAvailability(QLocationPermission::WhenInUse);
    if (qApp->checkPermission(precise) == Qt::PermissionStatus::Granted) {
        listen();
        return;
    }
    qApp->requestPermission(precise, this, [this, precise](const QPermission &p) {
        if (p.status() == Qt::PermissionStatus::Granted) {
            listen();
            return;
        }
        qWarning("GPS refusé : la carte restera en « recherche GPS ». "
                 "Réglages Android → Applications → AGOOJIYE → Autorisations.");
        // Accordée plus tard dans les réglages : on le voit au retour dans
        // l'application, sans la relancer ni reposer la question.
        connect(qGuiApp, &QGuiApplication::applicationStateChanged, this,
                [this, precise](Qt::ApplicationState s) {
            if (s == Qt::ApplicationActive && !m_source
                    && qApp->checkPermission(precise) == Qt::PermissionStatus::Granted)
                listen();
        });
    });
#else
    listen();
#endif
}

void PositionSource::listen()
{
    if (!m_source) {
        m_source = QGeoPositionInfoSource::createDefaultSource(this);
        if (!m_source) {
            qWarning("Aucun GPS sur cet appareil.");
            return;
        }
        m_source->setPreferredPositioningMethods(
            QGeoPositionInfoSource::SatellitePositioningMethods);
        m_source->setUpdateInterval(1000);
        connect(m_source, &QGeoPositionInfoSource::positionUpdated, this, &PositionSource::apply);
        connect(m_source, &QGeoPositionInfoSource::errorOccurred, this,
                [this](QGeoPositionInfoSource::Error e) {
            // « Pas de position à temps » n'est pas une panne : il cherche.
            if (e == QGeoPositionInfoSource::NoError
                    || e == QGeoPositionInfoSource::UpdateTimeoutError)
                return;
            lose();
            m_retry.start();
        });
    }
    m_source->stopUpdates();
    m_source->startUpdates();
}

void PositionSource::apply(const QGeoPositionInfo &info)
{
    if (!info.isValid())
        return;
    if (info.hasAttribute(QGeoPositionInfo::HorizontalAccuracy)
            && info.attribute(QGeoPositionInfo::HorizontalAccuracy) > kMaxErrorMeters)
        return;
    const auto value = [&info](QGeoPositionInfo::Attribute a) {
        return info.hasAttribute(a) ? info.attribute(a) : qQNaN();
    };
    if (Position::write(m_data, info.coordinate().latitude(), info.coordinate().longitude(),
                        value(QGeoPositionInfo::GroundSpeed), value(QGeoPositionInfo::Direction)))
        m_silence.start();
}

void PositionSource::lose()
{
    Position::lose(m_data);
}
