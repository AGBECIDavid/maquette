# AGOOJIYE sur la tablette

Ce guide explique comment installer et utiliser l'interface sur la tablette de
la navette (Linux, processeur Intel Core i5). C'est la **version de
production** : pas de simulateur, pas de badge « DÉMO », rien d'inventé.

Pour une tablette sous **Android**, ce guide ne convient pas : voir
[ANDROID.md](ANDROID.md).

## En bref

```bash
./installer-tablette.sh          # tout, tests compris (≈ 10 min la première fois)
./installer-tablette.sh --verifier
```

Après l'installation, l'interface se lance toute seule à l'ouverture de
session, en plein écran.

## Ce que fait l'installateur

1. Installe les paquets : Qt 6, gpsd (le GPS), speech-dispatcher (la voix).
2. Lance `./test.sh` **sur la tablette** : 14 étapes, dont la construction de
   production et le mode tablette. Si un test échoue, rien n'est installé.
3. Copie la version de production dans `/opt/agoojiye-hmi/`.
4. Règle gpsd pour lire le GPS : récepteur USB (trouvé tout seul), ou GPS
   intégré (`/dev/gnss0`, `/dev/ttyACM0`, `/dev/ttyUSB0`).
5. Lance l'interface à l'ouverture de session.
6. Empêche l'écran de se mettre en veille ou de se verrouiller.
7. Vérifie : version de production, données réelles, carte chargée, GPS.

Il se lance avec le compte normal de la tablette (pas en root) : il demande le
mot de passe sudo quand il en a besoin.

| Option | Effet |
|---|---|
| `--sans-tests` | saute `./test.sh` (plus rapide, à éviter pour une livraison) |
| `--verifier` | vérifie seulement une installation existante |
| `--desinstaller` | retire l'interface et le lancement automatique |

## Ce qu'on voit sur la tablette

**Véhicule pas encore relié** (c'est le cas aujourd'hui) :

- les valeurs du véhicule s'affichent « - - » (vitesse, batterie, autonomie,
  températures, compteur…) ;
- un bandeau jaune dit « Véhicule non connecté » ;
- les écrans Véhicule, Conduite, ADAS et Entretien affichent « Véhicule non
  connecté » au lieu de valeurs par défaut ;
- les commandes du véhicule (phares, clignotants, modes) sont refusées, à
  l'écran comme à la voix : elles n'iraient nulle part ;
- au démarrage, pas de faux contrôle haute tension vert : « Connexion
  véhicule » s'affiche en rouge, puis « Véhicule non connecté ».

**La carte et le guidage fonctionnent** dès que le GPS a une position : ils
n'ont pas besoin du véhicule.

**Média et Téléphone** affichent « Bientôt disponible » : ils n'ont pas
encore de vraie source.

**Véhicule relié** : tout se remplit seul, sans rien changer à l'interface.
S'il se tait plus de 2 secondes, l'interface repasse en « - - » avec « Liaison
véhicule perdue » — elle ne garde jamais une valeur périmée à l'écran.

## Écran et tactile

- L'interface prend tout l'écran, quelle que soit sa résolution. Elle est
  dessinée pour 1600 × 900 et s'agrandit d'un bloc ; sur un écran 16:10
  (1920 × 1200, 1280 × 800) elle utilise la hauteur en plus.
- Avec un écran tactile, la flèche de la souris est cachée.
- Testé à 1600 × 900 et 1920 × 1200.

## Le GPS

L'interface lit le GPS par **gpsd** (`127.0.0.1:2947`), qui marche avec :

- un **récepteur USB** (le plus simple) : il suffit de le brancher ;
- le **GPS intégré** de la tablette s'il est vu par Linux comme `/dev/gnss0`
  ou un port série.

Vérifier :

```bash
gpspipe -w -n 10          # des lignes "TPV" avec "mode":3 = position reçue
cgps                      # vue en direct
```

Sans position (intérieur, pas de récepteur), la carte affiche « Recherche
GPS » et ne propose pas d'itinéraire depuis nulle part. Le premier fix peut
prendre quelques minutes dehors.

Certains GPS intégrés passent par le modem 4G (ModemManager) au lieu d'un
port : ils ne sont pas lus par gpsd sans réglage. Dans ce cas, le plus sûr
est un récepteur USB (u-blox, ~15 €).

## Brancher le véhicule

La tablette attend les données du véhicule sur **`127.0.0.1:7700`** (TCP,
boucle locale seulement). Le programme qui lit le bus CAN de la navette (la
« passerelle ») s'y connecte et envoie **une ligne JSON par trame**, au moins
toutes les secondes :

```json
{"speed": 23.5, "batteryLevel": 76, "driveGear": "D", "parkingBrake": false}
```

La tablette répond `ok` ou `erreur|raison`. Une trame refusée ne change rien
(même pas ses champs valides).

| Règle | Détail |
|---|---|
| Champs acceptés | la liste de `BACKEND.md`, § « Ce que contient VehicleData » (vitesse, batterie, pneus, températures, ouvrants, témoins…) |
| Types et bornes | vérifiés : `batteryLevel` entier de 0 à 100, `driveGear` parmi P R N D… |
| Ouvrants | `{"openings": {"Capot": true}}` |
| Chaîne haute tension | `{"hvFaults": {"isolation": false, "bms": true}}` |
| Capteur en panne | `{"quality": {"speed": "MISSING"}}` → « - - » pour ce signal |
| Une source à la fois | une deuxième connexion est refusée |
| Silence > 2 s | « Liaison véhicule perdue », retour à « - - » |

**Dans l'autre sens**, quand le conducteur demande quelque chose (phares,
clignotant, essuie-glaces, mode de conduite, ouvrants), la tablette envoie :

```json
{"commande": {"headlights": "on"}}
```

C'est une **demande** : la passerelle la transmet au véhicule, et c'est l'état
relu sur le bus, dans la trame suivante, qui s'affiche.

### Essayer sans la navette

```bash
python3 /opt/agoojiye-hmi/outils/faux_vehicule.py              # trames en continu
python3 /opt/agoojiye-hmi/outils/faux_vehicule.py --duree 10   # puis se tait
python3 /opt/agoojiye-hmi/outils/faux_gpsd.py --port 2948      # faux GPS (à côté de gpsd)
```

`faux_vehicule.py` est aussi un exemple court pour écrire la vraie passerelle.

## Démonstration et production

| | Démonstration (PC) | Production (tablette) |
|---|---|---|
| Construire | `./run.sh` | `./installer-tablette.sh` |
| Données | simulateur, badge « DÉMO » | véhicule (port 7700) et GPS (gpsd) |
| Fenêtre | 1600 × 900, déplaçable | plein écran |
| Outils de recette | présents | absents du binaire |

Les deux restent dans le projet : la démonstration sert aux présentations.

## L'assistant vocal sur la tablette

Facultatif. Il tourne sur le processeur (pas de carte graphique) :
`./voice.sh install` puis `./voice.sh start`. Sur un Core i5, la réponse
arrive en quelques secondes. Voir `README.md`, § assistant vocal.

## En cas de problème

| Symptôme | Vérifier |
|---|---|
| L'interface ne se lance pas | `/opt/agoojiye-hmi/agoojiye-hmi --diagnostic` |
| « Recherche GPS » en continu | `gpspipe -w -n 10` ; être dehors ; récepteur branché |
| « Véhicule non connecté » | normal tant que la passerelle n'existe pas ; sinon, est-elle lancée sur le port 7700 ? |
| Écran qui s'éteint | Paramètres → Énergie → jamais |
| Fenêtre au lieu du plein écran | session sans gestionnaire de fenêtres : l'interface prend quand même tout l'écran |
