<p align="center"><a href="README.md">简体中文</a> · <a href="README_JA.md">日本語</a> · <a href="README_KO.md">한국어</a> · <a href="README_EN.md">English</a> · <b>Français</b> · <a href="README_RU.md">Русский</a> · <a href="README_AR.md">العربية</a> · <a href="README_TR.md">Türkçe</a></p>

<p align="center"><img src="docs/images/icon.png" width="112" height="112" alt="Icône d’Evihcra" /></p>

<h1 align="center">不压缩包 · Evihcra</h1>

<p align="center"><b>Des fichiers plus gros, toujours extractibles normalement.</b><br/>Formats d’archive standard, sans remplissage inutile. Traitement local, interface Windows native et ligne de commande.</p>

## 📥 Téléchargement

- [GitHub Releases · v0.1.3](https://github.com/Henglie/Evihcra/releases/tag/v0.1.3)
- Windows x64 / x86 / ARM64, CLI Linux x64, macOS Universal et paquet de test Android. Evihcra encode lui-même les paquets complets : environ **10 MiB** pour les cinq premiers. L’APK Android à trois ABI dépasse déjà 10 MiB ; son paquet complet fait donc environ **24 MiB**. Fichier `SHA256SUMS.txt` fourni. [État de la compilation macOS](https://github.com/Henglie/Evihcra/actions/workflows/macos.yml).
- [Baidu Netdisk](https://pan.baidu.com/s/1EH207Hm-uszWzZke2Tq7gg?pwd=0000) · Code d’accès : `0000`
- [Quark Drive](https://pan.quark.cn/s/886145399d4d)

<p align="center"><img src="docs/images/main-en.png" width="96%" alt="Evihcra crée un ZIP avec un ratio cible de 300 % ; interface anglaise" /></p>

## ✨ Fonctionnalités

- Créer, à partir de fichiers ou de dossiers, des **archives plus grosses que les données d’origine**, que les logiciels d’extraction habituels peuvent restaurer.
- Saisir un ratio cible (ex. `300%`) ou une taille cible (ex. `10 MiB`), estimer le résultat atteignable, puis créer le fichier.
- Choisir la maximisation pour pousser l’« inefficacité » du modèle d’encodage actuel : DEFLATE avec un bloc par octet, chacun portant l’en-tête dynamique le plus large permis par la RFC 1951, environ **28950%** en flux brut (ou **31000%** avec des membres GZIP concaténés) ; XZ avec un Stream indépendant à 4 filtres vérifié par SHA-256 par octet, environ **11200%** ; LZMA2 de 7z avec un bloc codé LZMA par octet, environ **1200%** ; Bloatli niveau 11 jusqu’à **96250%** ; et BZip2 jusqu’à **522300%** avec 6 tables en chaîne domino ([preuve mathématique des bornes, en anglais](docs/BOUNDS_PROOF_EN.md)).
- Lire, écrire et chiffrer en flux, sans plafond par défaut sur les tailles d’entrée/sortie, le nombre d’entrées ou de blocs. Les grands ZIP utilisent automatiquement ZIP64.
- Produire des ZIP, 7z, gzip, zlib, XZ et des combinaisons TAR pour les dossiers.
- Protéger le contenu avec ZIP AES-256, ZipCrypto ou 7z AES-256.
- Utiliser la CLI pour l’estimation, la création, la sortie JSON et une tolérance stricte du ratio, depuis des scripts ou des outils d’IA.
- Réencoder le ZIP interne des docx / xlsx / pptx tout en conservant le contenu de chaque partie et l’ouverture au format d’origine.
- Interface et CLI en chinois, japonais, coréen, anglais, français, russe, arabe et turc, avec disposition RTL en arabe.

Pour étudier le surcoût d’encodage, préparer des archives de test, expérimenter le codage de Huffman… ou simplement déposer quelques fichiers pour voir jusqu’où ils gonflent. L’espace disque supplémentaire, lui, est bien réel. 😂

## 🚀 Utilisation

1. Ouvrir **Evihcra.exe**.
2. Ajouter des fichiers ou un dossier avec les boutons, ou les déposer dans la fenêtre.
3. Choisir à droite le format, la cible (ratio `%` ou taille en octets) et la protection par mot de passe.
4. Choisir en bas un fichier de sortie qui n’existe pas encore.
5. Lancer l’estimation pour consulter les tailles d’origine et de sortie ainsi que le ratio réel.
6. Lancer la création, puis ouvrir le dossier de sortie et extraire avec un logiciel habituel.

Les sources restent intactes et aucune sortie existante n’est écrasée. L’annulation arrête la tâche ; seul un résultat entièrement terminé est placé à la destination.

## 📐 Que représente 300 % ?

**Ratio = taille finale de l’archive en octets ÷ taille totale des fichiers d’origine en octets × 100 %**

`300%` signifie environ trois fois la taille initiale. Oui, le but est bien de grossir. Le résultat inclut le répertoire du conteneur, les sommes de contrôle et le surcoût nécessaire au chiffrement. Les dossiers vides n’ajoutent rien au dénominateur ; si tous les fichiers sont vides, le ratio est indéfini.

La démonstration 0.1.0 conservée dans le paquet transforme trois fichiers totalisant **208 484 octets** en un ZIP de **625 491 octets**, soit **300,019 %**. Les améliorations des tables de codes et de la répartition des écarts entre fichiers de 0.1.1 donnent **625 452 octets, exactement 300 %**, avec les mêmes sources. Les deux archives restaurent les mêmes octets.

![Les trois fichiers d’origine et les propriétés de demo-300.zip](docs/images/demo-result.png)

La taille compressée affichée dans l’image ne compte que les données compressées. Ici, le ratio utilise le ZIP entier, avec son répertoire et les autres frais nécessaires.

Les longueurs de codes et les nombres de blocs utiles sont discrets : chaque pourcentage n’est pas représentable exactement. L’interface affiche le résultat réel. Dans la CLI, `--tolerance` s’exprime en points de pourcentage : `--tolerance 0.1` impose ±0,1 point et refuse une demande inaccessible avant toute création.

## 📦 Formats pris en charge

| Format | Entrée | Encodage | Protection |
|---|---|---|---|
| ZIP | Plusieurs fichiers, dossiers et entrées vides | DEFLATE | AES-256 AE-2 / ZipCrypto |
| 7z | Plusieurs fichiers, dossiers et entrées vides | DEFLATE / LZMA2 | 7z AES-256 |
| gzip / zlib | Un fichier | DEFLATE | Aucune |
| XZ | Un fichier | LZMA2 | Aucune |
| br / tar.br | Un fichier / plusieurs fichiers et dossiers | Bloatli (flux Brotli standard, niveaux 0 à 11) | Aucune |
| tar.gz / tar.zlib / tar.xz | Plusieurs fichiers et dossiers | TAR + encodage correspondant | Aucune |
| docx / xlsx / pptx | Un document Office existant du type correspondant | Réencodage du ZIP interne, sans ZIP extérieur supplémentaire | Aucune |

- Les noms Unicode sont acceptés. Pour des dossiers avec gzip, zlib ou XZ, choisir la combinaison TAR correspondante.
- Pour l’interopérabilité, les mots de passe ZIP sont limités à l’ASCII imprimable. **Utiliser 7z AES-256 pour les mots de passe Unicode**.
- ZipCrypto est une protection ancienne et faible. Le chiffrement 7z actuel protège les données, mais laisse les noms visibles. Une archive 7z ne contenant que des entrées vides ne peut pas utiliser le chiffrement des données.
- RAR reste à l’étude dans une démarche indépendante et ouverte. Cette version ne crée pas de RAR et n’appelle pas WinRAR.
- Le mode Office conserve les octets de toutes les parties : XML, médias, relations, etc. Le dénominateur est la taille du document d’entrée. L’ouverture réelle avec Word / Excel / PowerPoint 16.0 a été vérifiée ; WPS reste non testé. Les documents signés numériquement ou chiffrés au niveau ZIP sont exclus.

## 🖼️ Aperçu

| 7z et chiffrement — interface anglaise | À propos — interface anglaise |
|---|---|
| ![Options 7z et AES-256](docs/images/encryption-en.png) | ![Version, auteur, dépôt et soutien](docs/images/about-en.png) |

<details>
<summary>Thème clair et interface chinoise</summary>

![Thème clair](docs/images/main-light.png)

![Interface chinoise](docs/images/main-dark.png)

</details>

Le menu des paramètres regroupe langue, thème clair/sombre/système et couleur d’accent. `Ctrl+A` sélectionne tout, `Delete` retire les entrées, `Tab` / `Shift+Tab` déplace le focus et `Esc` annule la tâche active.

## 🛠️ Exécution et compilation

L’application Windows est native, en C++, et ne nécessite ni Python, Qt, WebView, 7-Zip, ni DLL de chiffrement externe à l’exécution. **GUI et CLI sont intégrées dans le même `Evihcra.exe`, lié statiquement** : double-clic pour l’interface, arguments de commande pour la CLI.

La compilation nécessite les outils C++ de Visual Studio, le SDK Windows, CMake et Ninja :

```powershell
./tools/build.ps1 -Arch x64
```

Résultat : `build/windows-x64-release/Evihcra.exe`. Choisir `-Arch x86` ou `-Arch arm64` pour les autres architectures Windows. Linux propose la CLI. Voir le [guide de développement, en chinois](CONTRIBUTING.md).

macOS utilise une application AppKit native `.app`, distribuée en Universal pour Intel / Apple Silicon ; la CLI est dans `Evihcra.app/Contents/MacOS/Evihcra`. Android utilise Compose Material 3 et le même cœur C++, avec Android 7.0+ et arm64-v8a / armeabi-v7a / x86_64. L’importation et l’enregistrement passent par le sélecteur système ; les entrées sont copiées en flux dans le cache privé avant traitement. Prévoir de la place pour ce cache et pour la sortie. L’APK actuel est un paquet de test signé avec une clé de débogage ; la validation sur appareils physiques et la signature de production restent à faire. HarmonyOS est reporté.

## ⌨️ Ligne de commande

Exécuter depuis le dossier du programme :

```powershell
# Estimer uniquement
.\Evihcra.exe plan "documents" -o "documents.zip" --target 300 --json
# Créer l’archive
.\Evihcra.exe create "documents" -o "documents.zip" --target 300
# Tolérance de ±0,1 point de pourcentage
.\Evihcra.exe create "data.bin" -o "data.gz" --target 300 --tolerance 0.1
# Chiffrer en 7z avec saisie interactive du mot de passe
.\Evihcra.exe create "documents" -o "documents.7z" --encryption aes256 --ask-password
# Maximiser dans le modèle actuel
.\Evihcra.exe create "data.bin" -o "maximum.zip" --maximize
# Réencoder un DOCX qui reste directement ouvrable
.\Evihcra.exe create "original.docx" -o "larger.docx" --target 300
```

`formats` affiche les capacités. `--lang zh|ja|ko|en|fr|ru|ar|tr` sélectionne la langue (`--lang fr` pour le français). `--json` conserve les noms de champs machine. Utiliser `--ask-password` ou `--password-stdin` ; aucun argument ne reçoit de mot de passe en clair. Toutes les options figurent dans `--help`. Dans `cmd.exe` interactif, `start /wait "" Evihcra.exe ...` permet d’attendre ce programme du sous-système graphique ; les scripts et les pipelines peuvent l’appeler directement.

Codes de sortie : `0` réussite, `2` arguments ou contraintes invalides, `3` erreur d’exécution, `130` annulation.

## 🧪 Gros fichiers et exemples fournis

Les lectures et écritures se font par blocs, sans charger tout le fichier en mémoire. Les anciennes limites de 64 MiB / 256 MiB ont été retirées. Il n’existe aucun plafond applicatif par défaut sur les tailles, le nombre d’entrées ou de blocs. Des limites volontaires restent disponibles : `--max-input-mib`, `--max-output-mib`, `--max-blocks` ; leur valeur par défaut `0` signifie sans limite.

ZIP64 est automatique dès qu’une taille, un décalage ou un nombre d’entrées dépasse ZIP32. L’espace disque, le système de fichiers et les plages d’entiers du format restent contraignants. Une annulation ou une erreur d’écriture supprime la sortie temporaire sans écraser de fichier existant.

Les vérifications comprennent une entrée de plus de 4 GiB produisant un ZIP64 d’environ 7,5 GiB, extrait indépendamment, et un ZIP64 de 65 536 entrées. Les tampons de données restent fixes ; les noms et métadonnées de répertoire augmentent avec le nombre d’entrées.

Les trois originaux de l’article, `notes.txt`, `sample.bin`, `table.csv`, et le véritable [`demo-300.zip`](实验文件/demo-300.zip) se trouvent dans [`实验文件/`](实验文件/). Extraire pour comparer, ou ajouter les trois fichiers au programme pour essayer.

## 📋 Limites actuelles

- La maximisation ne concerne que le modèle actuel et les limites explicitement choisies. Aucun optimum mathématique global n’est revendiqué ; le planificateur multifichier ne garantit pas non plus la solution globalement la plus proche.
- **33100% est une borne grossière de l’ancienne analyse du flux DEFLATE brut, pas un réglage de maximisation généralement atteignable.** En maximisation, chaque bloc DEFLATE ne contient qu’un octet : les 286 longueurs de code littéral/longueur et les 30 longueurs de code de distance sont écrites avec des codes de longueur de 7 bits, et le symbole de fin de bloc comme le littéral occupent 15 bits chacun, soit 2316 bits par octet ; le flux brut tend vers environ 28950%. Sous la contrainte d’au moins un octet par bloc, c’est la borne supérieure des blocs dynamiques RFC 1951, hors conteneur ; une petite archive complète peut dépasser ce ratio. Une entrée de 1 octet nommée `one.bin` donne un ZIP de 402 octets (40200%), qui s’extrait avec Python, Info-ZIP et 7-Zip. Tant que le ratio cible reste à la portée de l’ancien modèle, la sortie est identique octet pour octet à celle de 0.1.1 ; les en-têtes les plus larges, les blocs codés LZMA et le XZ multi-Block n’interviennent qu’au-delà. Le XZ multi-Block utilise une vérification SHA-256 : les bibliothèques de décodage qui ne gèrent que les vérifications CRC (comme lzma-rs 0.3 en Rust) ne peuvent pas le lire ; l’Index XZ ne pouvant dépasser 16 GiB, le nombre de Blocks cesse d’augmenter au-delà d’environ 8,6 milliards. Les flux extrêmes de 0.1.1 passent le décodage indépendant par segments de 1 / 7 / 97 / 65536 octets ; les flux volontairement tronqués sont détectés comme incomplets. Les intergiciels doivent traiter toute entrée non consommée et vérifier fin de flux, sommes de contrôle et longueur réelle. L’archive et l’intergiciel du signalement initial ne sont pas disponibles ; sa cause reste non confirmée.
- Les octets, chemins et répertoires vides sont préservés, mais pas l’intégralité des horodatages, ACL et autres métadonnées du système de fichiers.
- Windows x64 / x86 ont des vérifications d’exécution ; celles de l’interface concernent surtout x64. Windows ARM64 est compilé en croisé, sans validation sur matériel cible. Les vérifications JNI, décodage indépendant et Unicode Android passent sur émulateur Android 13 x86_64 ; le matériel ARM reste non testé. Les résultats distants macOS sont dans Actions. L’interface Linux native n’est pas implémentée.

## 💖 Confidentialité et soutien

Les fichiers et mots de passe restent sur votre machine : aucun envoi, connexion réseau ou télémétrie. Seuls la langue, le thème et la couleur d’accent sont enregistrés, jamais les mots de passe.

Si cette expérience un peu absurde vous plaît, le bouton de soutien dans la fenêtre À propos permet d’offrir un en-cas à l’auteur. C’est facultatif, sans effet sur les fonctions. L’image du QR code est intégrée à l’EXE et s’affiche hors ligne, même avec l’EXE seul.

## 📝 Nouveautés

### 0.1.3

- **Ajouts** : planification et création selon une taille cible en octets (`--target-size` / `--size-tolerance` et sélecteur d’unité dans les interfaces, merci à @bupt-lxc) ; modes d’horodatage d’archive (`--mtime` : source, actuel, personnalisé ou fixe `1980-01-01`).
- **Améliorations** : plafond d’expansion Bloatli niveau 11 relevé (merci à @maxinglo) ; ajout du projet aval `evihcra-bern` aux remerciements et vérification de version de l’APK Android lors de l’empaquetage.
- **Corrections** : extensions Office dupliquées sous Windows, métadonnées de dossiers 7z, compilation GDI+ sous `NOMINMAX`, cas limites d’arguments CLI et validation Huffman/CRC lors du réencodage Office.

Historique complet dans [CHANGELOG.md](CHANGELOG.md).


## 🌈 Communauté

- [Linux.Do](https://linux.do) — ce projet apprécie beaucoup la communauté LinuxDo !
- Merci à [@mitian233](https://github.com/mitian233) pour l’interface macOS native. Le prototype Linux GUI / AppImage de [@xinaovo](https://github.com/xinaovo) fait l’objet d’un suivi séparé dans l’[issue nº 2](https://github.com/Henglie/Evihcra/issues/2).
- Projet aval et remerciements : merci à [@MCDFsteve](https://github.com/MCDFsteve) pour le portage tiers à interface native [evihcra-bern](https://github.com/MCDFsteve/evihcra-bern) (développé avec le framework Rust d’UI native déclarative [Bern](https://github.com/AimesSoft/Bern), réutilisant le cœur C/C++17 via FFI sur macOS, Windows, Linux, Android et iOS ; voir l’[issue nº 15](https://github.com/Henglie/Evihcra/issues/15)).

## ⭐ Évolution des étoiles

[![Évolution des étoiles GitHub](https://api.star-history.com/svg?repos=Henglie/Evihcra&type=Date)](https://www.star-history.com/#Henglie/Evihcra&Date)

## 📚 Documentation et licence

- [Article de présentation, en chinois](介绍文章.md) · [Guide de développement, en chinois](CONTRIBUTING.md) · [Preuve des bornes de ratio, en anglais](docs/BOUNDS_PROOF_EN.md)
- Dépôt public : https://github.com/Henglie/Evihcra
- Auteur : 恒烈 / Henglie / EternalBlaze.
- Sous [Apache License 2.0](LICENSE) ; composants intégrés dans [NOTICE](NOTICE).
- Copyright © 2026 Henglie.
