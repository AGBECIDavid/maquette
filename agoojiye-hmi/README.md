# AGOOJIYE HMI

Interface embarquée de la navette électrique AGOOJIYE. Qt 6 / QML, sans
dépendance à un GPU : tout est dessiné en Canvas 2D et en dégradés, pour que le
rendu soit identique sur une cible embarquée en rendu logiciel.

Ce fichier suffit pour démarrer. Pour le reste :
[DOCUMENTATION.md](DOCUMENTATION.md) (technologies, architecture, exécution,
cible matérielle), [BACKEND.md](BACKEND.md) (brancher le vrai véhicule),
[AUDIT.md](AUDIT.md) (audit de sécurité et de qualité, ce qui reste à faire),
[TIERS.md](TIERS.md) (composants tiers et licences),
[TABLETTE.md](TABLETTE.md) (installer sur la tablette, brancher véhicule et GPS) et
[CARTE-3D.md](CARTE-3D.md) (carte 3D : les deux options, celle retenue, pourquoi).

`AGOOJIYE-HMI-Documentation.pdf` est la même documentation mise en page, pour
la lire hors ligne ou l'imprimer. Elle est **figée à la révision indiquée sur
sa couverture** : le fichier Markdown reste la source, le PDF ne se met pas à
jour tout seul. **Il date d'avant l'assistant conversationnel, la carte et
l'audit** : pour ces sujets, lire les fichiers Markdown.

## Sur la tablette de la navette

La version qui va sur la tablette (Linux, Core i5) est la **version de
production** : sans simulateur, plein écran, données du véhicule et vrai GPS.
Tant que le véhicule n'est pas relié, ses valeurs s'affichent « - - » —
jamais de valeur inventée.

```bash
./installer-tablette.sh        # teste sur la tablette, installe, lance au démarrage
```

Tout est expliqué dans [TABLETTE.md](TABLETTE.md) : installation, GPS, et
comment le véhicule envoie ses données (port 7700, une ligne JSON par trame).

**La tablette est sous Android ?** C'est une application `.apk`, avec les mêmes
écrans : [ANDROID.md](ANDROID.md). `./android.sh infos` dit quelle version
convient à la tablette branchée.

## Démarrer

```bash
git clone git@github.com:AGBECIDavid/maquette.git
cd maquette/agoojiye-hmi
./run.sh
```

`run.sh` configure, construit, puis lance. S'il manque une dépendance, il la
nomme avec la commande qui l'installe. Sur Debian / Ubuntu / Kali :

```bash
sudo apt install build-essential cmake \
                 qt6-base-dev qt6-declarative-dev \
                 qml6-module-qtquick qml6-module-qtquick-controls \
                 qml6-module-qtquick-shapes qml6-module-qtquick-window \
                 qt6-multimedia-dev     # micro de l'assistant — facultatif
```

Si votre Qt vient de l'installeur officiel plutôt que du système :

```bash
CMAKE_PREFIX_PATH=$HOME/Qt/6.8.3/gcc_64 ./run.sh
```

## Vérifier que rien n'est cassé

```bash
./test.sh
```

Pas besoin d'écran : Qt tourne en mode *offscreen*. Treize étapes, environ
cinq minutes ; `./test.sh --sans-production` saute la dernière (la
construction du binaire de production) quand on itère. Le script échoue si un
avertissement QML apparaît, si un des 40 panneaux ne s'affiche pas, si l'état
véhicule viole une règle physique sur 30 s de simulation (frein de
stationnement en roulant, vitesse qui se téléporte, autonomie négative), ou si
une panne injectée ne remonte pas jusqu'au bandeau d'alerte, si
l'assistant vocal exécute une commande qu'il devait refuser, ou si la
conversation sort de ses règles. La recette n'ouvre jamais le micro et ne parle
pas aux moteurs vocaux qui tourneraient sur la machine : elle a les siens, faux.

Le relevé passe le simulateur en mode déterministe : sans cela les durées de
phase sont tirées au hasard, et le test réussirait ou échouerait selon le
tirage plutôt que selon l'état du code.

C'est ce qui attrape les vraies régressions : une dépendance circulaire ou une
propriété inconnue ne casse pas la compilation, mais fait s'effondrer une mise
en page en silence.

Pour regarder le résultat :

```bash
./test.sh --keep /tmp/captures
```

À lancer avant chaque `git push`.

## Où se trouve quoi

```
qml/
  Main.qml            coque : barre du haut, écrans, barre du bas
  AppState.qml        état d'interface — écran courant, sections, préférences
  VehicleData.qml     ← LE point de branchement du backend
  Theme.qml           couleurs, polices
  VoiceCommands.qml   ce que l'assistant vocal a le droit de faire
  Assistant.qml       la conversation : réveil, dialogue, modèle de langage
  components/         briques réutilisées par tous les écrans
  screens/            un fichier par écran
navigation.cpp        la navigation : position, itinéraire, guidage
mapdata.cpp           la carte : accroche à la route, calcul d'itinéraire
mapview.cpp           la carte dessinée
map/lieux.json        ← les destinations de la carte, tenues par l'équipe
map.sh, map/          la carte OpenStreetMap de la GDIZ, embarquée
voicelistener.cpp     l'oreille : micro, détection de parole
voice.sh, voice/      moteurs vocaux locaux, et leurs faux pour la recette
assets/               polices, rendus 3D du véhicule
tools/render/         chaîne de rendu du modèle GLB vers les images
```

## Trois choses à savoir avant de toucher au code

**Trois couches, une direction : source → état → interface.**
`VehicleSimulator.qml` produit, `VehicleData.qml` détient, les écrans lisent.
Aucune valeur métier n'est écrite dans un écran. Brancher le vrai véhicule, c'est
couper le simulateur et alimenter `VehicleData` — voir [BACKEND.md](BACKEND.md).

**Une donnée absente s'affiche `- -`, jamais une valeur inventée.**
`VehicleData.valid("speed")` et `reading()` portent cette notion, et un signal
manquant lève une alerte de lui-même.

**La navigation passe par `AppState.go()`, et par lui seul.** Sept destinations
dans la barre du bas, décrites dans `navSections`. La séquence de démarrage
n'est pas un écran : elle n'a pas de clé de navigation, donc aucun bouton ne
peut la rejouer.

**Pas de shaders, pas d'effets graphiques.** `Glow`, `BatteryArc`, `Vignette`
sont dessinés à la main en Canvas. C'est délibéré : la cible embarquée n'a pas
forcément d'accélération matérielle, et un `ShaderEffect` y disparaîtrait sans
prévenir.

## Mode démo

Par défaut, le programme est une **démonstration** : `VehicleSimulator`, un
modèle physique (accélération bornée, bilan d'énergie, thermique), fait vivre
la maquette sans véhicule, et la barre du haut affiche « DÉMO ».

Pour le véhicule, on construit le **binaire de production** : le simulateur et
les outils de recette n'y sont pas désactivés, ils en sont absents.

```bash
cmake -S . -B build-production -DCMAKE_BUILD_TYPE=Release -DAGOOJIYE_PRODUCTION=ON
cmake --build build-production -j
./build-production/agoojiye-hmi --diagnostic     # dit ce qu'est ce binaire
```

## Rejouer un scénario

Le scénario se passe en argument, pas en variable d'environnement : il n'y a
aucun nom à retenir, et `./run.sh --help` les liste tous.

```bash
./run.sh 00000        # chaîne haute tension saine
./run.sh 01000        # batterie de traction en défaut → contournable
./run.sh 10000        # isolement châssis → démarrage refusé
./run.sh 11111        # toute la chaîne au tapis

./run.sh tyre         # pression des pneus        ./run.sh sensor   # capteur muet
./run.sh belt         # ceinture non bouclée      ./run.sh fault    # défaut système
./run.sh battery      # batterie critique
./run.sh gps          # GPS perdu en roulant      ./run.sh gps-froid # démarrage sans GPS

./run.sh 01000 tyre   # les deux à la fois
```

Un argument mal tapé est refusé avec la liste des valeurs valides, plutôt
qu'absorbé en silence — au niveau du shell, une faute de frappe est délibérée.

## La carte

L'écran **Navigation** montre la zone industrielle de Glo-Djigbé (GDIZ), tirée
d'OpenStreetMap et embarquée : rien ne passe par le réseau. « Où allez-vous ? »,
une destination, jusqu'à trois itinéraires à comparer, « Démarrer » — puis le
guidage, consignes dites à voix haute, comme une application de GPS. Sans
destination, la navette simulée fait le tour de la zone.

Le bouton **2D / 3D** fait basculer la carte en perspective, bâtiments en
volume, avec le véhicule lui-même à la place de la flèche ; c'est la vue par
défaut pendant un guidage. Dessinée sans GPU, comme le reste :
[CARTE-3D.md](CARTE-3D.md) dit pourquoi et comment.

```bash
./map.sh fetch        # retélécharger la zone depuis OpenStreetMap (rapport + aperçu)
./map.sh build        # après avoir modifié map/lieux.json (les destinations)
```

Les destinations sont dans `map/lieux.json`, un fichier à compléter par
l'équipe (noms des usines, des portes…). Brancher le vrai GPS :
[BACKEND.md](BACKEND.md), §« La carte et le GPS ».

## Parler à la navette

```bash
./voice.sh install       # une fois : compile les moteurs, télécharge les modèles (1,2 Go)
./run.sh --voix          # lance les moteurs, puis l'interface
```

Puis : **« Salut Agoojiye »**, et ce que vous voulez, avec vos mots —
« allume les phares », « lance l'essuie-glace », « mets le clignotant à
droite », « quelle est mon autonomie ? », « tu peux passer en sport ? ». Elle
répond à voix haute, fait ce qui est faisable, dit ce qui n'existe pas et ce
qui est interdit. « Merci » clôt la conversation. Elle prévient aussi d'elle-même :
ceinture non bouclée, défaut système, batterie faible.
Le bouton micro de la barre du haut remplace le nom quand il y a du bruit.

Tout tourne sur la machine : reconnaissance par whisper.cpp, compréhension par
un petit modèle de langage (llama.cpp). Le modèle ne fait rien lui-même — il
propose une commande, la table de `VoiceCommands.qml` décide, avec les mêmes
refus qu'au doigt.

Sans les moteurs, l'assistant reste utilisable : *Paramètres → Assistant
vocal*, au clavier. Détails : [BACKEND.md](BACKEND.md).

## Outils de recette

```bash
HMI_TRACE=30 ./build/agoojiye-hmi                    # état véhicule en CSV, 30 s
HMI_VOICE="mode sport|oui" ./build/agoojiye-hmi       # la table de commandes seule
HMI_ASSISTANT="Salut Agoojiye|monte le son" ./build/agoojiye-hmi   # la conversation
./voice.sh test                                      # les vrais moteurs, sans micro
```

Les variables `HMI_HV` et `HMI_FAULT` restent lisibles par le binaire ; les
arguments de `run.sh` ne font que les poser pour toi.

## Chaîne haute tension

Cinq organes contrôlés au démarrage : isolement châssis/HT, batterie de
traction, BMS, OBC, moteur. Un chiffre par organe dans
`VehicleSimulator.hvTestPattern` — `0` conforme, `1` en défaut.

Un défaut ouvre un écran de diagnostic rouge à la place du tableau de bord.
**Le défaut d'isolement bloque le démarrage** et ne se contourne pas : un
circuit haute tension en contact avec la caisse met les passagers sous tension.
Voir [BACKEND.md](BACKEND.md).
