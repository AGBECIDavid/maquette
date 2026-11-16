#include "mapview.h"
#include "navigation.h"

#include <QElapsedTimer>
#include <QFont>
#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>
#include <QtMath>

namespace {

// Palette de la carte. Sombre, peu saturée : la carte est un fond, ce qui se
// lit dessus — l'itinéraire, la navette, la destination — doit ressortir.
const QColor kBg("#0b111c");
const QColor kZoneFill(20, 184, 166, 10);
const QColor kZoneLine(20, 184, 166, 110);
const QColor kBuilding("#1a2333");
const QColor kBuildingLine("#263247");
const QColor kWater("#10263f");
const QColor kRouteFill("#3b82f6");
const QColor kRouteCasing("#1e3a8a");
const QColor kRouteAlt("#55657f");
const QColor kRouteAltCasing("#273246");
const QColor kRouteDone("#4b5568");
const QColor kVehicle("#3b82f6");
const QColor kEstimated("#f59e0b");
const QColor kLost("#7b879b");
const QColor kDestination("#ef4444");
const QColor kText("#d5deec");
const QColor kTextMuted("#8b98ad");
const QColor kHalo("#0b111c");

// ---- vue 3D ----
// La caméra regarde le sol sous cet angle, et les images du véhicule ont été
// prises sous le même (tools/render/shoot.js, TURNTABLE.el) : changer l'un
// sans l'autre ferait flotter ou s'enfoncer la navette.
constexpr double kElevation = 28.0;         // degrés au-dessus de l'horizontale
constexpr double kFieldOfView = 50.0;       // ouverture verticale, degrés
constexpr double kNearPlane = 4.0;          // m — rien n'est dessiné plus près de l'objectif

// Les images du véhicule : 72 vues de 256 px, une tous les 5° de cap.
constexpr int kSpriteStep = 5;
constexpr double kSpriteLength = 243.0 / 256.0;     // longueur du véhicule / largeur de l'image (vue de profil)
constexpr double kSpriteGroundY = 174.0 / 256.0;    // où tombe, dans l'image, le point du sol sous son centre
constexpr double kVehicleLength = 5.2;              // m
constexpr double kVehicleWidth = 2.0;

const QColor kSkyTop("#060a12");
const QColor kSkyHorizon("#16233a");
const QColor kRoof("#27344b");
const QColor kWallLight("#1f2a3e");
const QColor kWallDark("#131b2a");

QColor mix(const QColor &a, const QColor &b, double t)
{
    return QColor(int(a.red() + (b.red() - a.red()) * t), int(a.green() + (b.green() - a.green()) * t),
                  int(a.blue() + (b.blue() - a.blue()) * t), int(a.alpha() + (b.alpha() - a.alpha()) * t));
}

QColor areaColor(const QString &k)
{
    if (k == QLatin1String("residential")) return QColor("#111a26");
    if (k == QLatin1String("industrial")) return QColor("#151b2b");
    if (k == QLatin1String("commercial") || k == QLatin1String("retail")) return QColor("#1a1a28");
    if (k == QLatin1String("construction")) return QColor("#17191f");
    if (k == QLatin1String("farmland") || k == QLatin1String("orchard") || k == QLatin1String("meadow")
            || k == QLatin1String("grass") || k == QLatin1String("forest"))
        return QColor("#0f1a16");
    return QColor("#11161f");
}

struct RoadStyle {
    double meters;      // largeur réelle approximative
    double minPx;
    QColor fill, casing;
    bool dashed = false;
};

RoadStyle roadStyle(const QString &cls)
{
    QString c = cls;
    c.remove(QLatin1String("_link"));
    if (c == QLatin1String("motorway") || c == QLatin1String("trunk") || c == QLatin1String("primary"))
        return { 14, 3.2, QColor("#c9933a"), QColor("#4a3415") };
    if (c == QLatin1String("secondary"))
        return { 12, 2.8, QColor("#b39a5c"), QColor("#3d3420") };
    if (c == QLatin1String("tertiary"))
        return { 11, 2.4, QColor("#4a5873"), QColor("#1b2333") };
    if (c == QLatin1String("unclassified") || c == QLatin1String("residential") || c == QLatin1String("road")
            || c == QLatin1String("living_street"))
        return { 7, 1.6, QColor("#334058"), QColor("#161d2a") };
    if (c == QLatin1String("service"))
        return { 5, 1.1, QColor("#2a3447"), QColor("#141a26") };
    if (c == QLatin1String("track"))
        return { 4, 1.0, QColor("#5c4e36"), QColor(), true };
    return { 2, 0.8, QColor("#3a4152"), QColor(), true };    // chemins
}

// Codepoints Phosphor (assets/fonts/phosphor), par catégorie de lieu. Les mêmes
// que Navigation::categoryIcon, côté QML.
QString categoryGlyph(const QString &c)
{
    static const QHash<QString, ushort> cp = {
        { "entree", 0xe89c }, { "porte", 0xe61c }, { "usine", 0xe760 }, { "service", 0xe102 },
        { "sante", 0xe56e }, { "commerce", 0xe470 }, { "restauration", 0xe262 },
        { "carburant", 0xe768 }, { "ecole", 0xe62c }, { "marche", 0xe964 },
        { "village", 0xe2c4 }, { "repere", 0xe094 },
    };
    return QString(QChar(cp.value(c, 0xe316)));
}

QColor categoryColor(const QString &c)
{
    if (c == QLatin1String("entree")) return QColor("#14b8a6");
    if (c == QLatin1String("porte")) return QColor("#a78bfa");
    if (c == QLatin1String("usine")) return QColor("#a78bfa");
    if (c == QLatin1String("service")) return QColor("#60a5fa");
    if (c == QLatin1String("sante")) return QColor("#ef4444");
    if (c == QLatin1String("restauration") || c == QLatin1String("commerce") || c == QLatin1String("marche"))
        return QColor("#f59e0b");
    if (c == QLatin1String("carburant")) return QColor("#22c55e");
    if (c == QLatin1String("ecole")) return QColor("#eab308");
    return QColor("#8b98ad");
}

// Priorité d'affichage (plus petit = plus important) et zoom minimal. Les
// portes, serrées dans le bloc d'usines, n'apparaissent que de près.
int placePriority(const QString &c)
{
    if (c == QLatin1String("entree") || c == QLatin1String("service") || c == QLatin1String("usine")) return 0;
    if (c == QLatin1String("village")) return 1;
    if (c == QLatin1String("sante") || c == QLatin1String("marche") || c == QLatin1String("ecole")) return 2;
    if (c == QLatin1String("porte")) return 3;
    if (c == QLatin1String("repere")) return 5;
    return 4;
}

double placeMinZoom(const QString &c)
{
    if (c == QLatin1String("village")) return 0.05;
    if (c == QLatin1String("entree") || c == QLatin1String("service") || c == QLatin1String("usine")) return 0.08;
    if (c == QLatin1String("porte")) return 0.45;
    if (c == QLatin1String("repere")) return 0.3;
    return 0.18;
}

QPainterPath pathOf(const QPolygonF &pts, bool closed = false)
{
    QPainterPath path;
    if (pts.isEmpty())
        return path;
    path.moveTo(pts[0]);
    for (int i = 1; i < pts.size(); i++)
        path.lineTo(pts[i]);
    if (closed)
        path.closeSubpath();
    return path;
}

} // namespace

MapView::MapView(QQuickItem *parent)
    : QQuickPaintedItem(parent)
{
    setAntialiasing(true);
    setOpaquePainting(true);
    setFillColor(kBg);
    connect(this, &MapView::viewChanged, this, [this] { update(); });
}

void MapView::componentComplete()
{
    QQuickPaintedItem::componentComplete();
    // Le singleton Navigation existe dès que QML l'a nommé — au plus tard
    // dans les liaisons de cette vue, évaluées avant ce point.
    if (Navigation *nav = Navigation::instance()) {
        for (auto sig : { &Navigation::routesChanged, &Navigation::guidanceChanged,
                          &Navigation::stateChanged, &Navigation::positionStateChanged })
            connect(nav, sig, this, [this] { update(); });
    }
}

void MapView::set(double &field, double v)
{
    if (qFuzzyCompare(field + 1e9, v + 1e9) || qIsNaN(v))
        return;
    field = v;
    emit viewChanged();
}

void MapView::haloText(QPainter *p, const QPointF &at, const QString &text, const QColor &color,
                       bool centered) const
{
    // Texte détouré : lisible sur n'importe quel fond de carte.
    const QFont &f = p->font();
    const QString key = text + QChar(0x1f) + QString::number(f.pixelSize()) + QChar(0x1f)
                      + QString::number(int(f.weight()));
    auto it = m_textPaths.find(key);
    if (it == m_textPaths.end()) {
        QPainterPath path;
        path.addText(QPointF(0, 0), f, text);
        it = m_textPaths.insert(key, path);
    }
    QPointF o = at;
    if (centered)
        o.rx() -= it->boundingRect().width() / 2;
    const QPainterPath path = it->translated(o);
    p->setPen(QPen(kHalo, 3.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p->setBrush(Qt::NoBrush);
    p->drawPath(path);
    p->setPen(Qt::NoPen);
    p->setBrush(color);
    p->drawPath(path);
}

void MapView::setSelectedPlace(const QString &id)
{
    if (id == m_selected)
        return;
    m_selected = id;
    emit viewChanged();
}

// =============================================================== perspective ==
//
// Vue 3D sans moteur 3D. Le sol est un plan : le projeter sur l'écran est une
// homographie, que QTransform sait porter (matrice 3×3 projective). Tout ce
// qui est au sol — zones, routes, itinéraire — se dessine donc avec le même
// code qu'en 2D, sous une autre transformation. Seuls les objets qui ont une
// hauteur (bâtiments, véhicule) sont projetés point par point.
//
// Repère caméra au sol : x vers la droite de l'écran, v vers le fond de la
// scène, en mètres, origine au centre de la vue. La caméra est à la distance
// `dist` de ce centre, à `kElevation` au-dessus de l'horizontale ; `focal`
// (en pixels) fixe l'ouverture. À inclinaison nulle la formule redonne la
// carte à plat, ce qui permet d'animer le passage de l'une à l'autre.

MapView::Camera MapView::camera() const
{
    Camera c;
    c.tilted = m_tilt > 0.001;
    c.flat.rotate(-m_bearing);
    c.flat.scale(1, -1);
    c.flat.translate(-m_cx, -m_cy);
    const double e = qDegreesToRadians(90.0 - m_tilt * (90.0 - kElevation));
    c.sinE = std::sin(e);
    c.cosE = std::cos(e);
    c.focal = height() / (2 * std::tan(qDegreesToRadians(kFieldOfView / 2)));
    // À la distance du centre de la vue, un mètre fait `m_zoom` pixels : le
    // zoom garde le même sens dans les deux vues.
    c.dist = c.focal / m_zoom;
    c.cx = width() * m_ax;
    c.cy = height() * m_ay;
    c.horizon = c.cosE > 1e-6 ? c.cy - c.focal * c.sinE / c.cosE : -1e9;
    // Le sol est coupé un peu sous le bas de l'écran, et en tout cas devant
    // l'objectif : au-delà, les coordonnées projetées s'envolent.
    const double below = c.cy - (height() + 120);       // négatif : sous l'ancre
    const double denom = c.focal * c.sinE - below * c.cosE;
    c.vMin = denom > 1e-6 ? below * c.dist / denom : -1e18;
    if (c.cosE > 1e-6)
        c.vMin = qMax(c.vMin, (kNearPlane - c.dist) / c.cosE);
    return c;
}

bool MapView::Camera::project(const QPointF &map, double h, QPointF *screen, double *depth) const
{
    const QPointF g = flat.map(map);
    const double u = g.x(), v = -g.y();
    const double z = v * cosE - h * sinE + dist;
    if (depth)
        *depth = z;
    if (z < kNearPlane)
        return false;
    *screen = QPointF(cx + focal * u / z, cy - focal * (v * sinE + h * cosE) / z);
    return true;
}

QTransform MapView::world() const
{
    if (m_tilt <= 0.001) {
        QTransform t;
        t.translate(width() * m_ax, height() * m_ay);
        t.rotate(-m_bearing);
        t.scale(m_zoom, -m_zoom);
        t.translate(-m_cx, -m_cy);
        return t;
    }
    // L'homographie du sol (h = 0), écrite pour le repère « y vers soi » de
    // `flat` : x' = focal·x + cx·w, y' = focal·sinE·y + cy·w, w = dist − cosE·y.
    const Camera c = camera();
    const QTransform proj(c.focal, 0, 0,
                          -c.cx * c.cosE, c.focal * c.sinE - c.cy * c.cosE, -c.cosE,
                          c.cx * c.dist, c.cy * c.dist, c.dist);
    return c.flat * proj;
}

// Un point du sol est-il affichable ? Oui s'il est devant la caméra et, en
// vue inclinée, assez sous l'horizon pour ne pas se perdre dans la brume.
bool MapView::onScreen(const Camera &cam, const QPointF &map, QPointF *screen, double *depth) const
{
    if (!cam.project(map, 0, screen, depth))
        return false;
    return !cam.tilted || screen->y() > cam.horizon + 12;
}

// Le rectangle de carte qui contient tout le sol visible. En vue inclinée,
// l'écran montre un trapèze qui s'élargit vers le fond ; on le borne à la
// distance où la brume a tout recouvert.
QRectF MapView::visibleGround(const Camera &cam) const
{
    const QTransform inv = world().inverted();
    const double top = cam.tilted ? qMax(-60.0, cam.horizon + 14) : -60.0;
    QPolygonF quad;
    quad << QPointF(-60, top) << QPointF(width() + 60, top)
         << QPointF(width() + 60, height() + 60) << QPointF(-60, height() + 60);
    return inv.map(quad).boundingRect();
}

// Un trait d'épaisseur constante à l'écran, pour la carte à plat. En vue
// inclinée, routes et itinéraire sont des surfaces au sol (roadOutline) : ils
// rétrécissent avec la distance, ce qu'un trait ne sait pas faire.
QPen MapView::linePen(const QColor &c, double widthPx, Qt::PenStyle style) const
{
    QPen pen(c, widthPx, style, Qt::RoundCap, Qt::RoundJoin);
    pen.setCosmetic(true);
    return pen;
}

QPointF MapView::toScreen(double x, double y) const
{
    return world().map(QPointF(x, y));
}

QPointF MapView::toMap(double px, double py) const
{
    return world().inverted().map(QPointF(px, py));
}

QVariantMap MapView::fit(const QRectF &r, double left, double top, double right, double bottom) const
{
    const double w = qMax(50.0, width() - left - right);
    const double h = qMax(50.0, height() - top - bottom);
    const double zoom = qBound(0.03, qMin(w / qMax(r.width(), 1.0), h / qMax(r.height(), 1.0)) * 0.9, 3.0);
    // Le centre du rectangle doit tomber au milieu de la zone libre, compte
    // tenu de l'ancre de la vue.
    const double sx = left + w / 2 - width() * m_ax;
    const double sy = top + h / 2 - height() * m_ay;
    QVariantMap m;
    m["x"] = r.center().x() - sx / zoom;
    m["y"] = r.center().y() + sy / zoom;
    m["zoom"] = zoom;
    return m;
}

QRectF MapView::routeBounds() const
{
    const Navigation *nav = Navigation::instance();
    if (!nav)
        return QRectF();
    QRectF b;
    for (const Route &r : nav->routeObjects())
        b = b.isNull() ? r.bounds : b.united(r.bounds);
    if (nav->state() != QLatin1String("idle"))
        b = b.united(QRectF(nav->destinationPos(), QSizeF(1, 1)));
    return b;
}

// ==================================================================== dessin ==

void MapView::paint(QPainter *p)
{
    QElapsedTimer clock;
    clock.start();
    struct Measure {
        QElapsedTimer &c; double &total; int &count;
        ~Measure() { total += c.nsecsElapsed() / 1e6; count++; }
    } measure{ clock, m_paintTotal, m_paintCount };
    const Navigation *nav = Navigation::instance();
    p->fillRect(QRectF(0, 0, width(), height()), kBg);
    if (!nav || !nav->ready())
        return;
    const MapData &map = nav->map();
    p->setRenderHint(QPainter::Antialiasing, true);
    p->setRenderHint(QPainter::TextAntialiasing, true);

    // Ce qui est visible, en coordonnées de carte (avec une marge pour les
    // traits épais et les étiquettes qui débordent).
    const Camera cam = camera();
    const QRectF visible = visibleGround(cam);

    if (!cam.tilted) {
        p->save();
        p->setTransform(world());
        drawBase(p, map, visible);
        drawRoutes(p);
        p->restore();
    } else {
        // Vue inclinée : tout est projeté ici, point par point, et dessiné
        // sans transformation. (Confier l'homographie à QPainter donnait le
        // même dessin en 250 ms à 2,5 s par image ; ainsi, quelques dizaines
        // de millisecondes.)
        drawGround3d(p, map, cam, visible);
        drawRoutes3d(p, cam);
        drawBuildings3d(p, map, cam, visible);
        drawSky(p, cam);
    }
    drawLabels(p, map);
    drawMarkers(p);
    // Entre les deux vues, la flèche s'efface pendant que le véhicule apparaît.
    const double vehicle3d = qBound(0.0, (m_tilt - 0.55) / 0.45, 1.0);
    if (vehicle3d < 1) {
        p->setOpacity(1 - vehicle3d);
        drawVehicle(p);
        p->setOpacity(1);
    }
    if (vehicle3d > 0)
        drawVehicle3d(p, cam, vehicle3d);
}

void MapView::drawBase(QPainter *p, const MapData &map, const QRectF &visible) const
{
    p->setPen(Qt::NoPen);
    for (const MapArea &a : map.areas()) {
        if (!a.poly.boundingRect().intersects(visible))
            continue;
        p->setBrush(areaColor(a.kind));
        p->drawPolygon(a.poly);
    }

    // La zone industrielle : un voile et un contour en tirets, toujours là —
    // c'est le cadre du service.
    if (!map.zone().isEmpty()) {
        p->setBrush(kZoneFill);
        p->setPen(linePen(kZoneLine, 1.6, Qt::DashLine));
        p->drawPolygon(map.zone());
    }

    p->setPen(Qt::NoPen);
    p->setBrush(kWater);
    for (const QPolygonF &w : map.waterAreas())
        p->drawPolygon(w);
    p->setBrush(Qt::NoBrush);
    p->setPen(linePen(kWater.lighter(140), 1.6));
    for (const QPolygonF &w : map.waterLines())
        p->drawPolyline(w);

    if (m_zoom > 0.1) {
        const double a = qBound(0.0, (m_zoom - 0.1) / 0.15, 1.0);
        QColor fill = kBuilding, line = kBuildingLine;
        fill.setAlphaF(a);
        line.setAlphaF(a);
        p->setBrush(fill);
        p->setPen(m_zoom > 0.4 ? linePen(line, 1) : Qt::NoPen);
        for (const QPolygonF &b : map.buildings())
            if (b.boundingRect().intersects(visible))
                p->drawPolygon(b);
    }

    // Routes : toutes les bordures d'abord, puis tous les remplissages, par
    // ordre d'importance — un carrefour se dessine alors sans couture.
    QVector<int> order;
    for (int i = 0; i < map.roads().size(); i++)
        if (map.roads()[i].bounds.intersects(visible))
            order.append(i);
    std::sort(order.begin(), order.end(),
              [&](int a, int b) { return map.roads()[a].rank < map.roads()[b].rank; });

    if (m_roadPaths.size() != map.roads().size()) {
        m_roadPaths.clear();
        for (const MapRoad &road : map.roads())
            m_roadPaths.append(pathOf(road.pts));
    }
    const QVector<QPainterPath> &paths = m_roadPaths;
    p->setBrush(Qt::NoBrush);
    for (int pass = 0; pass < 2; pass++) {
        for (int i : order) {
            const MapRoad &road = map.roads()[i];
            const RoadStyle st = roadStyle(road.cls);
            const double w = qBound(st.minPx, st.meters * m_zoom, 46.0);
            if (pass == 0) {
                if (!st.casing.isValid())
                    continue;
                p->setPen(linePen(st.casing, w + qMax(1.5, w * 0.25)));
            } else if (st.dashed || road.privateAccess) {
                p->setPen(linePen(st.fill, qMax(1.0, w * 0.7), Qt::DashLine));
            } else {
                p->setPen(linePen(st.fill, w));
            }
            p->drawPath(paths[i]);
        }
    }

    // Sens uniques, de près : une flèche discrète au milieu des longs tronçons.
    if (m_zoom > 0.9) {
        p->setPen(Qt::NoPen);
        p->setBrush(QColor(255, 255, 255, 60));
        const QTransform tw = world();
        for (int i : order) {
            const MapRoad &road = map.roads()[i];
            if (!road.oneway || road.roundabout)
                continue;
            for (int s = 0; s + 1 < road.pts.size(); s++) {
                QPointF a = tw.map(road.pts[s]), b = tw.map(road.pts[s + 1]);
                if (road.oneway < 0)
                    std::swap(a, b);
                const QPointF d = b - a;
                const double len = std::hypot(d.x(), d.y());
                if (len < 70)
                    continue;
                const QPointF u = d / len, n(-u.y(), u.x());
                const QPointF m = (a + b) / 2;
                p->save();
                p->resetTransform();
                QPolygonF tri;
                tri << m + u * 6 << m - u * 4 + n * 4 << m - u * 4 - n * 4;
                p->drawPolygon(tri);
                p->restore();
            }
        }
    }
}

void MapView::drawRoutes(QPainter *p) const
{
    const Navigation *nav = Navigation::instance();
    const QVector<Route> &routes = nav->routeObjects();
    if (routes.isEmpty() || nav->state() == QLatin1String("idle"))
        return;
    const double w = qBound(6.0, 11 * m_zoom + 3, 22.0);
    p->setBrush(Qt::NoBrush);

    // Les alternatives, dessous, en gris : on voit qu'elles existent, on
    // touche pour les choisir.
    for (int i = 0; i < routes.size(); i++) {
        if (i == nav->selectedRoute())
            continue;
        const QPainterPath path = pathOf(routes[i].pts);
        p->setPen(linePen(kRouteAltCasing, w + 3));
        p->drawPath(path);
        p->setPen(linePen(kRouteAlt, w));
        p->drawPath(path);
    }

    const Route &r = routes[nav->selectedRoute()];
    const bool guiding = nav->state() == QLatin1String("guiding") || nav->state() == QLatin1String("arrived");
    const double along = guiding ? nav->alongRoute() : 0;

    // Ce qui reste à faire, en bleu ; ce qui est fait, en gris.
    QPolygonF done, todo;
    int seg = 0;
    const QPointF cut = MapData::pointAt(r, along, nullptr, &seg);
    for (int i = 0; i <= seg; i++)
        done << r.pts[i];
    done << cut;
    todo << cut;
    for (int i = seg + 1; i < r.pts.size(); i++)
        todo << r.pts[i];

    if (guiding && along > 1) {
        p->setPen(linePen(kRouteDone, w * 0.8));
        p->drawPath(pathOf(done));
    }
    const QPainterPath path = pathOf(todo);
    QColor glow = kRouteFill;
    glow.setAlpha(45);
    p->setPen(linePen(glow, w + 10));
    p->drawPath(path);
    p->setPen(linePen(kRouteCasing, w + 3));
    p->drawPath(path);
    p->setPen(linePen(kRouteFill, w));
    p->drawPath(path);
}

void MapView::drawLabels(QPainter *p, const MapData &map) const
{
    const Navigation *nav = Navigation::instance();
    const Camera cam = camera();
    const QRectF screen(0, 0, width(), height());
    QVector<QRectF> taken;
    auto free = [&](const QRectF &r) {
        for (const QRectF &t : taken)
            if (t.intersects(r))
                return false;
        return true;
    };

    // Le véhicule et la destination réservent leur place : aucune étiquette
    // ne vient les masquer.
    QPointF v, d;
    if (nav->hasPosition() && onScreen(cam, QPointF(m_vx, m_vy), &v)) {
        // En vue inclinée, le véhicule est une image bien plus grande que la flèche.
        taken.append(m_tilt > 0.55 ? QRectF(v - QPointF(80, 90), QSizeF(160, 130))
                                   : QRectF(v - QPointF(26, 26), QSizeF(52, 52)));
    }
    if (nav->state() != QLatin1String("idle") && onScreen(cam, nav->destinationPos(), &d))
        taken.append(QRectF(d - QPointF(18, 46), QSizeF(36, 50)));

    // ---- noms de route : un écusson par route nommée, sur son plus long
    // tronçon visible.
    QFont shield(QStringLiteral("Inter"));
    shield.setPixelSize(12);
    shield.setWeight(QFont::Bold);
    p->setFont(shield);
    const QFontMetricsF sfm(shield);
    QHash<QString, QPair<double, QPointF>> bestSeg;
    for (const MapRoad &road : map.roads()) {
        if (road.name.isEmpty())
            continue;
        for (int s = 0; s + 1 < road.pts.size(); s++) {
            QPointF a, b;
            if (!onScreen(cam, road.pts[s], &a) || !onScreen(cam, road.pts[s + 1], &b))
                continue;
            const QPointF m = (a + b) / 2;
            if (!screen.adjusted(40, 40, -40, -40).contains(m))
                continue;
            const double len = std::hypot(b.x() - a.x(), b.y() - a.y());
            if (len > bestSeg.value(road.name).first)
                bestSeg[road.name] = { len, m };
        }
    }
    for (auto it = bestSeg.cbegin(); it != bestSeg.cend(); ++it) {
        if (it.value().first < 30)
            continue;
        const double w = sfm.horizontalAdvance(it.key()) + 14;
        const QRectF r(it.value().second - QPointF(w / 2, 10), QSizeF(w, 20));
        if (!free(r))
            continue;
        taken.append(r);
        p->setPen(QPen(QColor("#7f1d1d"), 1));
        p->setBrush(QColor("#dc2626"));
        p->drawRoundedRect(r, 5, 5);
        p->setPen(Qt::white);
        p->drawText(r, Qt::AlignCenter, it.key());
    }

    // ---- lieux, par ordre d'importance ----
    QVector<int> order;
    for (int i = 0; i < map.places().size(); i++)
        order.append(i);
    std::sort(order.begin(), order.end(), [&](int a, int b) {
        const MapPlace &pa = map.places()[a], &pb = map.places()[b];
        const bool sa = pa.id == m_selected || pa.id == nav->destinationId();
        const bool sb = pb.id == m_selected || pb.id == nav->destinationId();
        if (sa != sb)
            return sa;
        return placePriority(pa.category) < placePriority(pb.category);
    });

    QFont label(QStringLiteral("Inter"));
    label.setPixelSize(13);
    label.setWeight(QFont::Medium);
    QFont village(QStringLiteral("Inter"));
    village.setPixelSize(14);
    village.setWeight(QFont::DemiBold);
    village.setLetterSpacing(QFont::PercentageSpacing, 104);
    QFont glyph(QStringLiteral("Phosphor-Fill"));
    glyph.setPixelSize(13);

    for (int i : order) {
        const MapPlace &pl = map.places()[i];
        const bool forced = pl.id == m_selected || pl.id == nav->destinationId();
        if (!forced && m_zoom < placeMinZoom(pl.category))
            continue;
        QPointF s;
        double depth = 0;
        if (!onScreen(cam, pl.pos, &s, &depth) || !screen.contains(s))
            continue;
        // Au loin, en perspective, les lieux s'entassent sous l'horizon : on
        // ne garde que ceux que l'on a une raison de chercher.
        if (cam.tilted && !forced && depth > cam.dist * (1 + 5 * m_tilt))
            continue;

        if (pl.category == QLatin1String("village")) {
            p->setFont(village);
            const QFontMetricsF fm(village);
            const double w = fm.horizontalAdvance(pl.name);
            const QRectF r(s.x() - w / 2 - 2, s.y() - 12, w + 4, 18);
            if (!forced && !free(r))
                continue;
            taken.append(r);
            haloText(p, QPointF(s.x(), s.y() + 4), pl.name, kTextMuted, true);
            continue;
        }

        p->setFont(label);
        const QFontMetricsF fm(label);
        const double tw2 = fm.horizontalAdvance(pl.name);
        const QRectF dot(s - QPointF(11, 11), QSizeF(22, 22));
        const QRectF text(s.x() + 14, s.y() - 9, tw2 + 4, 18);
        if (!forced && !free(dot))
            continue;
        const bool withText = forced || free(text);
        taken.append(dot);
        if (withText)
            taken.append(text);

        const QColor c = categoryColor(pl.category);
        p->setPen(QPen(kHalo, 2));
        p->setBrush(forced ? c : c.darker(160));
        p->drawEllipse(dot);
        p->setFont(glyph);
        p->setPen(forced ? Qt::white : c.lighter(130));
        p->drawText(dot, Qt::AlignCenter, categoryGlyph(pl.category));
        if (withText) {
            p->setFont(label);
            haloText(p, QPointF(text.left() + 2, s.y() + 4.5), pl.name, forced ? Qt::white : kText);
        }
    }
}

void MapView::drawMarkers(QPainter *p) const
{
    const Navigation *nav = Navigation::instance();
    const Camera cam = camera();
    const QString state = nav->state();
    if (state == QLatin1String("idle"))
        return;

    // Prochaine manœuvre, en guidage : un point blanc là où il faudra tourner.
    if (state == QLatin1String("guiding")) {
        const QVariantMap next = nav->nextStep();
        if (!next.isEmpty()) {
            QPointF m;
            if (onScreen(cam, QPointF(next.value("x").toDouble(), next.value("y").toDouble()), &m)) {
                p->setPen(QPen(kRouteCasing, 3));
                p->setBrush(Qt::white);
                p->drawEllipse(m, 6, 6);
            }
        }
    }

    // Départ choisi (autre que la navette) : un anneau blanc.
    if (!nav->originId().isEmpty()) {
        const int i = nav->map().placeIndex(nav->originId());
        if (i >= 0) {
            QPointF o;
            if (!onScreen(cam, nav->map().places()[i].pos, &o))
                return;
            p->setPen(QPen(QColor("#1e293b"), 3));
            p->setBrush(Qt::white);
            p->drawEllipse(o, 9, 9);
            p->setBrush(QColor("#1e293b"));
            p->setPen(Qt::NoPen);
            p->drawEllipse(o, 3.5, 3.5);
        }
    }

    // Destination : l'épingle, pointe sur le lieu.
    QPointF d;
    if (!onScreen(cam, nav->destinationPos(), &d))
        return;
    QPainterPath pin;
    pin.moveTo(d);
    pin.cubicTo(d + QPointF(-4, -10), d + QPointF(-15, -18), d + QPointF(-15, -30));
    pin.arcTo(QRectF(d.x() - 15, d.y() - 45, 30, 30), 180, -180);
    pin.cubicTo(d + QPointF(15, -18), d + QPointF(4, -10), d);
    p->setPen(QPen(QColor(0, 0, 0, 90), 4));
    p->setBrush(Qt::NoBrush);
    p->drawPath(pin.translated(0, 2));
    p->setPen(QPen(QColor("#7f1d1d"), 1.5));
    p->setBrush(kDestination);
    p->drawPath(pin);
    p->setPen(Qt::NoPen);
    p->setBrush(Qt::white);
    p->drawEllipse(d + QPointF(0, -30), 5.5, 5.5);
}

void MapView::drawVehicle(QPainter *p) const
{
    const Navigation *nav = Navigation::instance();
    if (!nav->hasPosition())
        return;
    const QString st = nav->positionState();
    const QPointF c = world().map(QPointF(m_vx, m_vy));
    const QColor color = st == QLatin1String("ok") ? kVehicle
                       : st == QLatin1String("estimated") ? kEstimated : kLost;

    p->save();
    p->translate(c);

    // Halo de précision : plein quand le GPS répond, en tirets quand la
    // position est estimée, absent quand elle n'est plus qu'un souvenir.
    if (st == QLatin1String("ok") || st == QLatin1String("estimated")) {
        QColor halo = color;
        halo.setAlpha(40);
        p->setBrush(halo);
        p->setPen(st == QLatin1String("estimated")
                      ? QPen(color, 1.5, Qt::DashLine) : QPen(QColor(color.red(), color.green(), color.blue(), 90), 1));
        p->drawEllipse(QPointF(0, 0), 26, 26);
    }

    p->setPen(QPen(QColor(0, 0, 0, 80), 4));
    p->setBrush(Qt::NoBrush);
    p->drawEllipse(QPointF(0, 1.5), 15, 15);
    p->setPen(Qt::NoPen);
    p->setBrush(Qt::white);
    p->drawEllipse(QPointF(0, 0), 15, 15);
    p->setBrush(color);
    p->drawEllipse(QPointF(0, 0), 12.5, 12.5);

    // La flèche, dans le sens de marche, relatif à l'orientation de la carte.
    p->rotate(m_vh - m_bearing);
    QPolygonF arrow;
    arrow << QPointF(0, -8) << QPointF(6.5, 6.5) << QPointF(0, 3) << QPointF(-6.5, 6.5);
    p->setBrush(st == QLatin1String("searching") || st == QLatin1String("lost") ? QColor("#d5deec") : QColor(Qt::white));
    p->drawPolygon(arrow);
    p->restore();
}

// ==================================================================== vue 3D ==

// Un contour ou un tracé de la carte, ramené au sol visible et projeté à
// l'écran. Ce qui passe derrière la limite du champ est coupé : un polygone
// fermé le reste (Sutherland–Hodgman), un tracé ouvert peut donner plusieurs
// morceaux.
QVector<QPolygonF> MapView::groundPieces(const Camera &cam, const QPolygonF &poly, bool closed) const
{
    QVector<QPolygonF> out;
    const int n = poly.size();
    if (n < 2)
        return out;
    QVector<QPointF> uv(n);
    for (int i = 0; i < n; i++) {
        const QPointF g = cam.flat.map(poly[i]);
        uv[i] = QPointF(g.x(), -g.y());
    }
    auto screen = [&](const QPointF &q) {
        const double z = q.y() * cam.cosE + cam.dist;
        return QPointF(cam.cx + cam.focal * q.x() / z, cam.cy - cam.focal * q.y() * cam.sinE / z);
    };
    auto cross = [&](const QPointF &a, const QPointF &b) {
        const double t = (cam.vMin - a.y()) / (b.y() - a.y());
        return QPointF(a.x() + (b.x() - a.x()) * t, cam.vMin);
    };
    QPolygonF cur;
    const int edges = closed ? n : n - 1;
    if (closed) {
        for (int i = 0; i < edges; i++) {
            const QPointF &a = uv[i], &b = uv[(i + 1) % n];
            const bool ia = a.y() >= cam.vMin, ib = b.y() >= cam.vMin;
            if (ia)
                cur << screen(a);
            if (ia != ib)
                cur << screen(cross(a, b));
        }
        if (cur.size() >= 3)
            out.append(cur);
        return out;
    }
    for (int i = 0; i < edges; i++) {
        const QPointF &a = uv[i], &b = uv[i + 1];
        const bool ia = a.y() >= cam.vMin, ib = b.y() >= cam.vMin;
        if (ia && cur.isEmpty())
            cur << screen(a);
        if (ia && ib) {
            cur << screen(b);
        } else if (ia && !ib) {
            cur << screen(cross(a, b));
            out.append(cur);
            cur.clear();
        } else if (!ia && ib) {
            cur << screen(cross(a, b)) << screen(b);
        }
    }
    if (cur.size() >= 2)
        out.append(cur);
    return out;
}

// Le contour d'une route à sa largeur réelle, en mètres, dans le repère de
// la carte. Il ne dépend ni du zoom ni de la caméra : calculé une fois.
const QVector<QPolygonF> &MapView::roadOutline(const MapData &map, int road, double widthMeters) const
{
    const quint64 key = (quint64(road) << 16) | quint64(qRound(widthMeters * 10));
    auto it = m_outlines.find(key);
    if (it != m_outlines.end())
        return *it;
    QPainterPathStroker stroker;
    stroker.setWidth(widthMeters);
    stroker.setCapStyle(Qt::RoundCap);
    stroker.setJoinStyle(Qt::RoundJoin);
    stroker.setCurveThreshold(0.6);
    const QPainterPath outline = stroker.createStroke(pathOf(map.roads()[road].pts));
    QVector<QPolygonF> polys;
    for (const QPolygonF &poly : outline.toSubpathPolygons())
        polys.append(poly);
    return *m_outlines.insert(key, polys);
}

void MapView::fillGround(QPainter *p, const Camera &cam, const QVector<QPolygonF> &outline, const QColor &color) const
{
    // Les sous-contours d'un même trait se chevauchent (jonctions, boucles) :
    // on les réunit dans un seul chemin rempli « non nul », sinon les
    // recouvrements feraient des trous.
    QPainterPath path;
    path.setFillRule(Qt::WindingFill);
    for (const QPolygonF &poly : outline)
        for (const QPolygonF &piece : groundPieces(cam, poly, true))
            path.addPolygon(piece), path.closeSubpath();
    if (path.isEmpty())
        return;
    p->setPen(Qt::NoPen);
    p->setBrush(color);
    p->drawPath(path);
}

void MapView::drawGround3d(QPainter *p, const MapData &map, const Camera &cam, const QRectF &visible) const
{
    p->setPen(Qt::NoPen);
    for (const MapArea &a : map.areas()) {
        if (!a.poly.boundingRect().intersects(visible))
            continue;
        p->setBrush(areaColor(a.kind));
        for (const QPolygonF &piece : groundPieces(cam, a.poly, true))
            p->drawPolygon(piece);
    }
    if (!map.zone().isEmpty()) {
        p->setBrush(kZoneFill);
        p->setPen(linePen(kZoneLine, 1.6, Qt::DashLine));
        for (const QPolygonF &piece : groundPieces(cam, map.zone(), true))
            p->drawPolygon(piece);
    }
    p->setPen(Qt::NoPen);
    p->setBrush(kWater);
    for (const QPolygonF &w : map.waterAreas())
        for (const QPolygonF &piece : groundPieces(cam, w, true))
            p->drawPolygon(piece);
    p->setBrush(Qt::NoBrush);
    p->setPen(linePen(kWater.lighter(140), 1.6));
    for (const QPolygonF &w : map.waterLines())
        for (const QPolygonF &piece : groundPieces(cam, w, false))
            p->drawPolyline(piece);

    // Les routes : des surfaces au sol, larges de leur largeur réelle.
    // Bordures d'abord, remplissages ensuite, par ordre d'importance.
    QVector<int> order;
    for (int i = 0; i < map.roads().size(); i++)
        if (map.roads()[i].bounds.intersects(visible))
            order.append(i);
    std::sort(order.begin(), order.end(),
              [&](int a, int b) { return map.roads()[a].rank < map.roads()[b].rank; });
    for (int pass = 0; pass < 2; pass++) {
        for (int i : order) {
            const MapRoad &road = map.roads()[i];
            const RoadStyle st = roadStyle(road.cls);
            const bool minor = st.dashed || road.privateAccess;
            if (pass == 0) {
                if (st.casing.isValid() && !minor)
                    fillGround(p, cam, roadOutline(map, i, st.meters * 1.22 + 0.6), st.casing);
            } else {
                // Pistes et voies privées : plus étroites et plus discrètes
                // (les tirets de la carte à plat ne se projettent pas bien).
                QColor fill = st.fill;
                if (minor)
                    fill.setAlpha(150);
                fillGround(p, cam, roadOutline(map, i, minor ? st.meters * 0.7 : st.meters), fill);
            }
        }
    }
}

void MapView::drawRoutes3d(QPainter *p, const Camera &cam) const
{
    const Navigation *nav = Navigation::instance();
    const QVector<Route> &routes = nav->routeObjects();
    if (routes.isEmpty() || nav->state() == QLatin1String("idle"))
        return;
    // L'itinéraire est un ruban posé sur la route. Sa largeur suit le zoom
    // (comme à plat) mais reste dans la chaussée.
    const double w = qBound(3.0, qBound(6.0, 11 * m_zoom + 3, 22.0) / m_zoom, 9.0);
    auto ribbon = [&](const QPolygonF &pts, double width, const QColor &color) {
        if (pts.size() < 2)
            return;
        QPainterPathStroker stroker;
        stroker.setWidth(width);
        stroker.setCapStyle(Qt::RoundCap);
        stroker.setJoinStyle(Qt::RoundJoin);
        stroker.setCurveThreshold(0.6);
        QVector<QPolygonF> polys;
        for (const QPolygonF &poly : stroker.createStroke(pathOf(pts)).toSubpathPolygons())
            polys.append(poly);
        fillGround(p, cam, polys, color);
    };

    for (int i = 0; i < routes.size(); i++) {
        if (i == nav->selectedRoute())
            continue;
        ribbon(routes[i].pts, w + 1.2, kRouteAltCasing);
        ribbon(routes[i].pts, w, kRouteAlt);
    }
    const Route &r = routes[nav->selectedRoute()];
    const bool guiding = nav->state() == QLatin1String("guiding") || nav->state() == QLatin1String("arrived");
    const double along = guiding ? nav->alongRoute() : 0;
    QPolygonF done, todo;
    int seg = 0;
    const QPointF cut = MapData::pointAt(r, along, nullptr, &seg);
    for (int i = 0; i <= seg; i++)
        done << r.pts[i];
    done << cut;
    todo << cut;
    for (int i = seg + 1; i < r.pts.size(); i++)
        todo << r.pts[i];
    if (guiding && along > 1)
        ribbon(done, w * 0.8, kRouteDone);
    QColor glow = kRouteFill;
    glow.setAlpha(45);
    ribbon(todo, w + 3.5, glow);
    ribbon(todo, w + 1.2, kRouteCasing);
    ribbon(todo, w, kRouteFill);
}

void MapView::drawSky(QPainter *p, const Camera &cam) const
{
    // Le ciel au-dessus de l'horizon, et sous lui une brume qui efface le
    // lointain : sans elle, tout ce que la carte contient jusqu'à 6 km
    // s'écraserait en une bande illisible.
    const double h = cam.horizon;
    if (h < -200)
        return;
    p->setPen(Qt::NoPen);
    if (h > 0) {
        QLinearGradient sky(0, 0, 0, h);
        sky.setColorAt(0, kSkyTop);
        sky.setColorAt(1, kSkyHorizon);
        p->fillRect(QRectF(0, 0, width(), h + 1), sky);
    }
    const double band = height() * 0.20;
    QLinearGradient fog(0, h, 0, h + band);
    QColor clear = kSkyHorizon;
    clear.setAlpha(0);
    fog.setColorAt(0, kSkyHorizon);
    fog.setColorAt(0.25, mix(kSkyHorizon, clear, 0.35));
    fog.setColorAt(1, clear);
    p->fillRect(QRectF(0, qMax(0.0, h), width(), band + qMin(0.0, h)), fog);
}

void MapView::drawBuildings3d(QPainter *p, const MapData &map, const Camera &cam, const QRectF &visible) const
{
    if (m_zoom < 0.18)
        return;
    const QVector<QPolygonF> &buildings = map.buildings();
    const QVector<double> &heights = map.buildingHeights();

    // Algorithme du peintre : du plus loin au plus proche, chaque bâtiment
    // recouvre ceux qui sont derrière lui. La profondeur d'un bâtiment est
    // celle de son point le plus éloigné : un long hangar vu de biais passe
    // ainsi derrière le petit bâtiment posé devant lui.
    struct Item { int index; double depth; };
    QVector<Item> order;
    const double farLimit = cam.dist * 9;
    for (int i = 0; i < buildings.size(); i++) {
        const QPolygonF &b = buildings[i];
        if (b.size() < 3 || !b.boundingRect().intersects(visible))
            continue;
        double nearest = 1e18, farthest = -1e18;
        bool ok = true;
        for (const QPointF &pt : b) {
            QPointF s;
            double z = 0;
            ok = ok && cam.project(pt, 0, &s, &z);
            nearest = qMin(nearest, z);
            farthest = qMax(farthest, z);
        }
        // Un bâtiment qui passe derrière l'objectif n'est pas dessiné du tout :
        // à moitié projeté, il balafrerait l'écran.
        if (!ok || nearest > farLimit)
            continue;
        order.append({ i, farthest });
    }
    std::sort(order.begin(), order.end(), [](const Item &a, const Item &b) { return a.depth > b.depth; });

    // Les volumes poussent avec l'inclinaison : à plat ils n'ont pas de hauteur.
    const double grow = m_tilt;
    const QPen edge(QColor(96, 140, 220, 46), 1);
    for (const Item &item : order) {
        const QPolygonF &b = buildings[item.index];
        const double h = heights.value(item.index, 6) * grow;
        const int n = b.isClosed() ? b.size() - 1 : b.size();

        QVector<QPointF> base(n), top(n);
        QVector<double> depth(n);
        for (int i = 0; i < n; i++) {
            cam.project(b[i], 0, &base[i], &depth[i]);
            cam.project(b[i], h, &top[i]);
        }

        // Les murs, du plus loin au plus proche eux aussi.
        QVector<int> walls(n);
        for (int i = 0; i < n; i++)
            walls[i] = i;
        std::sort(walls.begin(), walls.end(), [&](int a, int c) {
            return depth[a] + depth[(a + 1) % n] > depth[c] + depth[(c + 1) % n];
        });
        p->setPen(edge);
        for (int i : walls) {
            const int j = (i + 1) % n;
            // Éclairage sans lumière : la teinte d'un mur dépend de son
            // orientation sur la carte. Deux murs voisins se distinguent, et
            // un même mur garde sa teinte quand la caméra tourne.
            const QPointF dir = b[j] - b[i];
            const double shade = 0.5 + 0.5 * std::sin(std::atan2(dir.y(), dir.x()) * 2 + 0.6);
            QColor wall = mix(kWallDark, kWallLight, shade);
            wall.setAlpha(235);
            p->setBrush(wall);
            QPolygonF quad;
            quad << base[i] << base[j] << top[j] << top[i];
            p->drawPolygon(quad);
        }
        QColor roof = kRoof;
        roof.setAlpha(240);
        p->setBrush(roof);
        p->drawPolygon(QPolygonF(top));
    }
}

const QImage &MapView::vehicleSprite(int index, bool grey) const
{
    const int key = index * 2 + (grey ? 1 : 0);
    auto it = m_sprites.find(key);
    if (it != m_sprites.end())
        return *it;
    QImage img(QStringLiteral(":/AgoojiyeHMI/assets/images/navette/navette-%1.png")
                   .arg(index * kSpriteStep, 3, 10, QLatin1Char('0')));
    img = img.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    if (grey && !img.isNull()) {
        // Position perdue : le véhicule devient un fantôme gris, là où on l'a
        // vu pour la dernière fois.
        QImage g = img.convertToFormat(QImage::Format_ARGB32);
        for (int y = 0; y < g.height(); y++) {
            QRgb *line = reinterpret_cast<QRgb *>(g.scanLine(y));
            for (int x = 0; x < g.width(); x++) {
                const int v = qGray(line[x]);
                line[x] = qRgba(v, v, v, qAlpha(line[x]) * 3 / 5);
            }
        }
        img = g.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    }
    return *m_sprites.insert(key, img);
}

void MapView::drawVehicle3d(QPainter *p, const Camera &cam, double opacity) const
{
    const Navigation *nav = Navigation::instance();
    if (!nav->hasPosition())
        return;
    const QPointF pos(m_vx, m_vy);
    QPointF c;
    double depth = 0;
    if (!cam.project(pos, 0, &c, &depth))
        return;
    const QString st = nav->positionState();
    const bool ghost = st == QLatin1String("lost") || st == QLatin1String("searching");

    // Taille à l'écran : celle que donne la perspective, grossie — un
    // véhicule à l'échelle exacte ferait quelques pixels dès qu'on recule —
    // et bornée pour rester lisible de loin sans envahir l'écran de près.
    const double scale = cam.focal / depth;                 // pixels par mètre, à cette distance
    const double lengthPx = qBound(110.0, kVehicleLength * scale * 2.6, 260.0);
    const double metre = lengthPx / kVehicleLength;         // pixels par mètre du véhicule dessiné

    p->save();
    p->setOpacity(opacity);

    // Au sol, sous le véhicule : son ombre, et l'état de la position — un
    // anneau bleu quand le GPS répond, orange en tirets quand elle est estimée.
    const double h = qDegreesToRadians(m_vh);
    const QPointF fwd(std::sin(h), std::cos(h)), side(std::cos(h), -std::sin(h));
    auto ground = [&](double along, double across) {
        // Autour du véhicule, l'ombre est tracée à l'échelle du véhicule
        // dessiné (et non de la carte), aplatie comme le sol l'est à l'écran.
        const QPointF m = fwd * along + side * across;
        const QPointF g = cam.flat.map(pos + m) - cam.flat.map(pos);
        return c + QPointF(g.x() * metre, g.y() * metre * cam.sinE);
    };
    if (!ghost) {
        const QColor ring = st == QLatin1String("estimated") ? kEstimated : kVehicle;
        QPolygonF circle;
        for (int a = 0; a < 360; a += 12)
            circle << ground(std::cos(qDegreesToRadians(double(a))) * 4.6, std::sin(qDegreesToRadians(double(a))) * 4.6);
        QColor fill = ring;
        fill.setAlpha(34);
        p->setBrush(fill);
        p->setPen(st == QLatin1String("estimated") ? QPen(ring, 2, Qt::DashLine)
                                                   : QPen(QColor(ring.red(), ring.green(), ring.blue(), 150), 1.5));
        p->drawPolygon(circle);
    }
    QPolygonF shadow;
    const double hl = kVehicleLength / 2 + 0.2, hw = kVehicleWidth / 2 + 0.2;
    shadow << ground(hl, hw) << ground(hl, -hw) << ground(-hl, -hw) << ground(-hl, hw);
    p->setPen(Qt::NoPen);
    p->setBrush(QColor(0, 0, 0, 120));
    p->drawPolygon(shadow);

    // L'image du véhicule : celle dont le cap, vu de la caméra, est le plus
    // proche du sien.
    double rel = std::fmod(m_vh - m_bearing, 360.0);
    if (rel < 0)
        rel += 360;
    const int count = 360 / kSpriteStep;
    const int index = int(std::round(rel / kSpriteStep)) % count;
    const QImage &img = vehicleSprite(index, ghost);
    if (!img.isNull()) {
        const double size = lengthPx / kSpriteLength;       // côté de l'image à l'écran
        const QRectF target(c.x() - size / 2, c.y() - size * kSpriteGroundY, size, size);
        p->setRenderHint(QPainter::SmoothPixmapTransform, true);
        p->drawImage(target, img);
    }
    p->restore();
}
