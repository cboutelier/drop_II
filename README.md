# drop_II

Contrôleur pour la photographie de gouttes d'eau (collisions de gouttes), à base d'ESP32.

Un décompte vocal laisse le temps de se mettre en place, l'appareil photo s'ouvre en pose longue
1 s avant la première goutte, l'électrovanne lâche une ou plusieurs gouttes, puis le flash fige la
scène après un délai réglable. La séquence vanne/flash est jouée à la microseconde près.

## Matériel

- ESP32 DOIT DevKit V1
- Écran tactile Nextion (projet HMI : voir plus bas)
- Encodeur rotatif sur module (avec pull-ups) et bouton de lancement
- DFPlayer Mini + carte SD pour le décompte vocal (facultatif : l'appareil fonctionne sans)
- Électrovanne, flash et appareil photo pilotés par trois sorties de l'ESP32

Pour une alimentation par gravité (réservoir en hauteur), l'électrovanne doit être **à action
directe** (pression minimale 0 bar) : une vanne pilotée ne se ferme pas bien sans pression et fuit.

## Câblage

| Fonction                  | GPIO | Remarque                                                            |
|---------------------------|------|---------------------------------------------------------------------|
| Électrovanne              | 5    | sortie, active à l'état haut                                        |
| Flash                     | 18   | sortie, impulsion de 10 ms                                          |
| Appareil photo            | 19   | sortie, impulsion de 2,5 s (pose longue)                            |
| Encodeur CLK (A)          | 32   |                                                                     |
| Encodeur DT (B)           | 35   | entrée seule, **sans pull-up interne** : pull-up externe nécessaire |
| Bouton de l'encodeur      | 34   | câblé, non utilisé                                                  |
| Bouton de lancement       | 33   | pull-up interne, actif à l'état bas                                 |
| DFPlayer (RX de l'ESP32)  | 23   | Serial1, 9600 bauds                                                 |
| DFPlayer (TX de l'ESP32)  | 22   |                                                                     |
| Nextion (RX de l'ESP32)   | 16   | Serial2, 9600 bauds (broches par défaut)                            |
| Nextion (TX de l'ESP32)   | 17   |                                                                     |

Au démarrage, le message `gpio_pullup_en(...): GPIO number error (input-only pad has no internal PU)`
vient de la bibliothèque d'encodeur qui demande un pull-up sur GPIO35 : il est sans conséquence si
le module d'encodeur fournit le sien.

## Utilisation

1. Au démarrage, la page de configuration s'affiche après 3 s.
2. Toucher un champ pour le sélectionner, tourner l'encodeur pour le régler. Tourner vite fait
   avancer les réglages en millisecondes de 5 par cran. Le bas de l'écran explique l'effet du
   champ sélectionné.
3. Appuyer sur le bouton de lancement : les réglages sont enregistrés et la page de décompte
   s'affiche. Tourner l'encodeur revient à la configuration.
4. Appuyer à nouveau : le décompte démarre, puis la séquence de tir. L'appareil revient prêt pour
   un nouveau tir 5 s après la fin du décompte.

**Purge** : un appui long sur le bouton de lancement depuis la configuration ouvre la page de purge.
Là, le bouton de lancement commande la vanne :

| Action         | Effet                                                                          |
|----------------|--------------------------------------------------------------------------------|
| appui court    | une goutte (réglage « taille »)                                                |
| appui long     | vanne ouverte tant que l'appui est maintenu                                    |
| double-clic    | **vidange** : vanne ouverte sans tenir le bouton, 10 min au maximum            |
| triple-clic    | **amorçage** : 20 ouvertures de 50 ms pour chasser l'air, une pause de 1 s, puis 3 gouttes aux réglages du tir pour les vérifier |

N'importe quel appui arrête une vidange ou un amorçage en cours, et tourner l'encodeur revient à la
configuration en refermant la vanne. Le titre de la page indique le mode : `VIDANGE`, `AMORCAGE`,
puis `PURGE` une fois la vanne refermée. Le flash ne se déclenche jamais sur cette page.

**Balayage** : pour trouver la hauteur de la collision en une série de tirs, l'intervalle entre les
gouttes peut avancer d'un pas après chaque tir.

1. Sur la page de configuration, un double-clic sur le bouton de lancement active le balayage.
2. Tourner l'encodeur règle le pas (de -100 à +100 ms par tir, jamais 0), affiché en bas de
   l'écran. Toucher un champ rend l'encodeur aux réglages, par exemple pour choisir l'intervalle
   de départ.
3. Lancer les tirs comme d'habitude : 5 s après chaque décompte, l'intervalle avance du pas et
   est enregistré. La console (niveau 3) affiche la nouvelle valeur.
4. Un nouveau double-clic sur la page de configuration arrête le balayage. Il est aussi arrêté à
   chaque démarrage.

Avec le double-clic, un simple appui sur le bouton de lancement n'est pris en compte que 400 ms
après avoir été relâché (le temps de vérifier qu'il n'y a pas de second appui).

**Préréglages** : 8 emplacements gardent chacun la taille, le nombre de gouttes, l'intervalle et le
délai du flash (pas le décompte).

1. Sur la page de configuration, toucher le bouton « Préréglages ». Chaque emplacement affiche son
   contenu, par exemple `3 : T30 N2 I120 D456` (T taille, N nombre de gouttes, I intervalle,
   D délai), ou « vide ».
2. En mode **Charger** (le mode à l'ouverture), toucher un emplacement charge ses réglages et
   revient à la configuration.
3. Toucher le bouton de mode passe en **Enregistrer** : toucher alors un emplacement y écrit les
   réglages actuels. Le mode repasse ensuite à Charger, pour ne pas écraser un autre emplacement
   par erreur.
4. Le bouton Retour, ou tourner l'encodeur, revient à la configuration sans rien changer.

Les préréglages sont conservés en mémoire non volatile (espace `presets` des Preferences).

### Réglages

| Réglage              | Unité | Minimum | Rôle                                                       |
|----------------------|-------|---------|------------------------------------------------------------|
| Délai (`delay_ms`)   | ms    | 0       | de la **fin** de la première goutte jusqu'au flash         |
| Taille (`drop_size`) | ms    | 5       | durée d'ouverture de la vanne pour chaque goutte           |
| Intervalle           | ms    | 1       | vanne fermée entre deux gouttes                            |
| Nombre de gouttes    |       | 1       | 30 au maximum                                              |
| Décompte             | s     | 0       | l'appareil s'ouvre 1 s avant la première goutte            |

Les réglages sont conservés en mémoire non volatile (espace `drop` des Preferences).

Chronologie d'un tir, à partir de la fin du décompte : la goutte *i* (en comptant depuis 0) s'ouvre
à *i* × (taille + intervalle) et reste ouverte pendant « taille » ; le flash part à taille + délai.

### Sons du décompte

Le DFPlayer joue la piste 1 au démarrage, puis la piste *n* + 1 quand le décompte affiche *n*
(la piste 1 sert donc aussi pour « zéro »). Le DFPlayer numérote les pistes dans l'ordre où elles
ont été copiées sur la carte SD : copier les fichiers un par un, dans l'ordre.

## Compilation

Projet [PlatformIO](https://platformio.org/) :

```
pio run -t upload -t monitor
```

La plateforme est figée sur `espressif32@6.12.0` (cœur Arduino 2.0.17), celle avec laquelle le
projet a été développé. Les versions plus récentes (cœur Arduino 4.x) cassent l'encodeur, le
tactile et l'affichage.

Le script `scripts/shorten_includes.py` raccourcit les chemins d'inclusion du framework sur la
ligne de commande du compilateur : sans lui, la compilation échoue sous Windows
(« CreateProcess: No such file or directory ») depuis l'ajout du WiFi, la ligne dépassant la
limite de 32 767 caractères.

### Logs

Le niveau de détail de la console (9600 bauds) se règle dans `platformio.ini` :

```ini
build_flags = -DCORE_DEBUG_LEVEL=3
```

- `3` (par défaut) : changements d'état, déclenchements, démarrage du DFPlayer
- `4` : en plus les pas de l'encodeur, le décompte, les échanges avec l'écran (`->` envoyé,
  `<-` reçu) et, après chaque tir, la marge de pile restante de chaque tâche
- `0` : aucun log

## Organisation du code

- `src/main.cpp` : `setup()` et `loop()`, configuration des sorties
- `src/Config.h` : broches et taille de pile des tâches
- `src/Settings.*` : réglages du tir, conservés en mémoire non volatile
- `src/Screens.*` : pages et composants Nextion, page de configuration, textes d'aide
- `src/Inputs.*` : tâches de l'encodeur et du bouton de lancement
- `src/Audio.*` : décompte vocal (DFPlayer)
- `src/Shooting.*` : tâches du décompte et de l'appareil photo, lancement de la séquence
- `src/Sweep.*` : mode balayage de l'intervalle
- `src/Presets.*` : stockage des 8 préréglages
- `src/Purge.*` : page de purge (goutte, ouverture maintenue, vidange, amorçage)
- `src/DisplayUpdate.*` : mise à jour de l'écran par WiFi
- `src/Controller.*` : machine à états (configuration, prêt, lancement, attente, purge, préréglages)
- `src/ShotSequencer.*` : séquence vanne/flash précise à la microseconde (`esp_timer`)
- `src/NextionDisplay.*` : pilote Nextion ; une seule tâche possède la liaison série
- `HMI/Drop_catcher/Drop_catcher_II.HMI` : projet de l'écran Nextion (Nextion Editor)
- `materials/` : images de l'interface (fonds et variantes « sélectionné ») et police
- `docs/` : documentation ESP32

## Projet Nextion (HMI)

Le projet est `HMI/Drop_catcher/Drop_catcher_II.HMI`, à ouvrir avec Nextion Editor, à compiler
en `.tft`, puis à charger sur l'écran (par WiFi, voir ci-dessous, ou carte microSD). Le reste du dossier
(anciennes versions, ressources) n'est pas versionné. Le code dépend de ces éléments :

| Page             | Id | Composants (id : nom)                                                             |
|------------------|----|-----------------------------------------------------------------------------------|
| démarrage        | 0  |                                                                                   |
| `configure`      | 1  | 2 : `delay_ms`, 3 : `interval`, 4 : `drops_count`, 5 : `drop_size`, 6 : `countdown`, 7 : `help`, 8 : `presets` |
| `countdown`      | 2  | 1 : `coundown_v`                                                                  |
| `purge`          | 3  | 1 : `t0` (titre, `txt_maxl` 10 : le firmware y écrit le mode)                     |
| `presets`        | 4  | 1 à 8 : `b0` à `b7`, 9 : `mode`, 10 : `back`, 11 : `help`                         |

Les champs et le bouton `presets` de la page `configure`, ainsi que les boutons de la page
`presets`, doivent envoyer leur identifiant au relâchement
(« Send Component ID » coché sur l'événement Touch Release, pas sur Touch Press). Un champ sélectionné est mis en
évidence par `picc` : image 0 pour le fond normal, 1 à 5 pour les variantes « sélectionné ».

Les pages `configure` et `presets` ont une zone de texte `help` (deux lignes d'environ
50 caractères) : le firmware y écrit l'explication du champ sélectionné, ou le mode d'emploi des
préréglages. Les textes sont sans accents, au cas où la police ne les contiendrait pas. Le
firmware écrit aussi le mode d'emploi de la purge dans `help`, mais la page `purge` n'a pas
encore cette zone de texte : il suffira de l'ajouter (même nom, n'importe quel id).

La page `presets` ne contient aucun code de changement de page : le firmware envoie lui-même
`page 4` et `page 1`, pour savoir quelle page est affichée. Il écrit le texte des boutons `b0` à
`b7` (jusqu'à 28 caractères, `txt_maxl` d'au moins 30) et `mode` (« Mode : Charger » ou
« Mode : Enregistrer »).

### Mise à jour de l'écran par WiFi

1. Compiler le projet dans Nextion Editor pour obtenir le `.tft`.
2. Allumer le boîtier **en maintenant le bouton de lancement** : l'écran affiche « MAJ ECRAN » et
   l'ESP32 crée le réseau WiFi `drop_II` (mot de passe `dropdrop`, modifiable dans
   `src/DisplayUpdate.cpp`).
3. Se connecter à ce réseau, ouvrir `http://192.168.4.1/`, choisir le `.tft` et l'envoyer. Le
   fichier passe directement à l'écran, par blocs de 4096 octets, sans être stocké sur l'ESP32.
4. À la fin, l'écran redémarre sur le nouveau projet, puis le boîtier redémarre normalement.

Le transfert vers l'écran se fait à 512 000 bauds si l'écran l'accepte (projet compilé avec
Nextion Editor 0.58 ou plus récent, d'après sa réponse à `connect`), sinon à 115 200 bauds :
compter environ 2 min ou 8 min pour 5,5 Mo. Ne pas couper l'alimentation pendant le transfert. En
cas d'échec, l'écran attend un nouveau transfert : couper et remettre l'alimentation en
maintenant le bouton, puis recommencer ; la carte microSD reste un recours.

Le WiFi n'est actif que dans ce mode, jamais pendant une séance de prise de vue.
