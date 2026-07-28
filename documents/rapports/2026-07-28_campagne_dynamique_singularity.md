# Rapport d'avancement — Campagne d'execution dynamique Singularity

**Projet :** GoodKit / vmobserver-membrane  
**Date :** 28 juillet 2026  
**Objectif :** confirmer le comportement de bout en bout sous Firecracker  
**Statut :** campagne executee ; pipeline partiellement valide ; deux blocages identifies

---

## 1. Objectif de la campagne

Verifier que la chaine complete fonctionne :

1. construire les images guest et observer contenant `singularity.ko` et `/app` ;
2. demarrer Firecracker avec une cible infectee et un observer ;
3. charger Singularity dans le guest ;
4. declencher `USE_CASE_ROOTKIT_SINGULARITY` cote observer ;
5. observer des traces VMI coherentes (processus cible, modules, heuristiques).

---

## 2. Preparation de l'environnement

### 2.1 Contraintes constatees

| Element | Etat sur la machine de test |
|---------|-----------------------------|
| KVM (`/dev/kvm`) | Disponible pour l'utilisateur `ndoumin` |
| Docker / Podman | Absents |
| `sudo` | Inutilisable dans cet environnement |
| Images `*.ext4` | Absentes au depart |
| Binaire Firecracker | Present (`v1.5.0` fork GoodKit) |
| `vmlinux` | Present (relie le 28 juillet 2026, 14:37) |

### 2.2 Contournements

Un script sans Docker a ete ajoute : `scripts/build_rootfs_nodocker.sh`.

Il part d'un Alpine minirootfs, copie `init.sh`, `singularity.ko` et `/app`, puis produit :

- `images_builder/rootfs/guest-bloated.ext4`
- `images_builder/rootfs/observer.ext4`

Le guest `init.sh` a ete adapte pour rester actif sans shell interactif :

```text
echo "guest ready"; while true; do sleep 3600; done
```

### 2.3 Point critique Firecracker

Dans ce fork, `run_without_api()` est un stub qui retourne immediatement `Ok(())`.

Par consequent, **`--no-api` ne demarre aucune VM**.

Le chemin fonctionnel est celui de l'API / Membrane :

```text
./target/release/firecracker --api-sock ... --no-seccomp --config-file ../cfg_singularity.yml
```

La console serie de l'observer est ecrite dans le fichier :

`firecracker-main/Observer_n°0`

La console de la cible sort sur stdout lorsqu'on n'utilise pas `--observer-console`.

---

## 3. Schema de la campagne

```text
Host
  |
  |  Firecracker (Membrane, API sock)
  +-- Target VM (guest-bloated.ext4)
  |     init.sh
  |       -> insmod /singularity.ko
  |       -> "guest ready" + sleep
  |
  +-- Observer VM (observer.ext4)   [ObserverAfterTarget]
        init.sh
          -> /app USE_CASE_ROOTKIT_SINGULARITY 0 1
               -> ioctl OBSERVER_UC_IOCTL_ROOTKIT_SINGULARITY
                    -> run_use_case_monitoring_singularity()
```

---

## 4. Deroulement et resultats

Deux runs principaux ont ete capturs. Les journaux sont dans :

`documents/rapports/campagne_2026-07-28_singularity/`

| Fichier | Contenu |
|---------|---------|
| `console_target.out` | Console serie de la VM cible |
| `observer_console.txt` / `observer_console_run2.txt` | Console serie de l'observer |
| `firecracker.log` | Logs VMM |
| `console_api.out` | Sortie hote du premier run API |

### 4.1 Cote cible (guest)

Traces extraites de `console_target.out` :

```text
insmod /singularity.ko
singularity: loading out-of-tree module taints kernel.
singularity: module verification failed: signature and/or required key missing - tainting kernel
guest ready
usercopy: Kernel memory overwrite attempt detected to process stack (...)
kernel BUG at mm/usercopy.c:102!
Modules linked in: singularity(OE)
Kernel panic - not syncing: Attempted to kill init! exitcode=0x0000000b
```

Interpretation :

| Etape | Resultat |
|-------|----------|
| Boot Linux 6.18.0 dans Firecracker | OK |
| Montage rootfs ext4 | OK |
| Execution de `/init.sh` | OK |
| `insmod /singularity.ko` | OK (module charge, kernel tainte) |
| Stabilite apres charge | ECHEC : crash `HARDENED_USERCOPY` puis panic de init |

Le module Singularity se charge bien contre le noyau 6.18 du projet, mais declenche ensuite un abort usercopy (copie utilisateur invalide dans un hook du rootkit). Cela provoque la mort du processus init et un panic.

### 4.2 Cote observer

Traces extraites de la console observer :

```text
Lunch usecase: USE_CASE_ROOTKIT_SINGULARITY 0 1
############ request_symbol_table failed with error -12
############ Running use case Singularity
[Singularity] start monitoring (target_pid=0, mode=1, flags=0x0)
[Singularity] symbol 'init_task' not found
ioctl: Invalid argument
Kernel panic - not syncing: Attempted to kill init!
```

Interpretation :

| Etape | Resultat |
|-------|----------|
| Boot observer + transporteur virtio | OK |
| Mapping memoire cible (1 GiB) | OK |
| Reception des tailles de symboles depuis le VMM | OK (tailles ~2.7 Mo / ~4.8 Mo annoncees) |
| Allocation locale `request_symbol_table` | ECHEC (`-12` = `ENOMEM`) |
| Dispatch ioctl Singularity | OK (le case est bien atteint) |
| Lookup `init_task` via `symbols_multilookup` | ECHEC (table absente) |
| Heuristiques VMI / parcours task list | Non evalue (bloque en amont) |

Le message userspace affiche aussi `Running use case USE_CASE_ALLOC_PAGES` alors que le noyau journalise bien Singularity : il s'agit d'un libelle incorrect cote injecteur, sans impact sur le dispatch reel.

### 4.3 Chronologie synthétique

```text
t ~ 0.0s   Boot cible et observer (policy AfterTarget)
t ~ 1.7s   Observer : echec allocation table de symboles (ENOMEM)
t ~ 1.8s   Cible : insmod singularity.ko reussi
t ~ 2.2s   Cible : BUG usercopy puis panic
t ~ 2.5s   Observer : /app demarre, ioctl Singularity
t ~ 2.8s   Observer : init_task introuvable, fin / panic init
```

---

## 5. Verdict de la campagne

| Objectif | Verdict |
|----------|---------|
| Images bootables sous Firecracker | Atteint |
| Infection guest par Singularity (`insmod`) | Atteint |
| Declenchement du use case observer | Atteint |
| Detection VMI bout-en-bout | Non atteint |
| Stabilite runtime | Non atteint |

La campagne **valide le branchement** (images, Membrane, IOCTL, charge du LKM). Elle **ne valide pas encore** une detection VMI utile, a cause de deux defauts independants.

---

## 6. Analyse des deux blocages

### 6.1 `request_symbol_table` retourne `-ENOMEM`

Dans `virtio_observer_transporter.c`, l'observer alloue deux blocs contigus via `__get_free_pages` pour les noms et la table de symboles. Avec des tailles de l'ordre de plusieurs megaoctets, `get_order(...)` demande des pages physiquement contigues. L'allocation echoue tot au boot (fragmentation / pression memoire).

Sans cette table, aucun use case base sur `symbols_multilookup` (Singularity inclus) ne peut resoudre `init_task`.

Pistes :

- augmenter encore la RAM observer (essai a 2048 MiB deja prepare dans `cfg_singularity.yml`) ;
- allouer par `vmalloc` / `kvmalloc` au lieu de pages contigues ;
- reduire la table de symboles transmise ;
- reessayer l'allocation apres un delai ou avec `__GFP_RETRY_MAYFAIL`.

### 6.2 Crash Singularity (`usercopy_abort`)

Le noyau GoodKit active les barrieres usercopy. Singularity effectue une copie utilisateur jugee invalide (offset / taille incoherents vers une stack processus). Le BUG tue le contexte courant ; comme init est implique, la VM cible panique.

Pistes :

- identifier le hook fautif (trace : `strncpy_from_user` depuis le module) ;
- adapter Singularity au `HARDENED_USERCOPY` de Linux 6.18 ;
- ou, pour les tests lab uniquement, relacher temporairement la config noyau (moins desirable).

---

## 7. Artefacts ajoutes pour reproduire

| Chemin | Role |
|--------|------|
| `scripts/build_rootfs_nodocker.sh` | Build des ext4 sans Docker |
| `scripts/run_singularity_campaign.sh` | Lancement campagne + extraction des greps |
| `cfg_singularity.yml` | Config Membrane (observer 2048 MiB) |
| `documents/rapports/campagne_2026-07-28_singularity/` | Journaux bruts de la campagne |

Commande de reproduction :

```bash
./scripts/build_rootfs_nodocker.sh   # si images absentes
./scripts/run_singularity_campaign.sh
```

---

## 8. Prochaines etapes

| Priorite | Action | Critere de succes |
|----------|--------|-------------------|
| Haute | Corriger l'allocation de la table de symboles (ENOMEM) | `init_task` resolu dans les logs observer |
| Haute | Corriger ou isoler le crash usercopy de Singularity | Guest stable apres `insmod` + sleep |
| Moyenne | Relancer la campagne mode 1 puis mode 2 (PID cache) | Logs `[Singularity] suspicious` / `FOUND` |
| Moyenne | Scenario `kill -59` dans le guest une fois stable | Ecart /proc vs VMI demontre |
| Basse | Corriger le libelle userspace `USE_CASE_ALLOC_PAGES` | Message CLI coherent |

---

## 9. Conclusion

La campagne dynamique sous Firecracker a demontre que GoodKit peut demarrer une cible infectee par Singularity et declencher le use case d'observation associe. Le chemin Membrane (sans `--no-api`) est le seul chemin viable dans l'etat actuel du fork.

Le comportement de bout en bout n'est pas encore confirme : la detection VMI est bloquee par l'echec d'allocation de la table de symboles, et le guest s'effondre peu apres le chargement du rootkit a cause d'un BUG usercopy. Ces deux points constituent le prochain lot de travail avant une campagne de validation positive.
