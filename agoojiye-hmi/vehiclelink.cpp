#include "vehiclelink.h"

#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QJSValue>
#include <QTcpServer>
#include <QTcpSocket>
#include <QtMath>
#include <cmath>

namespace {

// Ce que le véhicule a le droit d'écrire. Type : d réel, i entier, b booléen,
// s texte, e choix dans une liste. `command` : le conducteur peut aussi le
// demander depuis la tablette, et la demande part vers le véhicule.
struct Field {
    const char *name;
    char type;
    double lo, hi;
    const char *choices;
    bool command;
};

const Field kFields[] = {
    // identité
    { "vehicleName", 's', 0, 0, nullptr, false },
    { "vehicleModel", 's', 0, 0, nullptr, false },
    { "vin", 's', 0, 0, nullptr, false },
    { "softwareVersion", 's', 0, 0, nullptr, false },
    // propulsion
    { "speed", 'd', 0, 200, nullptr, false },
    { "batteryLevel", 'i', 0, 100, nullptr, false },
    { "consumption", 'd', 0, 100, nullptr, false },
    { "batteryCapacity", 'd', 0, 500, nullptr, false },
    { "rangeFullCharge", 'i', 0, 2000, nullptr, false },
    { "charging", 'b', 0, 0, nullptr, false },
    { "driveGear", 'e', 0, 0, "P|R|N|D", false },
    { "systemReady", 'b', 0, 0, nullptr, false },
    // pneus, températures, énergie
    { "tyreFrontLeft", 'd', 0, 10, nullptr, false },
    { "tyreFrontRight", 'd', 0, 10, nullptr, false },
    { "tyreRearLeft", 'd', 0, 10, nullptr, false },
    { "tyreRearRight", 'd', 0, 10, nullptr, false },
    { "tyreRecommended", 'd', 0, 10, nullptr, false },
    { "motorTemp", 'i', -50, 250, nullptr, false },
    { "batteryTemp", 'i', -50, 150, nullptr, false },
    { "cabinTemp", 'i', -50, 100, nullptr, false },
    { "outsideTemp", 'i', -60, 70, nullptr, false },
    { "power", 'd', -500, 500, nullptr, false },
    { "regenPower", 'd', 0, 500, nullptr, false },
    { "chargeStatus", 's', 0, 0, nullptr, false },
    { "chargeCycles", 'i', 0, 100000, nullptr, false },
    { "commissioningDate", 's', 0, 0, nullptr, false },
    // usure, entretien
    { "brakePadFront", 'i', 0, 100, nullptr, false },
    { "brakePadRear", 'i', 0, 100, nullptr, false },
    { "brakeFluid", 's', 0, 0, nullptr, false },
    { "washerFluid", 's', 0, 0, nullptr, false },
    { "lastInspection", 's', 0, 0, nullptr, false },
    { "odometer", 'i', 0, 10000000, nullptr, false },
    { "serviceDueIn", 'i', -1000000, 1000000, nullptr, false },
    { "serviceDueDate", 's', 0, 0, nullptr, false },
    { "faultPresent", 'b', 0, 0, nullptr, false },
    // réglementaire, témoins
    { "speedLimit", 'i', 0, 200, nullptr, false },
    { "cruiseSpeed", 'i', 0, 200, nullptr, false },
    { "seatbeltFastened", 'b', 0, 0, nullptr, false },
    { "parkingBrake", 'b', 0, 0, nullptr, false },
    { "lowLight", 'b', 0, 0, nullptr, false },
    { "nextStop", 's', 0, 0, nullptr, false },
    // commandes de bord : lues sur le bus, demandées depuis la tablette
    { "headlights", 'e', 0, 0, "off|auto|on", true },
    { "highBeam", 'b', 0, 0, nullptr, true },
    { "fogLights", 'b', 0, 0, nullptr, true },
    { "cabinLight", 'b', 0, 0, nullptr, true },
    { "wipers", 'e', 0, 0, "off|auto|intermittent|normal|fast", true },
    { "washing", 'b', 0, 0, nullptr, true },
    { "defog", 'b', 0, 0, nullptr, true },
    { "locked", 'b', 0, 0, nullptr, true },
    { "driveMode", 'e', 0, 0, "ECO|NORMAL|SPORT|COMFORT", true },
    { "turnSignal", 'e', 0, 0, "off|left|right|hazard", true },
    // position, si le véhicule a son propre GNSS (sinon : gpsd)
    { "latitude", 'd', -90, 90, nullptr, false },
    { "longitude", 'd', -180, 180, nullptr, false },
    { "heading", 'd', 0, 360, nullptr, false },
    { "gpsFix", 'b', 0, 0, nullptr, false },
};

const Field *field(const QString &name)
{
    for (const Field &f : kFields)
        if (name == QLatin1String(f.name))
            return &f;
    return nullptr;
}

constexpr int kMaxText = 200;
constexpr int kMaxItems = 50;

QVariant plain(const QVariant &v)
{
    if (v.metaType() == QMetaType::fromType<QJSValue>())
        return v.value<QJSValue>().toVariant();
    return v;
}

// Un tableau d'objets aux valeurs texte ou booléennes seulement, de taille
// bornée — tout ce que startupChecks et serviceHistory contiennent.
QString checkList(const QJsonValue &v, const QStringList &keys, QVariant *out)
{
    if (!v.isArray())
        return QStringLiteral("tableau attendu");
    const QJsonArray a = v.toArray();
    if (a.size() > kMaxItems)
        return QStringLiteral("trop d'éléments");
    for (const QJsonValue &e : a) {
        if (!e.isObject())
            return QStringLiteral("objets attendus");
        const QJsonObject o = e.toObject();
        for (auto it = o.begin(); it != o.end(); ++it) {
            if (!keys.contains(it.key()))
                return QStringLiteral("clé inconnue « %1 »").arg(it.key());
            if (!(it.value().isString() || it.value().isBool()))
                return QStringLiteral("valeur invalide pour « %1 »").arg(it.key());
            if (it.value().isString() && it.value().toString().size() > kMaxText)
                return QStringLiteral("texte trop long");
        }
    }
    *out = a.toVariantList();
    return {};
}

} // namespace

// =============================================================================

VehicleLink::VehicleLink(QObject *data, quint16 port, QObject *parent)
    : QObject(parent), m_data(data), m_port(port)
{
    m_server = new QTcpServer(this);
    // Boucle locale seulement : le véhicule parle à la tablette par un
    // processus qui tourne sur elle (passerelle CAN), jamais par le réseau.
    if (!m_server->listen(QHostAddress::LocalHost, port))
        qWarning("Liaison véhicule : port %u indisponible (%s)", port,
                 qPrintable(m_server->errorString()));
    connect(m_server, &QTcpServer::newConnection, this, &VehicleLink::onNewConnection);

    m_silence.setInterval(250);
    connect(&m_silence, &QTimer::timeout, this, &VehicleLink::checkSilence);
    m_silence.start();

    // Les demandes du conducteur : on compare l'état des commandes à ce que
    // le véhicule a dit en dernier. Un écart, c'est l'écran ou la voix qui a
    // changé quelque chose — on le transmet.
    for (const Field &f : kFields)
        if (f.command)
            m_commanded.insert(f.name, plain(m_data->property(f.name)));
    m_commanded.insert("openings", plain(m_data->property("openings")));
    m_commands.setInterval(100);
    connect(&m_commands, &QTimer::timeout, this, &VehicleLink::watchCommands);
    m_commands.start();
}

bool VehicleLink::listening() const
{
    return m_server->isListening();
}

void VehicleLink::onNewConnection()
{
    while (QTcpSocket *s = m_server->nextPendingConnection()) {
        // Un seul émetteur à la fois : deux sources qui écrivent la vitesse
        // chacune leur tour, c'est un compteur qui saute.
        if (m_client && m_client->state() == QAbstractSocket::ConnectedState) {
            // Libéré une fois fermé, pas avant : la réponse doit partir.
            connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
            s->write("erreur|une source est déjà connectée\n");
            s->disconnectFromHost();
            continue;
        }
        m_client = s;
        m_buffer.clear();
        connect(s, &QTcpSocket::readyRead, this, &VehicleLink::onReadyRead);
        connect(s, &QTcpSocket::disconnected, this, &VehicleLink::onDisconnected);
    }
}

void VehicleLink::onReadyRead()
{
    if (!m_client)
        return;
    m_buffer += m_client->readAll();
    int nl;
    while ((nl = m_buffer.indexOf('\n')) >= 0) {
        const QByteArray line = m_buffer.left(nl).trimmed();
        m_buffer.remove(0, nl + 1);
        if (line.isEmpty())
            continue;
        const QString why = apply(line);
        m_client->write(why.isEmpty() ? QByteArray("ok\n") : ("erreur|" + why.toUtf8() + "\n"));
    }
    // Une ligne sans fin ne doit pas remplir la mémoire.
    if (m_buffer.size() > kMaxLine) {
        m_client->write("erreur|ligne trop longue\n");
        m_client->disconnectFromHost();
        m_buffer.clear();
    }
}

void VehicleLink::onDisconnected()
{
    if (m_client)
        m_client->deleteLater();
    m_client = nullptr;
    m_buffer.clear();
    if (m_everReceived)
        setLinkState(QStringLiteral("lost"));
}

void VehicleLink::checkSilence()
{
    if (m_everReceived && m_lastFrame.isValid() && m_lastFrame.elapsed() > kSilenceMs)
        setLinkState(QStringLiteral("lost"));
}

void VehicleLink::setLinkState(const QString &s)
{
    if (m_data->property("linkState").toString() != s)
        m_data->setProperty("linkState", s);
}

QString VehicleLink::check(const QString &key, const QJsonValue &v, QVariant *out) const
{
    if (key == QLatin1String("startupChecks"))
        return checkList(v, { "label", "ok" }, out);
    if (key == QLatin1String("serviceHistory"))
        return checkList(v, { "date", "label" }, out);

    const Field *f = field(key);
    if (!f)
        return QStringLiteral("champ inconnu « %1 »").arg(key);
    switch (f->type) {
    case 'b':
        if (!v.isBool())
            return QStringLiteral("« %1 » : vrai ou faux attendu").arg(key);
        *out = v.toBool();
        return {};
    case 'd':
    case 'i': {
        if (!v.isDouble())
            return QStringLiteral("« %1 » : nombre attendu").arg(key);
        const double d = v.toDouble();
        if (!std::isfinite(d) || d < f->lo || d > f->hi)
            return QStringLiteral("« %1 » hors bornes (%2 à %3)").arg(key).arg(f->lo).arg(f->hi);
        if (f->type == 'i') {
            if (d != std::floor(d))
                return QStringLiteral("« %1 » : nombre entier attendu").arg(key);
            *out = int(d);
        } else {
            *out = d;
        }
        return {};
    }
    case 's':
        if (!v.isString())
            return QStringLiteral("« %1 » : texte attendu").arg(key);
        if (v.toString().size() > kMaxText)
            return QStringLiteral("« %1 » : texte trop long").arg(key);
        *out = v.toString();
        return {};
    case 'e': {
        const QStringList allowed = QString::fromLatin1(f->choices).split('|');
        if (!v.isString() || !allowed.contains(v.toString()))
            return QStringLiteral("« %1 » : valeur attendue parmi %2").arg(key, allowed.join(", "));
        *out = v.toString();
        return {};
    }
    }
    return QStringLiteral("type inconnu");
}

QString VehicleLink::apply(const QByteArray &line)
{
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(line, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject())
        return QStringLiteral("JSON invalide");
    const QJsonObject o = doc.object();

    // Tout est vérifié avant d'écrire quoi que ce soit : une trame est prise
    // en entier ou pas du tout. Sinon une moitié de trame s'afficherait avec
    // l'autre moitié de la précédente.
    QList<QPair<QString, QVariant>> props;
    QList<QPair<QString, QString>> quality;
    QList<QPair<QString, bool>> openings, hvFaults;

    for (auto it = o.begin(); it != o.end(); ++it) {
        const QString key = it.key();
        if (key == QLatin1String("quality")) {
            if (!it.value().isObject())
                return QStringLiteral("« quality » : objet attendu");
            const QJsonObject q = it.value().toObject();
            for (auto qi = q.begin(); qi != q.end(); ++qi) {
                const QString state = qi.value().toString();
                if (state != "OK" && state != "STALE" && state != "MISSING")
                    return QStringLiteral("« quality » : OK, STALE ou MISSING");
                if (qi.key().size() > 64)
                    return QStringLiteral("« quality » : nom trop long");
                quality.append({ qi.key(), state });
            }
        } else if (key == QLatin1String("openings") || key == QLatin1String("hvFaults")) {
            if (!it.value().isObject())
                return QStringLiteral("« %1 » : objet attendu").arg(key);
            // Les noms connus seulement : on ne crée pas d'ouvrant ni d'organe.
            QStringList known;
            const QVariantList current = plain(m_data->property(
                key == QLatin1String("openings") ? "openings" : "hvChain")).toList();
            for (const QVariant &e : current)
                known << e.toMap().value(key == QLatin1String("openings") ? "label" : "id").toString();
            const QJsonObject m = it.value().toObject();
            for (auto mi = m.begin(); mi != m.end(); ++mi) {
                if (!known.contains(mi.key()))
                    return QStringLiteral("« %1 » : « %2 » inconnu").arg(key, mi.key());
                if (!mi.value().isBool())
                    return QStringLiteral("« %1 » : vrai ou faux attendu").arg(key);
                (key == QLatin1String("openings") ? openings : hvFaults)
                    .append({ mi.key(), mi.value().toBool() });
            }
        } else {
            QVariant v;
            const QString why = check(key, it.value(), &v);
            if (!why.isEmpty())
                return why;
            props.append({ key, v });
        }
    }

    m_applying = true;
    for (const auto &p : props)
        m_data->setProperty(p.first.toUtf8().constData(), p.second);
    for (const auto &q : quality)
        QMetaObject::invokeMethod(m_data, "setQuality", Q_ARG(QVariant, q.first), Q_ARG(QVariant, q.second));
    for (const auto &op : openings)
        QMetaObject::invokeMethod(m_data, "setOpening", Q_ARG(QVariant, op.first), Q_ARG(QVariant, op.second));
    for (const auto &hv : hvFaults)
        QMetaObject::invokeMethod(m_data, "setHvFault", Q_ARG(QVariant, hv.first), Q_ARG(QVariant, hv.second));
    // Ce que le véhicule vient de dire devient la référence des commandes.
    for (auto it = m_commanded.begin(); it != m_commanded.end(); ++it)
        it.value() = plain(m_data->property(it.key().toUtf8().constData()));
    m_applying = false;

    m_lastFrame.start();
    m_everReceived = true;
    setLinkState(QStringLiteral("ok"));
    return {};
}

void VehicleLink::watchCommands()
{
    if (m_applying)
        return;
    QJsonObject cmd;
    for (auto it = m_commanded.begin(); it != m_commanded.end(); ++it) {
        const QVariant now = plain(m_data->property(it.key().toUtf8().constData()));
        if (now == it.value())
            continue;
        if (it.key() == QLatin1String("openings")) {
            QJsonObject asked;
            const QVariantList before = it.value().toList();
            const QVariantList after = now.toList();
            for (int i = 0; i < after.size(); ++i) {
                const QVariantMap a = after[i].toMap();
                if (i >= before.size() || before[i].toMap().value("open") != a.value("open"))
                    asked.insert(a.value("label").toString(), a.value("open").toBool());
            }
            if (!asked.isEmpty())
                cmd.insert("openings", asked);
        } else {
            cmd.insert(it.key(), QJsonValue::fromVariant(now));
        }
        it.value() = now;
    }
    if (!cmd.isEmpty())
        send({ { "commande", cmd } });
}

void VehicleLink::send(const QJsonObject &o)
{
    if (m_client && m_client->state() == QAbstractSocket::ConnectedState)
        m_client->write(QJsonDocument(o).toJson(QJsonDocument::Compact) + '\n');
}

// =============================================================================

GpsdClient::GpsdClient(QObject *data, quint16 port, QObject *parent)
    : QObject(parent), m_data(data), m_port(port), m_socket(new QTcpSocket(this))
{
    connect(m_socket, &QTcpSocket::connected, this, [this] {
        m_buffer.clear();
        m_socket->write("?WATCH={\"enable\":true,\"json\":true}\n");
        m_silence.start();
    });
    connect(m_socket, &QTcpSocket::readyRead, this, &GpsdClient::onReadyRead);
    connect(m_socket, &QTcpSocket::disconnected, this, [this] { lose(); m_retry.start(); });
    connect(m_socket, &QTcpSocket::errorOccurred, this, [this] { lose(); m_retry.start(); });

    m_retry.setSingleShot(true);
    m_retry.setInterval(3000);
    connect(&m_retry, &QTimer::timeout, this, &GpsdClient::connectNow);

    // gpsd connecté mais muet (récepteur débranché) : la position n'est plus
    // une position.
    m_silence.setSingleShot(true);
    m_silence.setInterval(kSilenceMs);
    connect(&m_silence, &QTimer::timeout, this, &GpsdClient::lose);

    connectNow();
}

void GpsdClient::connectNow()
{
    if (m_socket->state() != QAbstractSocket::UnconnectedState)
        m_socket->abort();
    m_socket->connectToHost(QHostAddress::LocalHost, m_port);
}

void GpsdClient::lose()
{
    m_silence.stop();
    Position::lose(m_data);
}

void GpsdClient::onReadyRead()
{
    m_buffer += m_socket->readAll();
    int nl;
    while ((nl = m_buffer.indexOf('\n')) >= 0) {
        applyLine(m_buffer.left(nl));
        m_buffer.remove(0, nl + 1);
    }
    if (m_buffer.size() > 64 * 1024)
        m_buffer.clear();
}

void GpsdClient::applyLine(const QByteArray &line)
{
    const QJsonObject o = QJsonDocument::fromJson(line).object();
    if (o.value("class").toString() != QLatin1String("TPV"))
        return;
    m_silence.start();
    // mode : 0/1 pas de position, 2 position 2D, 3 position 3D.
    const bool fix = o.value("mode").toInt() >= 2
                     && o.value("lat").isDouble() && o.value("lon").isDouble();
    if (!fix) {
        lose();
        m_silence.start();
        return;
    }
    Position::write(m_data, o.value("lat").toDouble(), o.value("lon").toDouble(),
                    o.value("speed").toDouble(qQNaN()), o.value("track").toDouble(qQNaN()));
}

// =============================================================================

bool Position::write(QObject *data, double lat, double lon, double speed, double track)
{
    if (!std::isfinite(lat) || !std::isfinite(lon) || std::abs(lat) > 90 || std::abs(lon) > 180)
        return false;
    const bool moving = std::isfinite(speed) && speed >= 0;
    data->setProperty("latitude", lat);
    data->setProperty("longitude", lon);
    data->setProperty("gpsSpeed", moving ? speed * 3.6 : -1.0);
    // Le cap du GPS n'a de sens qu'en mouvement : à l'arrêt il tourne au
    // hasard. On garde alors le dernier.
    if (std::isfinite(track) && moving && speed > 1.0)
        data->setProperty("heading", std::fmod(track + 360.0, 360.0));
    if (!data->property("gpsFix").toBool())
        data->setProperty("gpsFix", true);
    return true;
}

void Position::lose(QObject *data)
{
    if (data->property("gpsFix").toBool())
        data->setProperty("gpsFix", false);
    data->setProperty("gpsSpeed", -1.0);
}
