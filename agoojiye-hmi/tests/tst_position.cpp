// Le GPS du système (Android) : ce qui est écrit dans VehicleData, et ce qui ne
// l'est pas. Un simple QObject tient lieu de VehicleData.
#include "gpssource.h"
#include "vehiclelink.h"

#include <QtTest>

class TestPosition : public QObject
{
    Q_OBJECT

    static QGeoPositionInfo at(double lat, double lon, double speed, double track, double error = 5)
    {
        QGeoPositionInfo i(QGeoCoordinate(lat, lon), QDateTime::currentDateTimeUtc());
        if (!qIsNaN(speed)) i.setAttribute(QGeoPositionInfo::GroundSpeed, speed);
        if (!qIsNaN(track)) i.setAttribute(QGeoPositionInfo::Direction, track);
        i.setAttribute(QGeoPositionInfo::HorizontalAccuracy, error);
        return i;
    }

private slots:
    void ecritLaPosition()
    {
        QObject data;
        PositionSource src(&data);
        src.apply(at(6.61, 2.26, 10, 200));
        QCOMPARE(data.property("gpsFix").toBool(), true);
        QCOMPARE(data.property("latitude").toDouble(), 6.61);
        QCOMPARE(data.property("longitude").toDouble(), 2.26);
        QCOMPARE(data.property("gpsSpeed").toDouble(), 36.0);
        QCOMPARE(data.property("heading").toDouble(), 200.0);
    }
    void aLArretLeCapNeTournePas()
    {
        QObject data;
        PositionSource src(&data);
        src.apply(at(6.61, 2.26, 10, 200));
        src.apply(at(6.61, 2.26, 0.2, 35));
        QCOMPARE(data.property("heading").toDouble(), 200.0);
    }
    void sansVitesse()
    {
        QObject data;
        PositionSource src(&data);
        src.apply(at(6.61, 2.26, qQNaN(), qQNaN()));
        QCOMPARE(data.property("gpsFix").toBool(), true);
        QCOMPARE(data.property("gpsSpeed").toDouble(), -1.0);
    }
    void positionTropImprecise()
    {
        QObject data;
        PositionSource src(&data);
        src.apply(at(6.61, 2.26, 10, 200, 800));
        QCOMPARE(data.property("gpsFix").toBool(), false);
        src.apply(QGeoPositionInfo());
        QCOMPARE(data.property("gpsFix").toBool(), false);
    }
    // gpsd et Android passent par la même écriture : même résultat.
    void memesReglesQueGpsd()
    {
        QObject a, b;
        PositionSource src(&a);
        src.apply(at(6.61, 2.26, 10, 200));
        GpsdClient gpsd(&b, 1);
        gpsd.applyLine(R"({"class":"TPV","mode":3,"lat":6.61,"lon":2.26,"speed":10,"track":200})");
        for (const char *p : { "gpsFix", "latitude", "longitude", "gpsSpeed", "heading" })
            QCOMPARE(a.property(p), b.property(p));
        gpsd.applyLine(R"({"class":"TPV","mode":1})");
        QCOMPARE(b.property("gpsFix").toBool(), false);
    }
};

QTEST_GUILESS_MAIN(TestPosition)
#include "tst_position.moc"
