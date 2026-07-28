# Rapport d'avancement — Integration du use case Singularity dans GoodKit

**Projet :** GoodKit / vmobserver-membrane  
**Auteur :** Bala Andegue (BATALAB)  
**Date :** 28 juillet 2026  
**Periode couverte :** finalisation de l'integration payload + detection VMI  
**Statut :** integration technique realisee, validation dynamique a faire

---

## 1. Contexte et objectif

GoodKit est un cadre d'observation de machines virtuelles. Une machine cible (guest) peut etre infectee par un malware ou un rootkit. Une ou plusieurs machines observatrices (observers) partagent le meme hyperviseur Firecracker et introspectent la memoire de la cible via le transporteur `virtio_observer`.

L'objectif de cette etape est d'integrer le rootkit Linux **Singularity** (projet MatheuZSecurity, code C, module noyau) comme cas d'usage complet dans GoodKit :

1. le charger dans le guest comme charge utile ;
2. le detecter depuis l'observer par introspection memoire (VMI) ;
3. documenter et automatiser le build.

Un echafaudage existait deja (IOCTL, squelette noyau, injecteur). Ce rapport decrit le travail qui complete ce socle.

---

## 2. Etat avant cette etape

| Element | Etat |
|---------|------|
| Header UAPI Singularity | Present |
| IOCTL `OBSERVER_UC_IOCTL_ROOTKIT_SINGULARITY` (id 21) | Present |
| `use_case_singularity.c` (squelette) | Present, mais parcourait les processus de l'observer, pas de la cible |
| Enregistrement `ioctl_injector` | Present |
| Payload Singularity sous `usecase/` | Absent |
| Chargement dans `guest-bloated` | Absent |
| Config Firecracker dediee | Absente |
| Compilation du `.ko` contre `linux-6.18` | Non realisee |

Le rapport LaTeX `rapport_singularity.tex` (2 juin 2026) documentait deja les fondations architecturales et listait comme prochaine etape le codage de la logique de detection et le deploiement dynamique.

---

## 3. Architecture du cas d'usage

Le schema ci-dessous resume le flux complet une fois l'integration en place.

```text
+---------------------------+          +-----------------------------+
|  Guest (cible)            |          |  Observer (side-VM)         |
|  guest-bloated.ext4       |          |  observer.ext4              |
|                           |          |                             |
|  init.sh                  |          |  init.sh                    |
|    -> insmod singularity.ko|         |    -> /app USE_CASE_...     |
|                           |          |                             |
|  Singularity LKM          |  memoire |  ioctl_injector             |
|  - hide /proc (getdents)  |  partagee|    -> ioctl ROOTKIT_SING.   |
|  - kill -59 (root+hide)   | <------->|  virtio_observer            |
|  - self-hide module (~5s) |          |    -> use_case_singularity  |
|                           |          |       for_each_process_     |
|                           |          |       in_target(...)        |
+---------------------------+          +-----------------------------+
                 \                            /
                  \                          /
                   v                        v
              +----------------------------------+
              |     Firecracker (VMM modifie)    |
              |     access_target_memory: true   |
              +----------------------------------+
```

Point important pour la detection : Singularity cache les processus en filtrant les listages `/proc` (getdents). Il ne retire pas les `task_struct` de la liste noyau. L'observer qui marche la task list cible voit donc encore les PID caches. C'est l'ecart classique entre la vue in-guest et la vue VMI.

---

## 4. Travaux realises

### 4.1 Vendoring du payload

Les sources de `~/Singularity` ont ete copiees dans :

`usecase/singularity/`

Le Makefile a ete adapte pour compiler contre l'arbre noyau du projet :

```text
KDIR ?= ../../linux-6.18/
```

au lieu de `/lib/modules/$(uname -r)/build`.

Fichiers principaux conserves : `main.c`, `modules/*.c`, `ftrace/`, `include/`, scripts de trigger ICMP, README d'origine.

### 4.2 Compilation du module

La premiere compilation a echoue au `modpost` : le fichier `linux-6.18/Module.symvers` ne contenait que 130 exports (fichier incomplete / ecrase), alors que `vmlinux.symvers` en contenait environ 8927.

Correction appliquee :

1. restauration de `Module.symvers` depuis `vmlinux.symvers` ;
2. automatisation de cette restauration dans la cible `make rootkit` du Makefile racine.

Resultat : `singularity.ko` produit (environ 283 Ko), copie dans `images_builder/guest-bloated/`.

### 4.3 Branchement guest

| Fichier | Modification |
|---------|--------------|
| `Makefile` (racine) | `RK := cred-load singularity` ; restauration Module.symvers ; copie des `.ko` vers guest-bloated |
| `rk.sh` | ajout de la compilation Singularity |
| `images_builder/guest-bloated/init.sh` | chargement conditionnel de tous les `.ko` presents, dont `singularity.ko` |

### 4.4 Detection VMI (observer)

Le fichier `use_case_singularity.c` a ete reecrit pour :

- resoudre les symboles cible (`init_task`, `tasklist_lock`, `qnodes`, etc.) ;
- parcourir les processus avec `for_each_process_in_target` ;
- appliquer des heuristiques (mode 1) : `PF_INVISIBLE`, noms suspects (`singularity`, `zer0t`, `matheuz`, masquerade `[kworker/0:1]`) ;
- scanner la liste des modules pour un nom contenant `singularity` (utile avant le self-hide a 5 secondes).

Modes exposes via l'injecteur :

| Mode | Comportement |
|------|----------------|
| 0 | Enumeration d'un echantillon de processus cible |
| 1 | Heuristiques + scan modules |
| 2 | Recherche d'un PID donne + scan modules |

Invocation :

```text
/app USE_CASE_ROOTKIT_SINGULARITY [pid] [mode] [flags]
```

### 4.5 Configuration et documentation

| Artefact | Role |
|----------|------|
| `cfg_singularity.yml` | Config Firecracker : guest-bloated + observer en mode heuristique |
| `usecase/singularity/GOODKIT.md` | Note courte d'integration |
| `README.md` | Ajout de `USE_CASE_ROOTKIT_SINGULARITY` dans le tableau des use cases |
| `documents/rapports/2026-07-28_integration_singularity.md` | Ce rapport |

Le noyau `vmlinux` a ete relie avec succes (28 juillet 2026, 14:37). Le symbole `run_use_case_monitoring_singularity` est present dans le binaire.

---

## 5. Cartographie des fichiers touches

### Crees

| Chemin | Role |
|--------|------|
| `usecase/singularity/` (arbre source) | Payload rootkit |
| `usecase/singularity/GOODKIT.md` | Doc integration GoodKit |
| `cfg_singularity.yml` | Lancement experimental |
| `documents/rapports/2026-07-28_integration_singularity.md` | Rapport d'avancement |

### Modifies

| Chemin | Nature |
|--------|--------|
| `linux-6.18/drivers/virtio/virtio_observer/use_case_singularity.c` | Detection VMI cible |
| `Makefile` | RK, Module.symvers, copie des rootkits |
| `rk.sh` | Build Singularity |
| `images_builder/guest-bloated/init.sh` | insmod resilient |
| `README.md` | Documentation use case |

### Deja presents (inchanges dans leur role)

| Chemin | Role |
|--------|------|
| `virtio_observer_uc_rootkit_singularity.h` | UAPI |
| `virtio_observer_transporter.h` / `.c` | IOCTL 21 |
| `ioctl_injector/...` | Dispatch userland |
| `rapport_singularity.tex` | Rapport de phase precedente |

---

## 6. Sequence de build recommandee

```text
1. make rootkit
      |  compile usecase/singularity/singularity.ko
      |  restaure Module.symvers si besoin
      v
2. make kernel && make ioctl
      |  vmlinux avec use_case_singularity
      |  binaire /app
      v
3. Activer guest-bloated dans ROOTFS du Makefile
      v
4. make images
      |  produit guest-bloated.ext4 et observer.ext4
      v
5. Lancer Firecracker avec cfg_singularity.yml
```

Commande de lancement :

```bash
cd firecracker-main
./target/release/firecracker --no-api --config-file ../cfg_singularity.yml --no-seccomp
```

---

## 7. Limites et points d'attention

1. **Image guest-bloated** : la variable `ROOTFS` du Makefile n'inclut pas encore `guest-bloated` par defaut. Il faut l'activer pour regenerer l'image contenant `singularity.ko`.

2. **Self-hide du module** : environ 5 secondes apres `insmod`, Singularity se retire de la liste des modules. Le scan modules de l'observer peut donc rater le module s'il demarre trop tard. La detection par task list reste pertinente.

3. **Pas de dechargement propre** : le README Singularity indique qu'un reboot est necessaire. Avec Firecracker, cela correspond a recreer la VM.

4. **Validation dynamique** : la chaine a ete validee par compilation et presence des symboles. Un run Firecracker avec capture `dmesg` observer reste a faire.

5. **Taille du depot** : l'arbre contient `linux-6.18` et Firecracker. Les artefacts de build (`.o`, `.ko`, `vmlinux`, rootfs) doivent rester ignores par Git.

---

## 8. Prochaines etapes

| Priorite | Action | Critere de succes |
|----------|--------|-------------------|
| Haute | Inclure `guest-bloated` dans `ROOTFS` et reconstruire l'image | `singularity.ko` present dans le rootfs |
| Haute | Run Firecracker avec `cfg_singularity.yml` | Logs `[Singularity]` visibles cote observer |
| Moyenne | Scenario `kill -59` dans le guest puis mode 1 / mode 2 | PID cache dans `/proc` guest mais vu par VMI |
| Moyenne | Enrichir la detection (ftrace hooks, `tainted_mask`, port 8081) | Couverture au-dela des processus |
| Basse | Aligner le rapport LaTeX avec ce rapport Markdown | Documentation homogene |

---

## 9. Conclusion

L'integration Singularity dans GoodKit n'est plus un simple squelette IOCTL : le payload est vendored et compilable contre `linux-6.18`, le guest peut le charger, et l'observer dispose d'une detection qui lit la memoire de la cible. La prochaine jalon est la campagne d'execution dynamique sous Firecracker pour confirmer le comportement de bout en bout.
