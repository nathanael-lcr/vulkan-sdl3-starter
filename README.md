# Planète Vulkan + SDL3

Une visualisation 3D d'une planète procédurale avec continents, océans et
montagnes, construite à partir des six faces d'un cube projetées sur une sphère.
Chaque face possède un quadtree :
les patches proches de la caméra sont subdivisés. Le rendu est solide par
défaut ; un mode filaire coloré par niveau est disponible dans Dear ImGui.

## Prérequis

- Un compilateur C++20 (par exemple GCC), CMake 3.20 ou plus récent.
- SDL3 3.2 ou plus récent, avec ses fichiers de développement et sa configuration CMake.
- GLM et le compilateur de shaders `glslc`.
- Le chargeur et les en-têtes Vulkan, ainsi qu'un pilote Vulkan compatible
  avec l'affichage et un format de profondeur D32 ou D16 échantillonnable
  pour les ombres. Le Vulkan SDK peut fournir les composants de développement.
- Une session graphique fonctionnelle.
- Git et un accès réseau à la première configuration CMake pour télécharger
  Dear ImGui (version fixée dans `CMakeLists.txt`).

Par exemple, sous Arch Linux : `sudo pacman -S base-devel cmake git sdl3 glm shaderc vulkan-headers vulkan-icd-loader` ; installer également le pilote Vulkan adapté au GPU.
Sous Ubuntu, les noms et la disponibilité des paquets SDL3 dépendent de la version de la distribution.

## Compilation et lancement

Pour compiler et lancer une version optimisée avec symboles en une commande :

```sh
./dev.sh
```

Le script configure et compile dans `build/relwithdebinfo`, puis lance le programme.
Les arguments lui sont transmis : par exemple, `./dev.sh --frames 120`.
Pour lancer la compilation manuellement :

```sh
cmake -S . -B build/relwithdebinfo -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build/relwithdebinfo
./build/relwithdebinfo/vulkan_starter
```

Maintenir le **bouton droit de la souris sur la scène**, hors panneau ImGui,
pour orienter la caméra. Se déplacer avec **ZQSD**, **WASD** ou les **flèches**,
sans avoir à maintenir le bouton droit. Le clavier agit sur la caméra lorsque
la fenêtre est active et qu'ImGui n'utilise pas le clavier. **E/Espace** monte, **C/Ctrl** descend et
**Maj** accélère. Fermer la fenêtre ou appuyer sur Échap pour quitter. Pour un lancement court,
par exemple lors d'un test manuel, `./dev.sh --frames 120` quitte
après 120 images présentées.

La vitesse diminue près du sol et une collision approximative empêche la
caméra de le traverser. Ces deux options et la marge au sol sont réglables
dans le panneau ; désactiver la collision permet de traverser la planète.

## Sauvegarder une planète

Dans **Configurations**, saisir un nom puis cliquer sur **Sauvegarder**.
Sélectionner ensuite un nom dans la liste et cliquer sur **Charger** ; la liste
peut être actualisée après un changement extérieur. Un fichier existant n'est
remplacé que si **Autoriser l'écrasement** est coché.
Cette section se trouve dans l'onglet **Configs**.

Les noms acceptent 1 à 48 caractères ASCII : lettres, chiffres, `_` et `-`.
Le dossier exact est affiché dans le panneau. Sous Linux, il se trouve par
défaut dans `~/.local/share/vulkan-sdl3-starter/planete/presets/`, ou sous
`$XDG_DATA_HOME` si cette variable est définie. Les fichiers `.planet` sont
des fichiers texte versionnés ; les erreurs de lecture ou de validation sont
affichées sans modifier la configuration courante.

La configuration comprend le relief, les océans, les montagnes, l'atmosphère, les huit couches nuageuses,
le rendu, la lumière, le LOD et les réglages de déplacement. Elle ne contient pas la
position ni l'orientation de la caméra.

## Choix du GPU

Au démarrage, le programme affiche les GPU détectés par Vulkan et leur
compatibilité avec la fenêtre. Il choisit automatiquement un GPU dédié
compatible en priorité, puis un GPU intégré, puis les autres. Si plusieurs GPU
ont la même priorité, le premier énuméré est choisi.

```sh
./dev.sh --list-gpus       # liste les GPU sans lancer le rendu
./dev.sh --gpu 1           # choisit explicitement l'indice 1
./dev.sh --gpu 1 --frames 120
```

Les indices peuvent changer entre deux lancements. Un indice inexistant ou un
GPU incompatible provoque une erreur, sans revenir silencieusement à un autre.
Sur un portable hybride, il faut que le pilote Vulkan de la carte dédiée soit
installé et que celle-ci soit visible et puisse présenter vers la fenêtre.
Si elle n'apparaît pas, vérifier la configuration du pilote et du système
graphique (par exemple PRIME sur Linux) ; la sélection ne peut pas utiliser un
GPU que le chargeur Vulkan ne voit pas. Lister les GPU nécessite une session
graphique, car leur compatibilité est vérifiée avec une surface SDL.

Le programme signale les erreurs d'initialisation et les résultats Vulkan
inattendus sur la sortie d'erreur. Il reconstruit la swapchain après un
redimensionnement et attend lorsque la fenêtre est minimisée.

## Panneau de debug

Le panneau est organisé en onglets **Camera**, **Configs**, **Planete**,
**Surface**, **Ciel**, **Lumiere** et **LOD**. L'onglet caméra indique la position et une altitude approximative au-dessus du relief,
le temps par image,
le nombre de patches, lignes, nœuds visités et rejetés, le niveau maximal
atteint et le temps de génération CPU du quadtree. Il permet de modifier la
vitesse, le rayon, l'amplitude du relief, sa fréquence, sa graine, le nombre
d'octaves, la lacunarité et la persistance du bruit, la résolution de la grille,
la profondeur des jupes, la lumière et le mode de rendu. Les sections
**Continents et oceans** et **Montagnes** règlent la répartition des terres,
la profondeur des fonds, le niveau de la mer, les détails et les chaînes
montagneuses. Le niveau de la mer est relatif à l'amplitude du relief.
La **Frequence continents** règle la taille des grandes masses ; **Detail des
cotes**, **Frequence des cotes** et **Octaves des cotes** ajoutent séparément
des irrégularités près du niveau de la mer. Le bouton **Nouvelle planete
aleatoire** choisit une nouvelle graine sans modifier les autres réglages ;
sauvegarder la configuration permet de retrouver la même planète.
Pour obtenir un terrain sans grandes formes mais avec des détails, désactivez
les océans et réglez **Relief des continents**, **Amplitude detail principal**
et **Hauteur montagnes** à zéro. L'**Amplitude generale** doit rester non
nulle pour que les détails soient visibles.
**Abondance montagnes** passe de zéro montagne à des montagnes sur toutes les
terres ; leur hauteur et la taille des massifs restent indépendantes.
**Falloff montagnes** élargit la transition entre les zones montagneuses et
les autres reliefs. Les anciennes configurations conservent leur transition
d'origine lors du chargement.
Ces réglages et la section **Details fins** concernent le mode de relief
historique : ils sont masqués lorsque **Generation geomorphologique**
est cochée. Dans ce dernier mode, les réglages de la section
**Geomorphologie** contrôlent les chaînes tectoniques, l'érosion fluviale,
et les détails géologiques. Choisir **Etape affichee**
pour examiner les champs intermédiaires ; **Afficher le drainage** colore le
réseau calculé. La collision suit l'étape affichée. Les configurations
anciennes chargent le mode historique ; les nouvelles enregistrent le mode et
ses paramètres. Dans **Continents et oceans**, le bruit continental possède
son amplitude, sa fréquence, ses octaves, sa lacunarité et sa persistance :
il modifie les masses continentales avant la création des provinces et les
érosions. Son amplitude nulle le désactive. Ce bruit de valeur 3D multi-octaves
est continu sur la sphère, mais ses détails restent limités par la résolution
de simulation ; les fréquences trop fines sont progressivement filtrées.
Les anciens presets désactivent ce bruit pour préserver leur tracé.
Pour examiner les structures sans bruit ni détails ajoutés, mettre
**Amplitude bruit continental**, **Irregularite initiale** et **Details geologiques** à zéro.
Dans **Geomorphologie > Details rapproches (GPU)**, régler l'amplitude, la
fréquence, les octaves et l'atténuation par dérivées des détails de proximité.
Ils utilisent les dérivées cumulées du bruit, suivant l'approche d'Inigo
Quilez, et sont modulés par la pente et les terres émergées. Ces détails
procéduraux complètent la simulation globale ; ils ne constituent pas une
simulation fluviale haute résolution. Ils sont visibles uniquement à l'étape
finale, s'estompent à distance et leur finesse reste limitée par le LOD et la
résolution des patches. La collision les prend en compte près du sol. Les
anciennes configurations les chargent désactivés.
**Complexite des chaines** agit sur la courbure et les ramifications,
avec des changements de direction successifs interpolés par splines sur la
sphère, plutôt qu'une simple courbe arquée. **Echelle des chaines** règle
leur longueur et leur largeur indépendamment de la taille des continents.
Par défaut, une chaîne principale avec ses contreforts mesure moins de 5 % du diamètre planétaire.
Les distances physiques sont maintenant calibrées sur un rayon de **6 371 km**
et une amplitude maximale initiale de **7,65 km** (0,12 % du rayon).
Les unités internes du rendu sont conservées ; leur conversion en kilomètres
est commune au terrain, à l'atmosphère, aux nuages et à la caméra. Les anciennes configurations
conservent leurs échelles enregistrées ; le nouveau curseur permet de réduire
leurs chaînes. La résolution **1024 x 512** est disponible pour les ceintures
étroites et sélectionnée par défaut, au prix d'une génération plus coûteuse ; l'interface signale les
largeurs inférieures à une cellule.
**Etendue des montagnes** règle la largeur des ceintures,
**Longueur des chaines** leur longueur indépendamment de la largeur et des
continents (la longueur nominale est affichée en kilomètres),
**Profondeur des bassins** les dépressions adjacentes, et
**Concentration du drainage MFD** la répartition des flux entre voisins.
**Incision des canyons** et **Sedimentation** règlent respectivement la
sensibilité à l'érosion des plateaux à canyons et le dépôt des matériaux.
**Afficher les provinces** colore la classe dominante : océans, plaines,
montagnes, bassins, plateaux, hautes terres, rifts, volcans et canyons. Cette
visualisation discrète est échantillonnée aux sommets des triangles ; les
paramètres de génération sont, eux, mélangés continûment.
Les érosions thermique et glaciaire ont été supprimées, ainsi que leurs
réglages et leurs vues intermédiaires. Les anciens presets restent lisibles ;
leurs paramètres d'érosion retirés sont validés puis ignorés.

L'onglet **Surface** regroupe **Eau et reflets**, **Biomes** et **Relief orbital**. L'eau utilise
une normal map périodique générée une seule fois, avec mipmaps, deux
défilements distincts et une projection triplanaire continue sur la sphère.
Les vagues s'estompent selon la distance à la caméra ; leur taille, force,
vitesse et portée sont réglables. L'intensité des reflets et la rugosité
contrôlent les highlights spéculaires GGX/Fresnel, soumis aux ombres et au
côté nuit. Ces vagues modifient les normales, pas la géométrie de l'océan. Leur taille et
la largeur des plages sont affichées en mètres ; leur portée est en kilomètres.

Le relief orbital utilise une cube map de normales en coordonnées mondiales
et d'élévation, dérivée du terrain final par Vulkan Compute après son chargement.
Ses six faces de 512 × 512 pixels et dix niveaux de mipmaps restent sur le GPU.
Une référence CPU sert également de repli si la file de calcul ou le format d'image
requis n'est pas disponible. Les normales et la coloration du sol s'affinent indépendamment des sommets
des patches ; la transition progressive entre 20 et 120 km est réglable.
La géométrie, la collision, le quadtree et les niveaux de subdivision sont conservés.
La vue **Normales du terrain** permet de contrôler leur orientation et leurs raccords.
**Camera > Observer un massif (500 km)** place la caméra au-dessus d'une ceinture montagneuse.

Les couleurs du sol mélangent déserts, savanes, prairies, forêts, toundra,
roches et neige selon la latitude, l'altitude, la pente et une humidité
régionale déterministe. Les réglages de température, humidité,
refroidissement avec l'altitude, fréquence du climat, seuil de neige,
pente rocheuse et largeur des plages sont indépendants du relief.
Il s'agit d'un climat procédural pour la coloration, pas d'une simulation
météorologique. Les vues de debug LOD, drainage et provinces restent
prioritaires. Tous ces réglages et la longueur des chaînes sont sauvegardés ;
les anciennes configurations désactivent les nouveaux biomes et les vagues.

La section historique **Details fins** possède sa propre amplitude, fréquence, lacunarité,
persistance et son nombre d'octaves, indépendants du détail principal et des
montagnes. Les détails fins s'estompent progressivement à distance pour
limiter l'aliasing et le coût ; ils sont complets près du sol. L'océan masque
les détails submergés lorsqu'il est activé.
Dans **Lumiere**, l'azimut et l'élévation orientent le soleil, tandis que
**Ambiance**, **Ombres du relief** et **Intensite des ombres** règlent
l'éclairage. La lumière solaire et l'ambiance diminuent sur la face nocturne,
indépendamment des ombres locales du relief. Un disque solaire apparaît dans cette direction sur le fond noir ;
il reste visible sans atmosphère et peut être masqué par la planète. Les
montagnes projettent des ombres à partir d'une carte de
profondeur filtrée ; les casteurs hors champ sont également pris en compte.
Le **Biais anti-acne** limite les motifs d'auto-ombrage ; une valeur trop
élevée peut détacher les ombres de leur géométrie. Il est affiché en mètres,
avec une valeur initiale d'environ 51 m pour la calibration terrestre, afin
de ne pas effacer les ombres des reliefs de quelques kilomètres.
Près du sol, la carte suit la caméra et ne couvre qu'une zone limitée : ses
ombres s'estompent vers ses bords. À grande distance elle couvre la planète,
avec moins de détail. Elle nécessite une seconde passe géométrique et peut
peser sur les performances ; désactiver les ombres la supprime. Le mode
filaire n'effectue pas cette passe. Les configurations existantes chargent les
ombres avec leurs réglages par défaut.
Dans **Ciel**, l'atmosphère utilise des coefficients d'extinction en km⁻¹,
une hauteur Rayleigh de 8 km, une hauteur Mie de 1,2 km et un sommet à 80 km.
La profondeur optique, l'atténuation solaire et la brume utilisent cette même
calibration. L'ozone et une approximation réglable de diffusion multiple
complètent Rayleigh et Mie ; les multiplicateurs artistiques sont séparés
des hauteurs physiques. Ce n'est pas un solveur complet de transport lumineux.
La planète masque le soleil ; les montagnes ne projettent pas d'ombres dans l'air.

Les huit formations possèdent leurs altitudes, couverture, densité, taille
et vent indépendants : cirrus (9–13 km), cirrostratus (7–12 km),
altocumulus (3–6,5 km), altostratus (2,5–7 km), stratocumulus (0,6–2,5 km),
stratus (0,15–1,7 km), cumulus (0,5–3,5 km) et cumulonimbus (0,7–17,5 km).
Les plages se chevauchent naturellement. Les champs volumétriques utilisent
un bruit 3D périodique Perlin/Worley préfiltré, généré une seule fois, des profils
verticaux et des structures propres à chaque formation. Le ray marching
intègre extinction, diffusion directionnelle, auto-ombrage et ombres sur le sol.
Les nuages restent utilisables sans atmosphère ; la qualité de vue et
d'auto-ombrage est réglable. Les diagnostics affichent densité, couches isolées,
diffusion, transmittance et normales. Les paramètres physiques et artistiques
sont sauvegardés dans les presets version 15 ; les versions antérieures restent lisibles.
Depuis l'orbite, le volume est calculé par défaut à demi-résolution dans deux
cibles HDR (radiance et transmittance), puis reconstruit en tenant compte de la
profondeur et du masque de la planète. Ses ombres sont également mises en cache.
Le terrain et le limbe extérieur restent en résolution native. La transition
entre 150 et 250 km ramène progressivement au ray marching natif près du sol ;
les modes natif et quart de résolution sont également disponibles. Aucun historique
temporel ni transfert de ces images vers le CPU n'est nécessaire.

L'onglet **LOD** permet aussi de
modifier les niveaux minimum et maximum, le seuil de subdivision et le budget
de patches, d'activer les rejets par horizon et hors champ, de figer le LOD et de réinitialiser
la caméra. Un seuil plus petit produit davantage de détails ; le budget peut
limiter le niveau minimum demandé.

Le quadtree et les instances de patches sont reconstruits sur CPU lorsque la
caméra ou les paramètres de LOD changent, sauf si le LOD est figé ; le budget
borne le nombre de patches. Les patches hors champ sont filtrés avant l'envoi
au GPU. Une grille indexée est partagée et dessinée par
instanciation. En mode historique, le vertex shader calcule l'élévation par bruit fractal 3D,
en combinant une couche continentale, une couche de détail et des crêtes
montagneuses modulées par un masque. Il s'agit de bruit de valeur interpolé
additionné sur plusieurs octaves (fBm), et non de bruit de Perlin à gradients.
Une interpolation quintique améliore la continuité ; la commande **Erosion par
la pente** atténue les détails fins selon le gradient des grandes formes,
suivant une approche inspirée de
[l'article d'Inigo Quilez sur les dérivées du bruit](https://iquilezles.org/articles/morenoise/).
C'est une érosion procédurale, pas une simulation physique. Une rotation des
octaves atténue l'alignement visible sur la grille du bruit. Les normales
prennent en compte la variation de cette atténuation. Les crêtes utilisent une
transformation de ce bruit ; les hauteurs extrêmes
sont progressivement comprimées plutôt que coupées à plat, afin de préserver
les bornes utilisées par le culling et la collision. Les anciennes
configurations restent chargeables, mais leur relief peut donc changer.
Les configurations enregistrées avant l'ajout du détail des côtes le
désactivent à leur chargement pour préserver leur tracé.
Les configurations antérieures désactivent par défaut le nouveau réglage
d'érosion ; l'interpolation quintique modifie néanmoins leur relief.
L'océan est une surface de hauteur
constante, sans simulation de vagues ; désactiver **Afficher les oceans**
révèle les fonds et permet à la caméra de les rejoindre. Dans le mode historique,
aucun stockage ni transfert d'une carte de hauteur n'est nécessaire.
Les jupes masquent les fissures
entre niveaux, avec une profondeur bornée par la taille du patch ; une
profondeur insuffisante ou un budget trop bas peut
laisser apparaître des raccords. Augmenter la résolution, les octaves ou le
budget coûte du temps GPU. Le rejet d'horizon tient compte de l'amplitude
maximale du relief.
Les détails les plus petits nécessitent suffisamment de subdivisions : au
besoin, augmentez le LOD maximum et la résolution par patch, ou réduisez leur
fréquence. Les valeurs élevées peuvent peser sur les performances.

Dans le mode historique, la collision évalue le même bruit procédural sur CPU ; le sol affiché étant
triangulé, elle reste approximative, surtout à faible résolution.

## Génération géomorphologique

La référence CPU génère une grille sphérique longitude-latitude déterministe,
commune aux six faces du cube. La croûte continentale est distincte des
ceintures montagneuses. Des splines à points de contrôle sphériques et leurs
branches et plis secondaires définissent des chaînes courbées de largeur et
de hauteur variables.
Les bassins, plateaux, hautes terres, rifts, volcans et régions à canyons sont
placés en relation avec ces structures ; les champs continus déterminent leurs
caractéristiques de surrection, d'érodabilité, de niveau de base et de dépôt.
Les plaines intercalaires ont une érodabilité plus faible. Un bruit de valeur
à une seule échelle introduit de
petites irrégularités initiales réglables et désactivables. L'érosion fluviale résout la loi de puissance
des cours d'eau avec aire drainée, pente et surrection. Un remplissage des
dépressions et un ordre topologique empêchent les cycles de drainage ; les
océans servent d'exutoires et, en leur absence, le point le plus bas devient
un exutoire lacustre. Les cellules ont une aire et des distances dépendant de
la latitude et utilisent la distance angulaire réelle entre voisins, y compris
au raccord de longitude et aux pôles. Le remplissage peut former des surfaces
planes : il ne représente pas un dépôt de sédiments.

Le calcul utilise un schéma implicite par cellule et un routage multi-flux
(MFD) pondéré par les pentes : les débits sont répartis entre voisins aval,
et les plats suivent le parent du remplissage. L'aire drainée est normalisée
pour réduire sa dépendance à la résolution de simulation. Le temps est sans
unité : les paramètres ne sont pas calibrés en années ni en mètres. Un modèle
simple transporte les matériaux incisés vers l'aval et en dépose une fraction
sur les pentes douces ; le reste sort aux exutoires. Il conserve la masse
transportée mais ne modélise ni granulométrie ni dépôt physique détaillé. Ce
n'est ni le solveur analytique multigrille de
[Tzathas et al. (2024)](https://www-sop.inria.fr/reves/Basilic/2024/TGSC24/Analytical_Terrains_EG.pdf),
ni l'approximation parallèle du drainage de
[Schott et al. (2023)](https://hal.science/hal-04049125v1) ; ces travaux ont
guidé le choix du modèle de surrection et de la loi d'érosion.
Les détails sont des strates modulées par la
pente ; ils peuvent être désactivés.

La grille et les étapes intermédiaires restent en mémoire CPU et sont
transférées au GPU uniquement après recalcul. Le shader les interpole pour le
maillage et les ombres, tandis que la collision les échantillonne sur CPU.
La résolution maximale actuelle de 1024 × 512 limite les détails proches et
peut montrer des artefacts de grille ou aux pôles. La génération est exécutée
par un seul worker CPU, avec annulation des demandes obsolètes et un délai
de regroupement de 150 ms après modification. L'ancien terrain reste affiché
jusqu'à la réception du nouveau résultat ; au premier lancement, un relief
provisoire est affiché. La grille, le champ tectonique et le terrain fluvial
sont réutilisés tant que leurs paramètres dépendants ne changent pas.
Augmenter le nombre d'itérations reprend la simulation fluviale déjà calculée
et exécute uniquement les itérations supplémentaires ; le diminuer repart
du terrain initial pour ne pas conserver une érosion excessive.
La génération est compilée avec optimisation même dans le build Debug, sans
fast-math. Le remplissage utilise uniquement les cellules côtières comme
frontière des océans, tout en conservant les exutoires et les aires drainées.
Une implémentation compute exigerait
notamment un routage et une accumulation parallèles, plusieurs passes et des
barrières ; aucune accélération GPU n'est supposée sans mesure comparative.
Aux côtes, les normales tiennent compte de la surface océanique ; cependant,
la mer reste écrêtée aux sommets du maillage existant. Une intersection exacte
à l'intérieur des triangles demanderait une surface d'eau séparée ou un
découpage du maillage, et les raccords entre LOD peuvent rester visibles.

La priorité de subdivision utilise une sphère de référence proche de la caméra
dans la plage d'élévation : c'est une estimation du LOD, pas une borne du relief.
Le culling conserve séparément des bornes conservatrices. Le seuil de
subdivision par défaut privilégie les performances, tout en conservant le LOD
maximal à proximité.

Le quadtree se trouve dans `src/planet.hpp`, la grille dans
`src/terrain_mesh.hpp`, le rendu et la caméra dans
`src/main.cpp`, les shaders dans `shaders/`, et la sélection du GPU dans
`src/gpu_selection.hpp`. Les shaders sont compilés pendant la compilation et
chargés depuis le répertoire de build.
