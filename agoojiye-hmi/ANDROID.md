# AGOOJIYE sur une tablette Android

Les mêmes écrans, la même carte et le même guidage que sur Linux, dans une
application Android (`.apk`). Comme sur la tablette Linux, c'est la **version
de production** : pas de simulateur, « - - » tant que le véhicule ne parle pas.

## Quelle version prendre ?

Branchez la tablette au PC (voir plus bas) et lancez :

```bash
./android.sh infos
```

| La tablette dit | Prendre |
|---|---|
| processeur ARM (`arm64-v8a`, `armeabi-v7a`) | l'application Android (ce guide) |
| processeur Intel (`x86_64`), et on garde Android | l'application Android : elle marche aussi |
| processeur Intel, et on a le droit d'effacer Android | Linux est possible : [TABLETTE.md](TABLETTE.md) |

Il faut **Android 6 ou plus**.

## Installer

1. **Débogage USB** (une seule fois). Sur la tablette : Paramètres → À propos →
   toucher 7 fois « Numéro de build », puis Options pour les développeurs →
   « Débogage USB ». Brancher le câble, accepter la fenêtre qui s'affiche.
2. **Sur le PC** : `sudo apt install adb`
3. **Prendre l'.apk.** GitHub le fabrique et l'essaie à chaque poussée : dépôt
   `maquette` → Actions → « Application Android » → dernier passage vert →
   Artifacts → `agoojiye-hmi-android`. Décompresser le `.zip`.
4. **Installer** : `./android.sh installer agoojiye-hmi.apk`
5. Sur la tablette, **accepter la localisation**, « position exacte ». C'est le
   GPS ; sans elle, la carte reste en « recherche GPS ».

On peut aussi copier l'`.apk` sur la tablette et l'ouvrir : Android demande
alors d'autoriser les applications « de source inconnue ».

## Essayer

```bash
./android.sh vehicule            # un faux véhicule, envoyé par le câble USB
./android.sh capture ecran.png   # photo de l'écran de la tablette
./android.sh journal             # messages de l'application
```

Avec `vehicule`, le tableau de bord se remplit. En l'arrêtant (Ctrl+C), la
tablette affiche « Liaison véhicule perdue » 2 secondes après.

Le GPS s'essaie **dehors** : le premier point peut prendre quelques minutes.

## Démarrer tout seul sur AGOOJIYE

Appuyer sur le bouton d'accueil d'Android : la tablette demande quelle
application utiliser. Choisir **AGOOJIYE → Toujours**. Elle s'ouvre alors au
démarrage, et le bouton d'accueil y ramène.

Pour revenir en arrière : Paramètres → Applications → Applications par défaut →
Écran d'accueil.

Ce n'est pas un verrouillage : on peut toujours ouvrir les paramètres
d'Android. Pour l'empêcher, il faudra le mode « propriétaire de l'appareil »
d'Android, à décider avec l'équipe.

## Ce qui change par rapport à Linux

| | Linux | Android |
|---|---|---|
| GPS | gpsd | le GPS d'Android, satellites seulement (`gpssource.cpp`) |
| Voix qui parle | speech-dispatcher | le moteur vocal d'Android, en français s'il est installé |
| Voix qui écoute | whisper + modèle de langage, en local | **pas encore** : les commandes se tapent (Paramètres → Assistant vocal) |
| Véhicule | port 7700 de la tablette | pareil, voir ci-dessous |
| Démarrage | ouverture de session | application d'accueil |
| Veille | réglée par l'installateur | l'écran reste allumé tant que l'application est ouverte |
| Bouton retour | — | ramène à l'accueil, ne ferme pas l'application |

L'application demande la localisation et c'est tout. Elle ne demande pas le
micro. La permission « réseau » sert à la prise du véhicule, qui n'écoute que
la tablette elle-même : elle n'envoie rien sur internet.

## Ce qui reste à décider : relier la navette

Le protocole est celui de [TABLETTE.md](TABLETTE.md), § « Brancher le
véhicule ». Mais la prise n'écoute que `127.0.0.1` : le programme qui parle au
bus CAN doit donc tourner sur la tablette, ou passer par le câble USB (c'est ce
que fait `./android.sh vehicule`).

Si la navette se relie par **Wi-Fi**, il faudra ouvrir la prise au réseau. Ce
n'est pas fait exprès : n'importe qui sur le même Wi-Fi pourrait alors envoyer
une fausse vitesse au conducteur. Il faudra d'abord un code partagé entre la
navette et la tablette. À faire quand l'équipe aura choisi la liaison.

## Fabriquer l'.apk sur son PC

Inutile pour essayer : GitHub le fait. Sinon, avec Java 17, `ninja-build` et
environ 10 Go libres :

```bash
./android.sh preparer      # Qt 6.5.3 pour Android, SDK et NDK de Google
./android.sh construire    # → build-android/agoojiye-hmi.apk
```

`preparer` affiche les licences de Google : c'est à vous de les accepter.

**La signature.** Sans rien préciser, l'`.apk` est signé avec une clé d'essai,
propre à la machine qui le fabrique. Il s'installe, mais ne se distribue pas,
et Android refuse de remplacer un `.apk` par un autre signé ailleurs
(désinstaller d'abord). Pour une vraie livraison, créer la clé de l'équipe, la
garder hors du dépôt, et construire avec `AGOOJIYE_KEYSTORE` et
`AGOOJIYE_KEYSTORE_PASS`. Augmenter aussi `QT_ANDROID_VERSION_CODE`
(CMakeLists.txt) à chaque livraison.

## En cas de problème

| Symptôme | Que faire |
|---|---|
| « aucune tablette trouvée » | câble USB de données (certains ne font que charger), débogage USB activé |
| « UPDATE_INCOMPATIBLE » | signature différente : `./android.sh desinstaller`, puis réinstaller |
| « NO_MATCHING_ABIS » | processeur non prévu : envoyer le résultat de `./android.sh infos` |
| « Recherche GPS » en continu | être dehors ; localisation activée ; autorisation « position exacte » |
| Aucune annonce parlée | Paramètres Android → Synthèse vocale : installer un moteur et la voix française |
| L'application se ferme | `./android.sh journal`, relancer, envoyer les lignes `AndroidRuntime` |
