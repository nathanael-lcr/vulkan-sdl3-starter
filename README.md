# Point de départ Vulkan + SDL3

Une fenêtre redimensionnable, effacée à chaque image avec Vulkan. Le projet
initialise une instance, une surface SDL, un périphérique, une swapchain et la
synchronisation nécessaire à la présentation. Il ne contient pas encore de
pipeline, de shaders ni de géométrie.

## Prérequis

- Un compilateur C++20 (par exemple GCC), CMake 3.20 ou plus récent.
- SDL3 3.2 ou plus récent, avec ses fichiers de développement et sa configuration CMake.
- Le chargeur et les en-têtes Vulkan, ainsi qu'un pilote Vulkan compatible
  avec l'affichage. Le Vulkan SDK peut fournir les composants de développement.
- Une session graphique fonctionnelle.

Par exemple, sous Arch Linux : `sudo pacman -S base-devel cmake sdl3 vulkan-headers vulkan-icd-loader` ; installer également le pilote Vulkan adapté au GPU.
Sous Ubuntu, les noms et la disponibilité des paquets SDL3 dépendent de la version de la distribution.

## Compilation et lancement

Pour compiler et lancer la version debug en une commande :

```sh
./dev.sh
```

Le script configure et compile dans `build/debug`, puis lance le programme.
Les arguments lui sont transmis : par exemple, `./dev.sh --frames 120`.
Pour lancer la compilation manuellement :

```sh
cmake -S . -B build/debug -DCMAKE_BUILD_TYPE=Debug
cmake --build build/debug
./build/debug/vulkan_starter
```

Fermer la fenêtre ou appuyer sur Échap pour quitter. Pour un lancement court,
par exemple lors d'un test manuel, `./dev.sh --frames 120` quitte
après 120 images présentées.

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

## Pour continuer

Le code Vulkan se trouve dans `src/main.cpp` et la politique de sélection du GPU
dans `src/gpu_selection.hpp`. Commencer par modifier la couleur d'effacement dans `drawFrame`,
puis ajouter un pipeline graphique et des commandes de dessin dans le render
pass. Les objets dépendant de la taille de la fenêtre sont recréés dans
`createSwapchain` ; les nouvelles ressources de ce type devront suivre le même
cycle de vie.
