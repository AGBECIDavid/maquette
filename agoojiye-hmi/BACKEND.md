# Brancher le backend

L'interface ne contient **aucune valeur métier en dur**. Trois couches, et une
seule direction :

```
   source                        état                     interface
   ──────                        ────                     ─────────

   VehicleSimulator.qml  ─┐
   CAN / ECU / capteurs  ─┼──►   VehicleData.qml   ──►    12 écrans
   GPS / API / socket    ─┘      (ne produit rien,        40 panneaux
                                  détient tout)           alertes, témoins
```

**`VehicleData.qml` ne calcule ni ne simule rien** : il détient l'état. Une
source écrit dedans, l'interface le lit. Aujourd'hui la source est
`VehicleSimulator.qml` ; demain c'est le lien véhicule, et pas une ligne
d'écran ne change.

`qml/AppState.qml` est à part : il ne porte que l'état d'interface (écran
courant, section ouverte, préférences d'usage). Le backend n'a pas à y toucher.

## Remplacer le simulateur par le véhicule

Le simulateur ne se coupe plus en modifiant une ligne : c'est la
**construction de production** qui l'exclut.

```bash
cmake -S . -B build-production -DCMAKE_BUILD_TYPE=Release -DAGOOJIYE_PRODUCTION=ON
cmake --build build-production -j
./build-production/agoojiye-hmi --diagnostic
# diagnostic|construction=production|outils_recette=absents|simulateur=arrete|carte=chargee|…
```

| | Démonstration (par défaut) | Production (`-DAGOOJIYE_PRODUCTION=ON`) |
|---|---|---|
| Simulateur | tourne, badge « DÉMO » dans la barre du haut | ne démarre pas |
| Outils de recette (`HMI_*`, `AGOOJIYE_MAP`) | présents | **absents du binaire** ; une variable posée ne produit qu'un avertissement |
| Carte | embarquée, ou `AGOOJIYE_MAP` | embarquée seulement |

Une variable d'environnement oubliée ou posée par un tiers ne peut donc plus
changer ce que le conducteur voit. `./test.sh` (étape 13) construit ce binaire
et vérifie les trois lignes du tableau.

Puis alimentez `VehicleData` depuis votre source, de l'une des trois façons
décrites plus bas. Aucun écran, aucun composant, aucune alerte ne bouge.

## Les trois façons de brancher

### 1. Depuis le C++ (recommandé)

Exposer un objet backend, puis lier les propriétés dans `VehicleData.qml` :

```cpp
// main.cpp
VehicleBackend backend;                       // QObject avec des Q_PROPERTY
engine.rootContext()->setContextProperty("Backend", &backend);
```

```qml
// VehicleData.qml — remplacer la valeur simulée par un binding
property real speed: Backend.speed
property int  batteryLevel: Backend.batteryLevel
```

Les `Q_PROPERTY` doivent déclarer un `NOTIFY` pour que l'interface se
rafraîchisse automatiquement.

### 2. Par écriture depuis un contrôleur

Aucune modification de `VehicleData.qml` : un contrôleur assigne directement.

```qml
VehicleData.speed = 32
VehicleData.batteryLevel = 74
```

### 3. Depuis une source QML (WebSocket, série…)

```qml
property real speed: telemetry.lastFrame.speed
```

## Ce que simule VehicleSimulator

Pas des chiffres au hasard : un modèle. Une valeur qui saute trahit la maquette
immédiatement, et un tableau de bord se juge d'abord à la crédibilité de ses
variations.

| Grandeur | Comment elle est produite |
|---|---|
| Vitesse | accélération bornée à 1,1 m/s² au départ, 1,8 m/s² au freinage — jamais de téléportation |
| Puissance | roulement + aérodynamique + inertie, divisée par le rendement de chaîne |
| Récupération | au lever de pied et au freinage, à 55 % de rendement |
| Consommation | moyenne glissante réelle sur ~5 km, pas une constante |
| Autonomie | énergie restante ÷ consommation constatée — rouler vite la fait baisser plus vite |
| Batterie | bilan d'énergie ; sous 8 % la navette passe en charge au lieu de reboucler |
| Températures | montée sous charge, retombée au repos, avec inertie |
| Rapport / frein | `P` + frein serré à l'arrêt, `D` + frein desserré en roulant |

Le scénario joué est celui d'une navette en service : départ d'arrêt, vitesse de
croisière, ralentissement, arrêt, redépart.

**Le pas d'intégration est le temps réellement écoulé**, pas la cadence visée du
minuteur. Un minuteur Qt n'est pas ponctuel : sous charge, en rendu logiciel ou
après un ramasse-miettes, il arrive en retard. Supposer 100 ms fixes ferait
avancer le modèle moins vite que le monde, et la navette simulée dériverait du
réel — d'autant plus que la cible embarquée est modeste. Le pas est plafonné à
350 ms pour qu'une longue interruption ne se rattrape pas d'un bond.

**Mode déterministe.** `VehicleSimulator.deterministic` fixe les durées de phase
au lieu de les tirer au hasard. Le hasard rend la démo vivante mais un test
instable : selon le tirage, 30 s de relevé peuvent ne contenir aucun freinage.
`HMI_TRACE` l'active automatiquement — une mesure doit être répétable.

## Chaîne haute tension

Cinq organes contrôlés au démarrage, **avant tout le reste**. Sur un véhicule
électrique ils conditionnent la mise sous tension : tant qu'ils n'ont pas
répondu, rien ne sert de vérifier le GPS.

| Organe | `id` | Bloquant |
|---|---|---|
| NON-Contact Châssis — Circuit HT | `isolation` | **oui** |
| Batterie de traction | `pack` | non |
| BMS | `bms` | non |
| OBC | `obc` | non |
| Moteur | `motor` | non |

Chaque entrée porte `fault`, qui vaut **0 (conforme)** ou **1 (en défaut)** —
la convention des bits de défaut d'un bus véhicule. C'est ce que la source
écrit, via `VehicleData.setHvFault(id, faulty)`.

**Le défaut d'isolement est le seul qui bloque.** Un circuit haute tension en
contact avec la caisse met le châssis sous tension, donc les passagers : ce
n'est pas un voyant à ignorer, c'est un refus de démarrage. Les quatre autres
affichent l'écran rouge avec un bouton « Continuer malgré tout ».

Le verrou vit dans `AppState.dismissHvDiagnostic()`, pas dans l'écran : ainsi
aucun autre appelant ne peut le contourner.

### Régler les cinq valeurs

Une ligne dans `qml/VehicleSimulator.qml`, un chiffre par organe, dans l'ordre
du tableau ci-dessus :

```qml
property string hvTestPattern: "00000"
```

| Motif | Effet |
|---|---|
| `00000` | tout est sain, démarrage normal |
| `01000` | batterie de traction en défaut → écran rouge, contournable |
| `10000` | défaut d'isolement → écran rouge, **démarrage refusé** |
| `11111` | toute la chaîne au tapis |

Modifier puis `./run.sh`. Mais pour une démonstration, le plus simple est de
passer le motif en argument — rien à recompiler, rien à retenir :

```bash
./run.sh 10000
```

Un motif trop court ou mal tapé vaut conforme sur les positions manquantes :
une erreur de frappe peut faire manquer une panne, jamais en inventer une.

### Ce qui se passe au démarrage

La séquence joue deux étapes — `CONTRÔLE HAUTE TENSION`, puis
`SYSTÈMES DE BORD`. Si la première échoue, la séquence **s'arrête là** : pas
d'approche du véhicule, pas de « bienvenue ». Une navette dont l'isolement est
douteux n'accueille personne, elle refuse de démarrer.

La chronologie tient dans trois animations en fin de `BootScreen.qml` :
`bootIntro`, puis `bootRest` ou `abortSequence` selon l'issue. L'aiguillage
tient dans `stageComplete()`.

Un défaut haute tension remonte aussi dans `activeAlerts`, en tête et au niveau
`CRITICAL`.

## Qualité des signaux

Un bus véhicule perd des trames. Sans cette notion, l'interface affiche la
dernière valeur connue comme si elle était fraîche — le mensonge le plus
dangereux qu'un tableau de bord puisse faire.

```qml
VehicleData.setQuality("speed", "MISSING")   // depuis la source
VehicleData.valid("speed")                   // depuis un écran
VehicleData.reading("speed", valeur, 1)      // "50.0" ou "- -"
```

Trois états : `OK` (fraîche), `STALE` (dernière connue), `MISSING` (rien à
afficher). Un signal `MISSING` fait afficher `- -` et lève automatiquement une
alerte : le conducteur sait que la valeur manque, il ne la devine pas.

## Alertes

`VehicleData.activeAlerts` est **dérivée de l'état**, jamais posée à la main :
une alerte qui survit à sa cause est pire que pas d'alerte du tout.

| Niveau | Comportement |
|---|---|
| `CRITICAL` | rouge, pulsation lente, **non masquable** tant que la cause dure |
| `WARNING` | ambre, fixe, masquable |
| `INFO` | bleu, discret, masquable |

Le bandeau (`components/AlertBanner.qml`) prend sa place dans la colonne au lieu
de se poser par-dessus : recouvrir une commande à l'instant où le conducteur la
cherche est pire que décaler l'écran de quelques dizaines de pixels.

Règles couvertes : frein de stationnement en roulant, ceinture, défaut système,
batterie faible puis critique, pression des pneus, dépassement de la limite,
ouvrant non fermé, signal indisponible.

## Outils de recette

Pour la navigation : `HMI_NAV="aller=porte-7|demarrer|@jusqua=arrived|@etat"`
pilote l'écran comme un utilisateur et imprime l'état, les annonces vocales et
le temps de dessin (`@rendu=20`) ; `HMI_SIM_SPEED=8` fait rouler la navette
simulée huit fois plus vite. La liste complète des pas est en tête du bloc
`HMI_NAV` de `main.cpp`.


```bash
./run.sh 10000                             # défaut de la chaîne HT
./run.sh tyre                              # injecte une panne au démarrage
./run.sh 01000 tyre                        # les deux
./run.sh --help                            # tous les scénarios

HMI_TRACE=30 ./build/agoojiye-hmi          # 30 s d'état véhicule en CSV
```

`run.sh` ne fait que poser `HMI_HV` et `HMI_FAULT` dans l'environnement ; les
deux restent utilisables directement si un script en a besoin.

Pannes disponibles : `belt`, `tyre`, `battery`, `sensor`, `fault`.

« Frein serré en roulant » ne figure pas dans la liste : le modèle l'interdit
désormais par construction, et c'est précisément le correctif.

`./test.sh` s'appuie sur les deux : il vérifie qu'aucune règle physique n'est
violée sur 30 s, et que chaque panne injectée remonte bien jusqu'au bandeau.

## Avant la mise en production

Construire avec `-DAGOOJIYE_PRODUCTION=ON` (voir « Remplacer le simulateur par
le véhicule ») et vérifier `--diagnostic` sur la cible.

**Valeurs de départ.** Réglé : en données réelles, `VehicleData.linkState`
vaut `"absent"` jusqu'à la première trame du véhicule, puis `"ok"`, puis
`"lost"` après 2 s de silence. Hors `"ok"`, tous les signaux sont « MISSING »
(« - - » à l'écran), les alertes du véhicule laissent place à « Véhicule non
connecté », et les écrans Véhicule, Conduite, ADAS, Entretien sont masqués.
Les valeurs de départ de `VehicleData` ne s'affichent donc plus jamais comme
des mesures.

**La façon de brancher retenue pour la tablette** est la prise TCP de
`vehiclelink.cpp` : la passerelle CAN envoie une ligne JSON par trame sur
`127.0.0.1:7700`, la tablette vérifie chaque champ (liste blanche, type,
bornes) et renvoie les demandes du conducteur (`{"commande": …}`). Protocole
complet et exemples : [TABLETTE.md](TABLETTE.md), § « Brancher le véhicule ».
Le GPS passe par gpsd (`GpsdClient`, même fichier).

## Ce que contient VehicleData

| Groupe | Propriétés à alimenter |
|---|---|
| Identité | `vehicleName`, `vehicleModel`, `vin`, `softwareVersion`, `uiVersion`, `storageUsed`, `commissioningDate` |
| Propulsion | `speed`, `batteryLevel`, `consumption`, `batteryCapacity`, `rangeFullCharge`, `charging`, `chargeStatus`, `chargeCycles`, `power`, `regenPower`, `driveGear`, `systemReady` |
| Chaîne HT | `hvChain` (via `setHvFault()`) |
| Ouvrants | `openings` |
| Pneus | `tyreFrontLeft`, `tyreFrontRight`, `tyreRearLeft`, `tyreRearRight`, `tyreRecommended` |
| Températures | `motorTemp`, `batteryTemp`, `cabinTemp`, `outsideTemp` |
| Usure | `brakePadFront`, `brakePadRear`, `brakeFluid`, `washerFluid`, `lastInspection`, `serviceHistory` |
| Compteurs | `odometer`, `serviceDueIn`, `serviceDueDate`, `faultPresent` |
| Réglementaire | `speedLimit`, `cruiseSpeed`, `headlightsAuto` |
| Témoins | `seatbeltFastened`, `parkingBrake`, `driveMode` |
| Connectivité | `network`, `wifiConnected`, `bluetoothConnected` |
| Position (GPS) | `latitude`, `longitude`, `heading`, `gpsFix` — voir « La carte et le GPS » |
| Média | `mediaPlaying`, `trackTitle`, `trackArtist`, `trackAlbum` |
| Téléphone | `contactCount`, `recentCallCount`, `missedCallCount` |
| Démarrage | `startupChecks` |
| Qualité | `signalState` (via `setQuality()`) |

**Ne pas alimenter les valeurs dérivées** — elles se calculent seules, et les
écrire à la main est précisément ce qui produisait des écrans qui se
contredisaient :

| Dérivée | Règle |
|---|---|
| `batteryFraction` | `batteryLevel / 100` |
| `range` | énergie restante ÷ consommation constatée |
| `moving` | `speed > 0,5` |
| `seatbeltWarning` | en roulant **et** ceinture non bouclée |
| `tyrePressureWarning` | écart > 0,3 bar à la consigne sur une roue |
| `hvFaults`, `hvFaultPresent`, `hvBlocking` | déduits des bits `fault` de la chaîne |
| `activeAlerts`, `topAlert`, `hasCriticalAlert` | dérivées de l'état complet |

Le volume média appartient à l'interface, pas au véhicule : il vit dans
`AppState.mediaVolume`.

## Points encore en dur

Ces listes restent dans leurs écrans, faute de modèle backend défini. À
remonter dans `VehicleData` quand leur format sera arrêté :

- la playlist, la file d'attente et les stations radio (`MediaScreen`,
  `MediaNowScreen`)
- le journal d'appels et le contact affiché (`PhoneScreen`)
- les appareils Bluetooth appairés (`MediaScreen`)

L'historique d'entretien, l'usure des plaquettes et l'état des composants sont
remontés dans `VehicleData` depuis la reprise : ils figuraient en dur dans deux
écrans à la fois, avec des valeurs qui avaient déjà divergé.

## Navigation

Trois niveaux, décrits en tête de `qml/AppState.qml` :

```
  démarrage  ─────►  accueil (tableau de bord)  ◄────►  applications
   une fois           écran de référence            barre du bas
```

La barre du bas porte **sept destinations**, définies au même endroit dans
`navSections` :

| Bouton | Écran | Écrans secondaires rattachés |
|---|---|---|
| Accueil | `dash` | |
| Navigation | `nav` | |
| Véhicule | `veh` | `entretien` |
| Conduite | `conduite` | |
| ADAS | `adas` | |
| Média | `media` | `mediaNow` |
| Paramètres | `parametres` | |

Un écran secondaire garde le bouton de sa section allumé : l'utilisateur voit
toujours où il se trouve, et y revient d'un seul appui. Ajouter une destination,
c'est ajouter une ligne à `navSections` — la barre s'ajuste seule.

Le menu (`menu`) n'occupe aucun des sept boutons : c'est un tiroir, ouvert par
l'icône en haut à droite, qui donne accès à ce qui n'a pas sa place dans la
barre (téléphone, entretien, à propos). Le même bouton le referme.

`AppState.go()` est le seul point d'entrée ; `AppState.back()` ramène à l'écran
précédent. **La séquence de démarrage n'est pas un écran** : elle n'a pas de clé
de navigation, donc aucun bouton ne peut y ramener — l'animation ne se rejoue
jamais sur un changement de page.

## La carte et le GPS

La carte est celle de la **zone industrielle de Glo-Djigbé (GDIZ)**, tirée
d'OpenStreetMap et **embarquée** : l'IHM ne télécharge rien, ne dépend d'aucun
réseau, et calcule ses itinéraires elle-même.

```
  OpenStreetMap ──./map.sh fetch──► map/source/      (données brutes, une fois)
  map/lieux.json ─┐                                   (destinations, équipe)
                  └─./map.sh build──► map/gdiz.map.json  ─► embarqué à la compilation

  VehicleData (latitude, longitude, heading, gpsFix, speed)
        │  posés par Main.qml
        ▼
  Navigation (C++) ── itinéraire, guidage, annonces ──► écran, tableau de bord, voix
        │
        └─ chemin + vitesse conseillée ──► VehicleSimulator (démo seulement)
```

| Fichier | Rôle |
|---|---|
| `map.sh` | `fetch` télécharge la zone, `report` dit ce qu'elle contient, `build` prépare la carte embarquée |
| `map/lieux.json` | **les destinations** — fichier tenu par l'équipe (nom, catégorie, lat/lon) |
| `map/gdiz.map.json` | la carte embarquée (≈ 90 Ko), projetée en mètres autour de la zone |
| `mapdata.{h,cpp}` | chargement, accroche à la route, itinéraire (A*), consignes — sans Qt Quick, testable seul |
| `navigation.{h,cpp}` | singleton QML `Navigation` : position, aperçu, guidage, annonces, GPS perdu |
| `mapview.{h,cpp}` | `MapView`, la carte dessinée au QPainter (pas de GPU, pas de tuiles) |

### Ajouter ou renommer une destination

1. Éditer `map/lieux.json` — une entrée par lieu, catégorie parmi `entree`,
   `porte`, `usine`, `service`, `sante`, `commerce`, `restauration`,
   `carburant`, `ecole`, `marche`, `village`, `repere`. La position n'a pas
   besoin d'être sur la route : la carte rattache le lieu à la route la plus
   proche.
2. `./map.sh build` — refuse un id en double, une catégorie inconnue, un lieu
   hors de la carte.
3. `./run.sh` pour recompiler, puis `./test.sh` : l'étape 11 vérifie que le
   nouveau lieu est atteignable depuis tous les autres.

Les 15 portes du bloc d'usines sont numérotées du nord au sud faute de nom dans
OpenStreetMap ; c'est le premier fichier à compléter avec les noms réels.

### Mettre la carte à jour

`./map.sh fetch` retélécharge la zone (OpenStreetMap évolue : la GDIZ y est
partielle, 3,9 km² cartographiés sur 16,4). Puis `./map.sh build`, recompiler,
`./test.sh`. La mention « © contributeurs OpenStreetMap » reste affichée sur la
carte : c'est une condition de la licence ODbL, pas une décoration.

### Brancher le vrai GPS

Un récepteur GNSS **n'a pas besoin d'internet** : il calcule sa position à
partir des satellites. Sous Linux, le plus simple est **gpsd**, qui lit le
récepteur (USB ou série, NMEA) et sert la position en JSON sur
`127.0.0.1:2947` :

```bash
sudo apt install gpsd
sudo gpsd -n /dev/ttyACM0 -F /var/run/gpsd.sock     # le port du récepteur
gpspipe -w | head                                   # vérifier : lignes "TPV"
```

Côté IHM, il suffit d'écrire quatre propriétés de `VehicleData` à chaque
message `TPV` — par exemple depuis le C++, comme le reste du bus (§« Depuis le
C++ ») :

```cpp
// Connexion à gpsd, une ligne JSON par message.
socket->connectToHost("127.0.0.1", 2947);
socket->write("?WATCH={\"enable\":true,\"json\":true}\n");

// Pour chaque ligne reçue :
const QJsonObject o = QJsonDocument::fromJson(line).object();
if (o["class"].toString() == "TPV") {
    const bool fix = o["mode"].toInt() >= 2;          // 2 = 2D, 3 = 3D
    vehicleData->setProperty("gpsFix", fix);
    if (fix) {
        vehicleData->setProperty("latitude", o["lat"].toDouble());
        vehicleData->setProperty("longitude", o["lon"].toDouble());
        if (o.contains("track"))
            vehicleData->setProperty("heading", o["track"].toDouble());
    }
}
```

Et rien d'autre : `Navigation` lit ces valeurs, quelle que soit leur source.
La vitesse vient de `VehicleData.speed` (le bus du véhicule), pas du GPS —
elle sert à estimer la position quand le signal manque.

### Ce que fait la navigation sans GPS

| Situation | À l'écran | Ce qui se passe |
|---|---|---|
| Démarrage, pas encore de position | « Recherche du signal GPS » | la dernière position connue (gardée d'une session à l'autre) est montrée en gris ; aucun itinéraire n'est proposé depuis la navette |
| Signal perdu en roulant | « Signal GPS perdu — position estimée » | la position avance le long de l'itinéraire à la vitesse des roues ; pas de recalcul |
| Plus de 30 s ou 300 m sans signal | « Position perdue — guidage suspendu » | annoncé à voix haute ; distances affichées `- -` |
| Signal retrouvé | — | annoncé ; le guidage reprend où est la navette |

Rejouer ces cas : `./run.sh gps` (perte en roulant) et `./run.sh gps-froid`
(démarrage sans GPS).

### Limites connues

- **Les données OpenStreetMap de la GDIZ sont incomplètes** : la partie
  aménagée y est (routes, ronds-points, bloc d'usines, portes), le reste des
  16,4 km² non. Les rues intérieures n'ont pas de nom : les consignes parlent
  en repères (« au Rond-point 3 », « au niveau de la Porte 7 »).
- La durée est estimée à partir d'une allure par type de route (navette de
  zone, 15 à 50 km/h), pas du trafic : il n'y a pas de trafic hors ligne.
- Le dessin complet de la carte prend 15 à 25 ms en rendu logiciel sur la
  machine de recette ; à mesurer sur la cible (§ Outils de recette, `@rendu`).

## Séquence de démarrage

`qml/screens/BootScreen.qml` se joue une fois au lancement, puis passe la main au
tableau de bord — l'écran principal.

Toute la chronologie tient dans le bloc `SequentialAnimation` nommé `timeline`,
en fin de fichier : marque, approche du véhicule pendant les contrôles système,
« Système prêt », annonce vocale, fondu croisé. Régler le rythme se fait là et
nulle part ailleurs.

Les contrôles affichés viennent de `VehicleData.startupChecks` — l'écran ne sait
pas ce qu'il vérifie, il sait seulement l'afficher :

```qml
property var startupChecks: [
    { label: "Batterie", ok: true },
    ...
]
```

Un `ok: false` s'affiche en rouge sans qu'une ligne d'interface change. Le
minuteur `checkLoop` de `BootScreen` ne fait que dérouler la liste : dès que le
backend fournira de vrais diagnostics, c'est lui qui pilotera `checkIndex` et ce
minuteur disparaîtra.

La main se rend en deux temps — `handoff()` révèle le tableau de bord, puis
`finished()` retire la couche de démarrage une fois son fondu terminé. Les deux
se croisent, d'où l'enchaînement plutôt que la coupure.

## L'assistant vocal — la conversation

On lui parle : « Salut Agoojiye », puis une phrase libre. Quatre pièces, chacune
remplaçable sans toucher aux autres — elles ne se connaissent pas, et c'est
`Main.qml` qui les relie :

```
  micro ─► VoiceListener ──heard──► Assistant ──────────► VoiceCommands ─► AppState
           (C++)                    (QML)         ▲        (QML, la table)   VehicleData
             │                        │           │              │
             ▼                        ▼           │              ▼
        whisper-server           llama-server ────┘          replied
        :8178 (whisper.cpp)      :8179 (llama.cpp)              │
                                                                ▼
                                       VoiceAnnouncer ◄── said ─┘
```

| Pièce | Rôle | Remplacer par… |
|---|---|---|
| `VoiceListener` | micro → phrases découpées → texte | n'importe quel moteur émettant `heard(texte)` |
| `Assistant` | réveil, dialogue, modèle de langage | — c'est la conversation |
| `VoiceCommands` | **la table** : ce qui se fait, et à quelles conditions | — c'est l'autorité |
| `VoiceAnnouncer` | voix | toute synthèse ayant `speak()` et `speaking` |

### Le protocole des moteurs

Les deux moteurs sont des serveurs HTTP locaux, lancés par `./voice.sh start`.
L'interface vérifie leur `/health` toutes les 5 s : on peut les lancer après
elle.

**Reconnaissance** — `POST :8178/inference`, formulaire multipart :

| Champ | Valeur |
|---|---|
| `file` | la phrase, WAV 16 kHz mono 16 bits |
| `language` | `fr` |
| `prompt` | « Salut Agoojiye. Ouvre la navigation… » — amorce qui fait écrire le nom correctement |
| `response_format` | `json` → réponse `{"text": "…"}` |

Whisper invente parfois, sur du bruit, des crédits de sous-titres ou « merci
d'avoir regardé » ; `VoiceListener::clean()` les écarte.

**Compréhension** — `POST :8179/v1/chat/completions` (API compatible OpenAI) :

- message système **constant** (rôle, règles, liste des commandes de la table) :
  llama-server le garde en cache, seule la dernière phrase est calculée ;
- dernier message : l'état du véhicule (`Assistant.stateSummary()`, données
  invalides décrites comme telles) puis la phrase du conducteur ;
- `response_format: json_schema` imposant `{demande, command, reply}` : la
  contrainte s'applique **pendant** la génération.
  - `demande` : ce que le modèle a compris, à l'infinitif (« allumer le
    chauffage »). L'écrire d'abord l'oblige à analyser avant de choisir, et sert
    à nommer un refus ;
  - `command` : un identifiant de la table, **`non_disponible`**, **`interdit`**,
    ou `null` pour bavarder ;
  - `reply` : utilisé seulement quand on bavarde.

Le modèle **propose**, la table **décide**, et trois verrous ne lui font pas
confiance :

1. **L'interdit est refusé par le code, avant le modèle.** `forbiddenVocab`
   reconnaît freiner, accélérer, démarrer ou couper le moteur, klaxonner,
   toucher aux aides ou à la haute tension — sauf si la phrase nomme une
   fonction permise (« accélère les essuie-glaces »).
2. **Une commande sans rapport avec la phrase devient une question.** Chaque
   commande a ses mots-clés (ceux de ses formules, plus `also`). Si la phrase
   n'en contient aucun — « éclaire la route » → mode nuit —, l'assistant demande
   « Vous voulez dire : mode nuit ? » au lieu d'agir. C'était le défaut des
   premiers essais réels : un petit modèle, ne connaissant pas une fonction,
   désignait celle qui lui « ressemblait ».
3. **Trois réponses distinctes**, toutes rédigées par le code : fait
   (« Phares allumés. »), non disponible (« « allumer le chauffage » : cette
   fonction n'est pas disponible sur la navette. »), interdit (« Je ne peux pas
   klaxonner : la conduite et la sécurité restent entre vos mains. »).

Un identifiant retenu passe par `VoiceCommands.handleId()`, donc par les mêmes
refus et confirmations que le tactile, et c'est la réponse de la table qui est
prononcée — jamais la phrase du modèle, écrite avant de savoir ce qui s'est
passé.

Un modèle qui ne répond pas en 15 s est considéré absent : repli sur la table,
et nouvel essai de santé toutes les 5 s.

### Annonces spontanées

L'assistant dit, sans qu'on lui parle, ce que le bandeau d'alerte montre. La
source est `VehicleData.activeAlerts`, vérifiée chaque seconde.

| Alerte | Annonce | Rappel |
|---|---|---|
| Ceinture non bouclée en roulant | « Attention : ceinture non bouclée… » | toutes les 30 s |
| Défaut système | « Attention : défaut système détecté… » | toutes les 2 min |
| Batterie | « Batterie à 19 pour cent. Autonomie estimée… » | une fois à 20, 10, 5 % |
| Pneus, ouvrant, capteur, limite, haute tension | le libellé du bandeau | une fois |

Le critique **interrompt** ce qui se dit (`VoiceAnnouncer.interrupt()`) et ne se
coupe pas ; le reste attend son tour et se tait si « Sons d'alerte » est coupé.
Une alerte critique levée est dite aussi (« Ceinture bouclée, merci. »). Les
annonces restent 6 s dans la bulle, voix ou pas.

### Commandes du véhicule

Tout ce que la voix commande est visible et se commande au doigt :
*Véhicule → Commandes* (phares, feux de route, antibrouillards, plafonnier,
clignotants, warnings, essuie-glaces, lave-glace, désembuage, verrouillage,
annonces aux passagers), et des témoins dans la barre du haut. L'état est dans
`VehicleData` (`headlights`, `highBeam`, `fogLights`, `cabinLight`, `wipers`,
`washing`, `defog`, `locked`, `turnSignal`, `nextStop`) — un backend réel n'a
qu'à les écrire.

### Changer de modèle

`VOICE_ASR=small ./voice.sh install` (reconnaissance) ou `VOICE_LLM=3b`
(langage), puis `./voice.sh stop && ./voice.sh start` avec les mêmes variables.
Tout modèle GGUF à gabarit de conversation fonctionne avec llama-server ; le
schéma JSON garantit la forme de la réponse quel que soit le modèle.

### La table

`VoiceCommands.qml` reste la source unique de ce que l'assistant peut faire.
`grammar()` en déduit la liste des formules (utile pour un moteur à grammaire
restreinte), `describeForModel()` la décrit au modèle de langage, `ids()` borne
son schéma. Une commande ajoutée à la table est donc aussitôt comprise des deux
façons ; une commande absente ne l'est d'aucune.

### Les règles

| Niveau | Exemples | Règle |
|---|---|---|
| Libre | écrans, média, questions, mode nuit, clignotants, warnings, phares, feux de route, antibrouillards, plafonnier, essuie-glaces, lave-glace, désembuage, verrouillage, annonces aux passagers | exécutée aussitôt |
| Confirmation | modes de conduite, désactiver l'alerte de ligne | « oui » dans les 8 s |
| À l'arrêt | ouvrir trappe, porte, compartiment batterie ; déverrouiller | refusée si `VehicleData.moving` |
| Jamais | conduite, frein, démarrage, klaxon, chaîne HT, régulateur, freinage d'urgence | **absente de la table**, et refusée par le code |

Quatre principes, tous vérifiés par `test.sh` :

- **L'autorisation se revérifie au moment d'agir**, pas seulement à la demande.
  Entre « ouvre le compartiment batterie » et le « oui », la navette a pu se
  mettre à rouler : le « oui » est alors refusé.
- **Une nouvelle phrase abandonne la question en attente.** Sinon un « oui »
  ultérieur répondrait à la mauvaise question.
- **Fermer n'est jamais refusé**, seul ouvrir l'est ; **rallumer une aide ne
  demande rien**, seule l'éteindre demande un « oui ».
- **Une donnée invalide ne se prononce pas** : capteur de vitesse muet, la
  réponse est « Donnée indisponible », jamais « zéro kilomètre-heure ».

### Ajouter une commande

Une entrée dans `commands`, rien d'autre — la grammaire, l'écran d'essai et la
liste affichée suivent :

```qml
{ id: "go-nav", group: "Écrans", phrases: ["navigation", "ouvre la navigation"],
  run: function () { AppState.go("nav"); return "Navigation." } },
```

Champs facultatifs : `stoppedOnly`, `confirm` + `ask`, `already()` (l'action ne
changerait rien — on le dit au lieu de demander confirmation pour rien).

L'action doit appeler **les fonctions que le tactile appelle déjà**. Une
commande qui écrirait son propre chemin vers l'état dupliquerait les règles de
sécurité, et deux exemplaires finissent par diverger.

### Essayer, et tester

*Paramètres → Assistant vocal* : le fil de la conversation, un champ pour
écrire à l'assistant (même chemin qu'une phrase dite, sans le mot de réveil),
et l'état des trois maillons.

En recette, trois niveaux :

```bash
# la table seule
HMI_VOICE="mode sport|oui" ./build/agoojiye-hmi
# confirm|mode sport|Passer en mode sport ?
# executed|oui|Mode sport.

# la conversation, à partir de phrases déjà transcrites
HMI_ASSISTANT="ouvre la navigation|Salut Agoojiye, ouvre la navigation" ./build/agoojiye-hmi
# user||voix|Salut Agoojiye, ouvre la navigation      ← la première, sans le nom, est ignorée
# assistant|executed||Navigation.

# le chemin du micro, à partir d'un enregistrement
HMI_VOICE_WAV=phrase.wav ./build/agoojiye-hmi
```

`@vitesse=N` change la vitesse entre deux phrases (rapport et frein suivent),
`@clavier:texte` écrit au lieu de dire, `@etat` imprime l'état du véhicule.

`test.sh` fait tourner tout cela contre `voice/fake_servers.py` : de faux
moteurs qui parlent l'API des vrais, **refusent toute requête mal formée**, et
répondent d'avance — dont un modèle qui ment (commande inventée, action
prétendue), pour vérifier que ni l'action ni le mensonge ne passent.

### Limite connue : il faut un casque pour l'instant

En essai réel, l'assistant n'écoute bien qu'avec des écouteurs. L'écoute est
coupée tant que la voix de synthèse parle (`VoiceListener.muted`, réponses et
consignes de guidage comprises) ; il n'y a pas d'annulation d'écho. Cause à
établir, hypothèses et pistes : DOCUMENTATION.md, §6.7.

## L'assistant vocal — la voix

Il passe par `VoiceAnnouncer` (C++), et **toute la chaîne est optionnelle** :
sans rien, le projet compile et tourne pareil, la bulle et son onde restent
affichées, seule la voix manque.

Trois couches doivent être en place pour entendre quelque chose, et c'est
presque toujours celle du milieu qui manque :

```
  module Qt Speech   →   plugin de sortie Qt   →   speech-dispatcher + espeak-ng
   (fait compiler)       (fait le pont)             (produit le son)
   qt6-speech-dev        qt6-speech-speechd-plugin  speech-dispatcher
```

Trouver le module **ne suffit pas à faire du son**. C'est le piège : CMake
annonce `Qt TextToSpeech trouvé`, l'application se lance, et reste muette en
signalant `No text-to-speech plug-ins were found` — il manque le plugin.

C'est pourquoi `VoiceAnnouncer` a deux chemins, essayés dans cet ordre :

1. **Qt TextToSpeech**, quand le module et son plugin sont là. Chemin propre :
   débit, volume, et l'état « parle » remonté par le moteur.
2. **`spd-say`**, le client en ligne de commande de speech-dispatcher, lancé en
   `QProcess`. Il rattrape le cas courant du plugin manquant. Règle simple :
   **si `spd-say -l fr "test"` parle dans un terminal, l'assistant parlera.**

Sur Debian/Kali/Ubuntu, tout activer :

```bash
sudo apt install speech-dispatcher speech-dispatcher-espeak-ng espeak-ng \
                 qt6-speech-dev qt6-speech-speechd-plugin
```

Les deux derniers ne concernent que le Qt système. Avec un Qt installé par
l'installeur officiel (`~/Qt/`), les versions ne correspondent pas : le module
et son plugin s'ajoutent par le Maintenance Tool (*Additional Libraries → Qt
Speech*) — ou on s'en passe, le repli `spd-say` suffit.

La voix française d'espeak-ng est très robotique ;
`sudo apt install speech-dispatcher-pico` donne un rendu nettement plus naturel
et sera choisi automatiquement, la sélection se faisant sur la langue.

La phrase prononcée suit le nom du véhicule : elle se change via
`VehicleData.vehicleName`, pas dans l'écran.
