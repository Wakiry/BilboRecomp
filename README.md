# Bilbo le Hobbit (The Hobbit) - Portage PC natif

<a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

[Français](#français) | [English](#english)

---

## Français

Recompilation statique native pour Windows 64 bits de la version Xbox originale de *Bilbo le Hobbit* (2003), propulsée par [XboxXBERecomp](https://github.com/TGP482/XboxXBE-Recomp). Ce n'est pas un émulateur : le code du jeu tourne nativement sur PC.

> [!IMPORTANT]
> Ce projet ne contient aucun fichier du jeu. Vous devez fournir les fichiers de votre propre copie, européenne (PAL) ou USA / Asie (NTSC).

### Versions du jeu compatibles

Les deux versions Xbox ci-dessous fonctionnent. Le jeu reconnaît la vôtre à l'empreinte SHA-1 de `default.xbe`.

| | Europe (PAL) | USA / Asie (NTSC) |
|---|---|---|
| ID du titre | `56550023` | `56550023` |
| Taille de `default.xbe` | 2 932 736 octets | 2 924 544 octets |
| SHA-1 de `default.xbe` | `5490a7421ffc362b429ae8f5afcf2da9a02c6600` | `3a71a6dd824975eef1e769b71905a9ac441aa041` |

Les deux proposent le français, l'anglais, l'allemand, l'espagnol et l'italien.

Pour vérifier votre copie, dans PowerShell :

```powershell
Get-FileHash default.xbe -Algorithm SHA1
```

### Installation (archive prête à jouer)

1. Extrayez l'archive `BilboRecomp.zip` dans un dossier (ex : `C:\Jeux\Bilbo\`).
2. Ouvrez le dossier `assets\` situé à côté de `BilboRecomp.exe`.
3. Placez-y **soit** votre image disque `.iso` complète (PAL ou NTSC), **soit** tous les fichiers extraits du disque Xbox (`default.xbe`, `*.DFS`, `audio.000`, `Movies/`, etc.).
4. Lancez `BilboRecomp.exe`. Au premier démarrage, une barre de progression s'affiche le temps de compiler `BilboRecomp.dll` à partir de votre copie. Les lancements suivants sont instantanés.
5. Une fois la compilation terminée, une fenêtre affiche « The game is ready » : cliquez sur **Start** (ou appuyez sur Entrée).

Les réglages sont enregistrés dans `settings.toml`, à côté de `BilboRecomp.exe`. Pour afficher un écran de démarrage, placez un fichier `splash.png` (ou `.bmp`) à côté de l'exécutable.

### Configuration requise

- Windows 10 ou 11, 64 bits
- Carte graphique compatible Direct3D 12, Direct3D 11 ou Vulkan 1.3

### Menu d'options (touche F1)

- Mode d'affichage : Plein écran / Fenêtré sans bordure / Fenêtré
- Résolution : Auto (Natif) / 1280x720 / 1920x1080 / 2560x1440 / 3840x2160
- Mode grand écran (16:9) : caméra élargie et interface recalée, sans étirement
- Moteur de rendu : Auto / Direct3D 12 / Direct3D 11 / Vulkan
- Filtrage anisotrope : Désactivé / 2x / 4x / 8x / 16x
- Distance d'affichage : 100 % à 300 % (plan lointain, brouillard et détails)
- Limite de FPS : 30 / 60 / 120 / 240 / Illimité (physique corrigée)
- Langue : Français, English, Deutsch, Español, Italiano (changement instantané dans le menu principal)
- Souris : sensibilité (10 % à 300 %) et inversion de l'axe Y

### Commandes

Les manettes Xbox, PlayStation et Switch fonctionnent en Plug-and-Play, avec branchement à chaud et vibrations. Le clavier et la souris sont utilisables en même temps. Le curseur est verrouillé en jeu et se libère avec F1 ou Alt+Tab.

| Action | Clavier / Souris |
|---|---|
| Déplacer Bilbo | Z Q S D |
| Caméra / Visée | Souris (ou I J K L) |
| Sauter (A) | Espace |
| Attaquer (X) | Clic gauche (ou E) |
| Cibler / Posture (LT) | Clic droit (ou C) |
| Annuler / Retour (B) | B ou Retour arrière |
| Objet / Action (Y) | R |
| Gâchette droite (RT) | V |
| Bouton Noir / Blanc | F / G |
| Clic stick gauche / droit | X / N (ou clic molette) |
| Menu Pause (Start) | Entrée |
| Journal des quêtes (Back) | Tab |
| Croix directionnelle | Flèches |

### Sauvegardes

Elles sont enregistrées dans `hdd\E\UDATA\56550023\`.

### Compiler depuis les sources

1. Clonez ce dépôt avec [Git](https://git-scm.com/).
2. Créez un dossier `assets\` à la racine et placez-y les fichiers extraits de votre jeu (`default.xbe` et les dossiers qui l'accompagnent).
3. Installez Visual Studio 2022 avec **Développement Desktop en C++**, les **outils Clang** et les **outils CMake** (`build.bat` propose d'ajouter les deux derniers).
4. Lancez `build.bat`. La première compilation prend du temps. L'exécutable est écrit dans `out\build\release`.

---

## English

Native 64-bit Windows static recompilation of the original Xbox version of *The Hobbit* (2003), powered by [XboxXBERecomp](https://github.com/TGP482/XboxXBE-Recomp). This is not an emulator: the game code runs natively on your PC.

> [!IMPORTANT]
> This project contains no game files. You must provide the files from your own copy, European (PAL) or USA / Asia (NTSC).

### Supported game versions

Both Xbox releases below work. The game recognises yours by the SHA-1 of `default.xbe`.

| | Europe (PAL) | USA / Asia (NTSC) |
|---|---|---|
| Title ID | `56550023` | `56550023` |
| `default.xbe` size | 2,932,736 bytes | 2,924,544 bytes |
| `default.xbe` SHA-1 | `5490a7421ffc362b429ae8f5afcf2da9a02c6600` | `3a71a6dd824975eef1e769b71905a9ac441aa041` |

Both have English, French, German, Spanish and Italian.

To check your copy, in PowerShell:

```powershell
Get-FileHash default.xbe -Algorithm SHA1
```

### Installation (ready-to-play archive)

1. Extract `BilboRecomp.zip` into a folder (e.g. `C:\Games\Hobbit\`).
2. Open the `assets\` folder next to `BilboRecomp.exe`.
3. Put in it **either** your complete `.iso` disc image (PAL or NTSC), **or** all files extracted from the Xbox disc (`default.xbe`, `*.DFS`, `audio.000`, `Movies/`, etc.).
4. Run `BilboRecomp.exe`. On first launch, a progress bar appears while `BilboRecomp.dll` is compiled from your copy. Later launches start instantly.
5. Once compilation is done, a window says "The game is ready": click **Start** (or press Enter).

Settings are saved in `settings.toml`, next to `BilboRecomp.exe`. To show a splash screen at launch, place a `splash.png` (or `.bmp`) next to the executable.

### System requirements

- Windows 10 or 11, 64-bit
- GPU with Direct3D 12, Direct3D 11 or Vulkan 1.3 support

### Options menu (F1 key)

- Display mode: Fullscreen / Borderless windowed / Windowed
- Resolution: Auto (Native) / 1280x720 / 1920x1080 / 2560x1440 / 3840x2160
- Widescreen (16:9): wider camera and aspect-corrected HUD
- Renderer: Auto / Direct3D 12 / Direct3D 11 / Vulkan
- Anisotropic filtering: Off / 2x / 4x / 8x / 16x
- Draw distance: 100% to 300% (far clip plane, fog and foliage)
- FPS limit: 30 / 60 / 120 / 240 / Unlimited (physics and jump fixed)
- Language: Français, English, Deutsch, Español, Italiano (instant switch from the main menu)
- Mouse: sensitivity (10% to 300%) and invert Y axis

### Controls

Xbox, PlayStation and Switch controllers are plug-and-play, with hot plugging and rumble. Keyboard and mouse work at the same time. The cursor is locked during gameplay and released with F1 or Alt+Tab.

| Action | Keyboard / Mouse (AZERTY) |
|---|---|
| Move Bilbo | Z Q S D |
| Camera / Aim | Mouse (or I J K L) |
| Jump (A) | Space |
| Attack (X) | Left click (or E) |
| Target / Stance (LT) | Right click (or C) |
| Cancel / Back (B) | B or Backspace |
| Item / Action (Y) | R |
| Right trigger (RT) | V |
| Black / White button | F / G |
| Left / Right stick click | X / N (or middle click) |
| Pause menu (Start) | Enter |
| Quest journal (Back) | Tab |
| D-pad | Arrow keys |

### Save files

Stored in `hdd\E\UDATA\56550023\`.

### Building from source

1. Clone this repository with [Git](https://git-scm.com/).
2. Create an `assets\` folder at the root and put your extracted game files in it (`default.xbe` and the folders that come with it).
3. Install Visual Studio 2022 with **Desktop development with C++**, the **Clang tools** and the **CMake tools** (`build.bat` offers to add the last two).
4. Run `build.bat`. The first build takes a while. The executable is written to `out\build\release`.

---

## Crédits / Credits

- [XboxXBERecomp](https://github.com/TGP482/XboxXBE-Recomp), le recompilateur et le runtime / the recompiler and runtime (MIT, `sdk/LICENSE`)
- [XenonRecomp](https://github.com/hedge-dev/XenonRecomp), pour l'organisation des fonctions remplaçables / for the overridable function layout and instruction hooks
- [Zydis](https://github.com/zyantific/zydis) (x86), [toml++](https://github.com/marzer/tomlplusplus) (config), [Dear ImGui](https://github.com/ocornut/imgui) (menu), [SDL](https://github.com/libsdl-org/SDL) (fenêtre et manettes / window and controllers) — `sdk/THIRD_PARTY.txt`

Projet non officiel, sans lien avec les éditeurs ou les ayants droit du jeu.
Unofficial project, not affiliated with the game's publishers or rights holders.
