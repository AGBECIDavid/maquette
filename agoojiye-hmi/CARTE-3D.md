# Carte 3D — décision d'architecture

Décision du 16 novembre 2026. État : **validée, développement à venir**. Ce
document dit ce qui est demandé, les deux façons de le faire, celle qui est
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
par pas de 5° (lissé par un fondu entre deux images).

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

## Plan de réalisation (B)

1. **Images de la navette** : 72 vues détourées depuis le modèle, à
   l'inclinaison de la caméra 3D ; une variante grisée pour « position perdue ».
2. **Perspective dans `MapView`** : projection du sol, routes et itinéraire au
   sol, bâtiments extrudés triés par distance, horizon et ciel en dégradé,
   étiquettes des lieux redressées.
3. **Bouton 2D / 3D** près de la boussole ; bascule animée (la carte
   s'incline) ; choix mémorisé ; 3D par défaut en guidage.
4. **Gestes inchangés** : glisser, zoomer, recentrer, toucher un lieu, appui
   long — dans les deux vues.
5. **Recette** : captures des deux vues, bascule pendant un guidage, et un
   budget de temps de dessin pour la 3D (à fixer après la première mesure).

## Ce qui n'est pas encore connu

- **Le temps de dessin de la vue 3D.** La 2D prend 4 à 25 ms par image selon
  la machine ; la 3D dessinera davantage (faces des bâtiments). Il sera mesuré
  dès la première version, et sur la cible quand elle existera.
- **Le rendu des 72 images** dépend de l'outil `tools/render/`, qui tourne
  dans un navigateur sans GPU : à vérifier à cette résolution et à ce nombre
  de vues.
