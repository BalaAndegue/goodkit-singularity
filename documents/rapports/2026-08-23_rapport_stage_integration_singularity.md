# Intégration de Singularity comme cas d’usage VMI dans GoodKit

**Rapport — BetaLab**

| | |
|---|---|
| Auteur | Bala Andegue |
| Encadrement académique | Pr. Alain Tchana |
| Encadrement laboratoire | Dr Bessala Bessala Parfait Célestin |
| Plateforme | GoodKit / Firecracker / linux-6.18 |
| Date | 23 août 2026 |
| Campagne de référence | `campagne_2026-08-23_soir5` |

---

## Résumé

Ce rapport décrit l’intégration du LKM *Singularity* (MatheuZSecurity) comme **cas d’usage de détection hors de la cible** dans le framework GoodKit. Le fil directeur n’est pas d’inventorier toutes les techniques du rootkit. Il est de montrer qu’un observeur **isolé par virtualisation**, colocalisé avec la VMM, peut encore lire des structures du noyau cible que le malware a déjà soustraites aux interfaces in-guest (`/proc`, `lsmod`, `getdents`).

C’est exactement le **gap sémantique** du cadre GOODKIT : pour interpréter la mémoire brute d’une VM, il faut une table de symboles et le format des structures (`task_struct`, `module`). Une fois ces informations disponibles, l’observeur parcourt la **liste chaînée des `task_struct`** plutôt que l’arbre `/proc`. Singularity filtre `/proc` et `getdents` ; il ne retire pas le processus de cette liste. D’où un écart de vue mesurable.

Le travail a été mené en plusieurs jalons (squelette IOCTL en juin, portage du payload et correctifs runtime en juillet, chargement réel sur linux-6.18 et campagne VMI en août). La campagne du 23 août 2026 confirme, sur une VM Firecracker Alpine, la détection du marqueur `sg_marker` et du module `singularity` **avant** son auto-masquage.

---

## 1. Contexte

### 1.1 Observabilité des machines virtuelles

Dans un cloud, un observeur (détection d’intrusion, forensic, supervision) a besoin d’accéder à l’état d’une VM cible. S’il s’exécute **dans** la cible, le malware peut le voir, le désactiver, ou lui mentir. C’est le scénario classique du cadre GOODKIT : un malware qui se cache de l’observeur in-guest.

La *Virtual Machine Introspection* (VMI) inverse le point de vue. L’observeur lit la mémoire et les registres **depuis l’extérieur**. GoodKit pousse cette idée plus loin que le modèle « agent dans le hôte + libvmi » : l’observeur est une **seconde VM**, isolée de la cible **et** du fournisseur, mais colocalisée dans le **même processus VMM** (Firecracker). Le cadre GOODKIT nomme *membrane* la couche qui expose la mémoire cible à cette side-VM, avec une translation d’adresses linéaire par régions.

Un bon observeur, dans ce cadre, doit être isolé, frugal, fiable, suffisamment performant, flexible, et imposer un surcoût acceptable à la cible. Il a besoin d’un **canal de communication observeur–VMM** et de **mécanismes d’observabilité** (probes / actionneurs) : I/O, registres au sortir des VMEXIT, taille mémoire de la cible, parsing de la table des symboles, actions sur la VMM.

### 1.2 Le gap sémantique

Lire des octets ne suffit pas. Pour retrouver une liste de processus, il faut :

1. la table des symboles du noyau cible (`init_task`, `modules`, …) ;
2. le format des structures (`task_struct`, `module`).

À partir de là, deux observables du même phénomène « processus » existent :

| Vue | Source | Contrôlable par un LKM in-guest |
|---|---|---|
| In-guest | `/proc`, `ps`, `lsmod` | oui (hooks `getdents`, `/proc`) |
| VMI | liste `task_struct`, liste `module` | seulement si le malware unlink ces listes |

GoodKit parcourt la deuxième vue. C’est le fondement du cas d’usage Singularity.

### 1.3 Cohérence mémoire

La mémoire cible est mappée dans l’observeur. Accéder à une structure en cours de mutation peut donner un résultat faux. Les approches classiques pausent la VM, dumpent la mémoire, ou restent optimistes. L’approche retenue dans GoodKit est d’agir **comme une entité de la cible** : accès libre aux structures peu mutées (table des syscalls), prise des verrous pour les structures partagées. Le parcours de la liste des `task_struct` depuis l’observeur en est l’exemple canonique — et celui utilisé ici.

### 1.4 Objectif du stage sur ce cas d’usage

Montrer, de bout en bout, qu’un rootkit LKM réel peut être :

1. compilé et chargé dans une cible Firecracker linux-6.18 ;
2. invisible pour `ps` / `/proc` après masquage ;
3. encore visible pour l’observeur GoodKit via IOCTL, sur la liste des tâches et, pendant une fenêtre courte, sur la liste des modules.

---

## 2. Travaux connexes (sélection)

Seules les références qui **cadrent directement** ce travail sont retenues. Les papiers ransomware / analyse de disque du dossier `related_work` (UNVEIL, etc.) illustrent un autre métier (forensic disque) ; ils ne structurent pas ce cas d’usage.

| Référence | Pourquoi elle cadre |
|---|---|
| Garfinkel & Rosenblum, NDSS 2003 | Article fondateur de la VMI pour la détection d’intrusion : l’IDS vit hors de la cible. |
| Payne et al., 2007 (XenAccess / lignée libVMI) | Outillage concret pour lire la mémoire d’une VM et reconstruire des objets noyau. |
| Bauman, Ayoade, Lin, 2015 | Survey VMI : taxonomie, gap sémantique, limites des vues reconstruites. |
| Fu & Lin, *EXTERIOR*, 2013 | Out-of-VM, shell / inspection dirigée par le noyau hôte — même famille « hors cible ». |
| Hofmann et al., OSCK, 2011 | Contrôle d’intégrité du noyau depuis l’extérieur. |
| Asrigo, Litty, Lie, 2006 | Using VMM pour observer des systèmes invités. |
| Zhao et al., 2017 | « Seeing through the same-PID » / écarts de vue processus. |
| Connelly et al., CloudSkulk, 2021 | Malware cloud-native qui joue avec la virtualisation — contrepoint au modèle in-guest. |
| Agache et al., Firecracker, NSDI 2020 | VMM retenue par GoodKit : process léger, microVM, isolation. |
| Thalheim et al., vmsh, 2022 | Side-VM / attachement d’outils à une VM déjà lancée — proche de la colocalisation observeur. |

Singularity lui-même n’est pas un papier académique. C’est un LKM public (ftrace, eBPF, hooks syscall, LKRG bypass) qui **instancie** le scénario « malware qui ment à `/proc` ». C’est pour cela qu’il a été choisi, plutôt qu’un rootkit jouet.

---

## 3. Plateforme GoodKit (rappel utile au cas d’usage)

GoodKit (implémentation de référence : *vmobserver-membrane*) assemble :

- **Firecracker** comme VMM unique hébergeant cible et observeur ;
- une **membrane** qui projette la RAM cible dans l’espace de l’observeur ;
- un **canal IOCTL** (observeur → VMM) pour demander des lectures structurées ;
- des **use cases** côté observeur (`/app USE_CASE_…`) qui consomment ces lectures.

Le cas d’usage Singularity ajoute l’IOCTL **21** (`GOODKIT_IOC_USE_CASE_ROOTKIT_SINGULARITY`). Le code observeur (`use_case_singularity.c`) ne parse pas `/proc`. Il appelle `for_each_process_in_target`, qui marche la liste `task_struct` via la membrane.

Les schémas du dossier Pisenti (sondes, streams, validation) décrivent la même idée à un autre niveau : une sonde produit un flux d’observables, une chaîne de validation compare des vues. Ici, le flux est « processus / module lus par VMI » et la validation est la **cross-view** avec ce que le guest affiche encore dans `ps`.

---

## 4. Ce que Singularity cache — et ce qu’il ne cache pas

D’après le code vendorisé (`usecase/singularity/`) et les notes de campagne :

| Surface | Technique | Visible dans `/proc` après hide ? | Visible en VMI GoodKit ? |
|---|---|---|---|
| Processus `sg_marker` | filtres `getdents` / `/proc` | non | **oui** (toujours dans `task_struct`) |
| Fichiers / dossiers | `getdents` | non | non (pas de walker fichiers) |
| Module `.ko` | `list_del` sur `struct module` après ~5 s | non (`lsmod`) | **oui pendant ~5 s**, puis non |
| Socket 8081 | hooks réseau | non (`ss`/`netstat`) | non |
| Traces eBPF | maps `pinned_list` / `prog_idr` | partiel | non |
| Journaux (`dmesg`) | reset buffer | non | non |
| LKRG | hooks notifiers | — | hors périmètre |

Donc GoodKit, **aujourd’hui**, démontre le cas « processus caché à `/proc` mais vivant dans le scheduler ». Il ne démontre pas une détection réseau, fichiers, eBPF ou LKRG.

---

## 5. Travail réalisé (jalons)

L’historique git et les rapports de juillet montrent une progression continue, pas un one-shot d’août.

### 5.1 Juin 2026 — Architecture et squelette

Le rapport LaTeX du 2 juin (`documents/rapports/rapport_singularity.tex`) pose déjà :

- la cible comme microVM Firecracker + rootfs Alpine ;
- l’observeur comme VM isolée qui parle à la VMM par IOCTL ;
- un use case « détection de processus masqués ».

À ce stade, le payload n’était pas encore le LKM réel.

### 5.2 28 juillet 2026 — Payload, VMI, correctifs runtime

Trois livrables le même jour :

1. **Intégration** (`2026-07-28_integration_singularity.md`)  
   Vendor du dépôt MatheuZSecurity, Makefile `KDIR` vers `linux-6.18`, `init.sh` (`insmod` + `sg_marker`), IOCTL 21, walker VMI, config `cfg_singularity.yml`.

2. **Campagne dynamique** (`2026-07-28_campagne_dynamique.md`)  
   Script `run_singularity_campaign.sh`, traces `TARGET` / `OBSERVER`, protocole avant/après hide.

3. **Validation fix1** (`2026-07-28_validation_singularity_fix1.md`)  
   Deux bugs bloquants du noyau custom :
   - allocation de la table de symboles : `ENOMEM` (order 11, `MAX_PAGE_ORDER=10`) → tables BSS ;
   - panic `HARDENED_USERCOPY` dans les hooks Singularity → `kmalloc` + `copy_from`/`copy_to`.  
   Après correctif : `insmod` stable et `DETECTED module name=singularity`.

4. **Campagne kill-59** (`2026-07-28_campagne_kill59.md`)  
   Le marqueur n’est **pas** un binaire exec. C’est un `sleep` dont `comm` vaut `sg_marker` (`prctl`). D’où le piège : `pgrep`/`pidof` ratent, `kill -9` sur le mauvais PID. Confirmation que l’observeur voit le PID réel (ex. 399) alors que `ps` ne l’affiche plus.

### 5.3 23 août 2026 — ABI 6.18, chargement réel, campagne VMI

Le diagnostic initial « Singularity est incompatible avec linux-6.18 » était **partiellement faux**. Le C compile. L’échec était au **modpost** : `Module.symvers` trop pauvre (~131 symboles). Cause : `CONFIG_TRIM_UNUSED_KSYMS=y` sur le noyau Firecracker minimal. Les symboles existent dans `System.map` ; ils ne sont plus exportés.

Correctif : `# CONFIG_TRIM_UNUSED_KSYMS is not set` + `CONFIG_MODVERSIONS=y` dans `linux-6.18/patch.config`, rebuild, `Module.symvers` ~8928 symboles, `singularity.ko` 279 Ko, vermagic `6.18.0 SMP preempt mod_unload modversions`.

La campagne runtime a ensuite buté sur deux pièges d’environnement, pas sur le LKM :

1. RAM hôte saturée (cible 1024 MiB + observeur 2048 MiB) ;
2. `timeout(1)` + TTY du terminal : nouveau groupe de processus, Firecracker stoppé par **SIGTTIN** (~448 octets de console, arrêt à `Parsed VM resources`).

Correctif script : `timeout --foreground`, stdin `/dev/null`, `stdbuf`. Campagne `soir5` : VM construite en 74 ms, `insmod` OK, marqueur masqué, observeur `HIDDEN_MARKER_FOUND` + `DETECTED module singularity`.

---

## 6. Chaîne expérimentale

```
cfg_singularity.yml
        │
        ▼
scripts/run_singularity_campaign.sh
        │
        ├── firecracker  (API socket, PAS --no-api)
        │       ├── cible     linux-6.18 + guest-bloated.ext4
        │       └── observeur linux-6.18 + observer.ext4
        │
        ├── init.sh cible
        │       insmod /singularity.ko
        │       sleep 30 &  +  prctl(PR_SET_NAME, sg_marker)
        │       hide_pid  +  hide_file
        │
        └── observeur
                sleep 4
                /app USE_CASE_ROOTKIT_SINGULARITY 0 1
```

Points d’implémentation qui ont fait échouer des runs autrement « bons » :

- chemin de sortie **absolu** (le script fait `cd` dans `firecracker-main`) ;
- ne pas passer `--no-api` (talon vide dans ce fork) ;
- lancer hors TTY interactif, ou avec `--foreground` ;
- fenêtre observeur à 4 s : **avant** le self-hide du module (~5 s).

---

## 7. Résultats de la campagne du 23 août 2026

Sortie : `documents/rapports/campagne_2026-08-23_soir5/`  
Console cible : 18 246 octets (un run mort fait ~448 octets).

### 7.1 Cible — boot et chargement

**[Capture 1 — à coller : boot Firecracker + `Parsed VM resources` + `Target VM built in 74.256323ms`]**

```
[GOODKIT] Parsed VM resources: mem=1024M, vcpu=1
[GOODKIT] Target VM built in 74.256323ms
```

**[Capture 2 — à coller : `insmod` + bannières Singularity]**

```
[    0.111205] singularity: loading out-of-tree module taints kernel.
[    0.127215] [SINGULARITY]  Load the damn rootkit.  +  Stealth.  +  Profit.
```

Le module se charge. Le noyau 6.18 accepte le `.ko`. Les hooks ftrace / syscall / réseau / eBPF s’installent (journaux `[HOOK]`).

### 7.2 Cible — ce que le guest croit

**[Capture 3 — à coller : `ps` avant hide, ligne `sg_marker`]**

```
=== TARGET: process list BEFORE hide ===
  399 root   0:00 [sg_marker]
```

**[Capture 4 — à coller : hide + `ps` après, plus de `sg_marker`]**

```
[SINGULARITY] Process 399 hidden successfully
=== TARGET: process list AFTER hide ===
(sg_marker absent)
=== TARGET: guest ready ===
```

`/proc` a menti. Le processus 399 tourne toujours (`sleep`).

### 7.3 Observeur — vue VMI

**[Capture 5 — à coller : observeur, `HIDDEN_MARKER_FOUND` + `DETECTED module`]**

```
[SINGULARITY] HIDDEN_MARKER_FOUND pid=399 comm=sg_marker
[SINGULARITY] DETECTED module name=singularity
[SINGULARITY] RESULT hidden_marker=found hidden_pid=399 module=found
```

**[Capture 6 — à coller : `CROSS-VIEW`]**

L’observeur affiche une vue processus **avec** `sg_marker`. La cible, au même moment, l’a déjà retiré de `ps`. C’est la mesure du gap sémantique sur ce cas.

### 7.4 Synthèse chiffrée

| Observable | Cible (`ps` / `lsmod`) | Observeur (liste noyau) |
|---|---|---|
| `sg_marker` pid 399 | visible, puis **absent** | **présent** |
| module `singularity` | chargé, puis masqué après ~5 s | **présent** (fenêtre 4 s) |

---

## 8. Limites

1. **Pas une détection « Singularity complet ».** Fichiers, 8081, eBPF, LKRG, journaux : non instrumentés.
2. **Course avec `list_del`.** Après ~5 s le module disparaît aussi de la vue VMI actuelle.
3. **Reset `dmesg`.** Les preuves `printk` du chargement sont effacées dans le guest ; il faut la console Firecracker ou un dump observeur.
4. **Noyau custom.** `TRIM_UNUSED_KSYMS` et `HARDENED_USERCOPY` ont chacun cassé la chaîne. Un noyau stock 6.18 n’aurait pas le premier problème.
5. **Ressources hôte.** Deux microVM (1 GiB + 2 GiB) suffisent à faire échouer Firecracker si le swap est saturé.
6. **Cohérence.** Le walker actuel est une lecture ponctuelle, pas une prise de verrou documentée sur toute la liste.

---

## 9. Conclusion

Le cas d’usage est tenu : un LKM furtif réel s’exécute dans une cible GoodKit, ment à `/proc`, et reste visible depuis l’observeur parce que celui-ci ne passe pas par `/proc`. Ce résultat s’appuie sur l’architecture GOODKIT (observeur isolé, membrane, symboles + layout) et sur les correctifs de juillet (ENOMEM / usercopy / protocole `sg_marker`) autant que sur le déblocage ABI d’août.

La suite naturelle, toujours dans ce cadre, n’est pas d’empiler des hooks. C’est d’élargir les **observables VMI** (modules après `list_del`, sockets, maps eBPF) et de rapprocher la campagne des schémas de validation (sondes / streams) déjà utilisés dans le labo.

---

## Références

- Teguia, D. — *Framework d’observabilité pour les Machines Virtuelles* (présentation Orange / BetaLab, 2025). Gap sémantique, isolats, membrane, Firecracker.
- Garfinkel, T., Rosenblum, M. — *A Virtual Machine Introspection Based Architecture for Intrusion Detection*, NDSS, 2003.
- Payne, B. D., et al. — *Secure and Flexible Monitoring of Virtual Machines* (XenAccess), ACSAC, 2007.
- Bauman, E., Ayoade, G., Lin, Z. — *A Survey on Hypervisor-Based Monitoring*, ACM Comput. Surv., 2015.
- Fu, Y., Lin, Z. — *EXTERIOR: Using a Dual-VM Based External Shell for Guest-OS Introspection*, VEE, 2013.
- Hofmann, O. S., et al. — *Ensuring Operating System Kernel Integrity with OSck*, ASPLOS, 2011.
- Agache, A., et al. — *Firecracker: Lightweight Virtualization for Serverless Applications*, NSDI, 2020.
- Thalheim, J., et al. — *vmsh: Hypervisor-agnostic Guest Introspection for VMs*, 2022.
- Connelly, L., et al. — *CloudSkulk: A Nested Virtual Machine Based Framework…*, 2021.
- MatheuZSecurity — *Singularity* (LKM). https://github.com/MatheuZSecurity/Singularity
- Andegue, B. — rapports internes 2026-07-28 (intégration, campagne dynamique, fix1, kill-59) et `rapport_singularity.tex` (2026-06-02).

---

## Annexes — emplacements des captures

| # | Fichier source | Ce qu’il faut voir |
|---|---|---|
| 1 | `campagne_2026-08-23_soir5/console_target.out` | `Target VM built in 74ms` |
| 2 | idem | `insmod` + bannière SINGULARITY |
| 3 | idem | `ps` avant hide, pid 399 |
| 4 | idem | hide + `ps` après + `guest ready` |
| 5 | `campagne_2026-08-23_soir5/console_observer.out` | `HIDDEN_MARKER_FOUND` + `DETECTED module` |
| 6 | idem | `CROSS-VIEW` |
| 7 | `dmesg` cible (si encore disponible) | hooks ftrace / eBPF / LKRG — **illustration des capacités, pas de la détection VMI** |

Les traces complètes sont dans `documents/rapports/campagne_2026-08-23_soir5/`.
