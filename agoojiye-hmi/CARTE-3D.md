# Carte 3D — décision d'architecture

Décision du 16 novembre 2026. État : **option B réalisée** (voir « Ce qui a
été fait » en fin de document). Ce document dit ce qui est demandé, les deux façons de le faire, celle qui est
retenue pour le moment, pourquoi, et ce qui ferait changer d'avis.

## Ce qui est demandé

- Deux vues de la même carte dans l'écran Navigation, et un bouton **2D / 3D**
  pour passer de l'une à l'autre.
- En 3D : la carte en perspective, bâtiments en volume, caméra derrière la
  navette comme sur un GPS de voiture.
- En 3D, la navette n'est plus une flèche : c'est **le véhicule AGOOJIYE**,
  orienté selon son cap.
- La 2D reste la carte actuelle. Position, itinéraire et guidage sont les
  mêmes dans les deux vues : seul le dessin change.

Comportement retenu : **3D par défaut pendant un guidage, 2D le reste du
temps** ; le bouton permet de changer à tout moment, et le choix est mémorisé.

## Les deux options

### A. Vraie 3D — Qt Quick 3D

Un moteur 3D : la zone devient une scène (sol, bâtiments, véhicule), éclairée,
vue par une caméra libre. Le modèle 3D de la navette est chargé tel quel.

### B. 3D dessinée, sans GPU — retenue

La perspective est calculée par notre moteur de carte et dessinée au QPainter,
comme la 2D : sol incliné, routes et itinéraire posés au sol, bâtiments
extrudés et dessinés du plus loin au plus proche. La navette est une série
d'images rendues à l'avance depuis le vrai modèle 3D, sous 72 angles (tous les
5°) ; l'image affichée est celle qui correspond au cap.

### Comparaison

| | A. Qt Quick 3D | B. 3D dessinée |
|---|---|---|
| Matériel | **GPU obligatoire** ; sans lui, rien ne s'affiche | aucun : même rendu logiciel que le reste de l'IHM |
| Licence | **GPL v3 ou licence commerciale Qt** — Qt Quick 3D n'est pas disponible sous LGPL | rien de nouveau (LGPL, comme aujourd'hui) |
| La navette | modèle 3D réel, éclairé, visible sous tout angle | images du même modèle, sous 72 caps, à inclinaison fixe |
| Caméra | libre : inclinaison, rotation, survol | inclinaison fixe (celle des images de la navette) ; cap et zoom libres |
| Rendu | lumières, ombres portées, matériaux | aplats et dégradés ; pas d'ombres portées |
| Poids embarqué | le modèle (54 Mo aujourd'hui, à alléger) | 72 images détourées (quelques Mo, à mesurer) |
| Recette sans écran | à vérifier : le rendu 3D « offscreen » dépend du pilote | identique à l'existant |
| Travail | intégration d'un nouveau module, pipeline de modèle, repli sans GPU à écrire quand même | un mode de dessin de plus dans `MapView` |

## Pourquoi B, pour le moment

1. **Le matériel de la navette n'est pas choisi.** Toute l'IHM tient une règle
   depuis le début : rien n'exige de GPU, parce qu'une cible embarquée peut ne
   pas en avoir, et qu'un effet GPU y disparaît sans prévenir (DOCUMENTATION.md,
   « Le rendu »). A casserait cette règle pour un seul écran — et il faudrait
   de toute façon écrire B comme solution de repli.
2. **La licence.** Qt Quick 3D sous GPL v3 obligerait à publier tout le
   logiciel de la navette sous GPL ; sinon il faut acheter la licence
   commerciale Qt. C'est une décision d'entreprise, pas une décision de
   développeur, et elle n'est pas prise (TIERS.md).
3. **Rien n'est perdu.** La carte, l'itinéraire, le guidage et la position
   vivent dans `MapData` et `Navigation`, qui ne dessinent rien. Passer de B à
   A plus tard, c'est remplacer le dessin, pas le reste.

Ce que B coûte, et qu'on accepte : pas de rotation libre de la caméra autour
du véhicule, pas d'ombres ni d'éclairage réaliste, et une navette qui tourne
par pas de 5°.

## Ce qui ferait passer à A

Les trois conditions ensemble :

- le matériel retenu a un GPU, avec un pilote que Qt sait utiliser (`eglfs`) ;
- l'équipe a choisi sa licence Qt (commerciale, ou GPL assumée pour tout le
  logiciel embarqué) ;
- le rendu de B est jugé insuffisant sur l'écran réel.

## Ce que l'on sait des données

- **Hauteurs des bâtiments : absentes.** Les 251 bâtiments de l'extrait
  OpenStreetMap n'ont ni hauteur ni nombre d'étages. Elles seront **estimées**
  par type et par emprise au sol (hangars d'usine 8 à 12 m, petits bâtiments
  3 à 6 m), et marquées comme telles. Des hauteurs réelles pourront être
  ajoutées dans un fichier tenu par l'équipe, comme `map/lieux.json`.
- **Modèle du véhicule :** `project/vehicle/*.glb`, 54 Mo, produit avec un
  outil de génération 3D. Avec B il n'est pas embarqué : `tools/render/` (déjà
  utilisé pour les images des autres écrans) en tire les 72 vues. Les
  conditions d'usage commercial de ce modèle restent à vérifier (TIERS.md).

## Ce qui a été fait (B)

| | |
|---|---|
| Bouton **2D / 3D** | près de la boussole ; il affiche la vue vers laquelle il mène. La carte bascule en 0,8 s au lieu de sauter |
| Choix mémorisé | par usage : en guidage (3D par défaut) et hors guidage (2D par défaut) |
| Aperçu des itinéraires | **toujours à plat** : comparer des trajets se fait vu de dessus ; essayé en perspective, c'était moins lisible |
| Sol | zones, routes à leur largeur réelle, itinéraire en ruban sur la chaussée |
| Bâtiments | 251 volumes, hauteurs estimées, dessinés du plus loin au plus proche |
| Lointain | horizon, ciel et brume : sans elle, 6 km de carte s'écraseraient en une bande illisible |
| Véhicule | 72 vues du modèle 3D (0,7 Mo au total), choisies selon le cap ; ombre au sol ; anneau bleu (GPS), orange en tirets (position estimée), véhicule gris (position perdue) |
| Gestes | inchangés dans les deux vues ; un toucher désigne le point dessiné sous le doigt à moins de 50 cm (vérifié par la recette) |

### Comment c'est fait

Le sol est un plan : le projeter à l'écran est une homographie. Routes et
zones sont des polygones en coordonnées de carte (le contour de chaque route
à sa largeur réelle est calculé une fois), coupés au bord du champ puis
projetés point par point (`MapView::groundPieces`). Seuls les bâtiments et le
véhicule ont une hauteur.

**Une impasse à connaître :** la première version confiait l'homographie à
QPainter (`QTransform` projectif). Le dessin était juste, mais prenait
**250 ms à 2,5 s par image**. Projeter soi-même et dessiner sans
transformation donne le même résultat en quelques dizaines de millisecondes.

### Mesures

Dessin complet de la carte, rendu logiciel, machine de recette (4 cœurs) :

| Vue | Temps par image |
|---|---|
| 2D | 14 à 18 ms |
| 3D, hors guidage | 24 à 27 ms |
| 3D, en guidage | 27 à 32 ms |

La recette refuse plus de 40 ms en 2D et 70 ms en 3D. **Sur la cible
embarquée, rien n'est mesuré** : c'est la première chose à faire quand elle
existera (`HMI_NAV="vue=3d|@rendu=20"`).

### Refaire les images du véhicule

```bash
cd tools/render
npm install three playwright
cp ../../project/vehicle/*.glb model.glb
node shoot.js sortie --turntable                 # 72 vues, 3 à 4 minutes
python3 optimize.py sortie ../../agoojiye-hmi/assets/images/navette
```

L'inclinaison des prises de vue (`TURNTABLE.el` dans `shoot.js`) et celle de
la caméra de la carte (`kElevation` dans `mapview.cpp`) doivent rester
égales : 28°. Si le cadrage change, les deux constantes `kSpriteLength` et
`kSpriteGroundY` de `mapview.cpp` sont à remesurer.

### Limites

- Les hauteurs des bâtiments sont **estimées** d'après leur emprise au sol.
- Le véhicule tourne par pas de 5°, sans fondu entre deux vues : visible
  seulement carte fixe, nord en haut ; en guidage la caméra le suit de
  l'arrière et la vue ne change presque pas.
- Un bâtiment très long vu de près peut en recouvrir un autre à tort
  (tri par distance, pas de tampon de profondeur).
- Vérifié sans écran seulement : gestes et fluidité réelle restent à essayer
  sur un écran tactile.

## Ce qui n'était pas connu au moment de la décision

- Le temps de dessin de la vue 3D : mesuré depuis, voir « Mesures ».
- La tenue de l'outil de rendu sur 72 vues : il les produit en 3 à 4 minutes,
  sans GPU.
