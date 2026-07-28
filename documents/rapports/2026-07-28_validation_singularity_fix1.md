# Rapport d'avancement — Correction des blocages et campagne de validation

**Projet :** GoodKit / vmobserver-membrane  
**Date :** 28 juillet 2026  
**Statut :** validation dynamique positive (detection du module Singularity)

---

## 1. Contexte

La campagne precedente avait valide le branchement Firecracker, mais echouait sur deux points :

1. allocation de la table de symboles (`ENOMEM`, order 11 refuse par `MAX_PAGE_ORDER=10`) ;
2. panic guest apres `insmod` (BUG `HARDENED_USERCOPY` dans des hooks Singularity).

Ce rapport documente les correctifs et la campagne de revalidation.

---

## 2. Correctif table de symboles

### Cause

Le noyau de ce projet fixe `MAX_PAGE_ORDER` a 10. Une allocation contigues de ~4,8 Mo demande l'ordre 11. Le buddy refuse avec un WARNING puis retourne NULL, d'ou `request_symbol_table failed with error -12`.

### Solution

Des tampons BSS physiquement contigus (image noyau) remplacent `__get_free_pages` :

| Tampon | Taille |
|--------|--------|
| `obs_sym_names_backing` | 4 MiB |
| `obs_sym_table_backing` | 8 MiB |

`virt_to_phys` reste valide, Firecracker peut ecrire les tables. Fichier touche :

`linux-6.18/drivers/virtio/virtio_observer/virtio_observer_transporter.c`

### Verification

```text
###########try alloc 2723098 and 4822880 (bss backing 4194304/8388608, max_order=10)
############ symbol table entry allocated
```

---

## 3. Correctif crash usercopy Singularity

### Cause

Des hooks `notrace` appelaient `strncpy_from_user` vers un buffer pile. Avec `CONFIG_HARDENED_USERCOPY=y`, le noyau declenche un BUG (offset invalide / objet pile).

### Solution

Dans `open.c` et `hiding_stat.c` :

- verification `access_ok` avant copie ;
- buffer alloue par `kmalloc(GFP_ATOMIC)` au lieu de la pile ;
- liberation systematique du buffer.

---

## 4. Campagne de revalidation

Commande :

```bash
./scripts/build_rootfs_nodocker.sh
TIMEOUT=90 ./scripts/run_singularity_campaign.sh \
  documents/rapports/campagne_2026-07-28_singularity_fix1
```

Journaux : `documents/rapports/campagne_2026-07-28_singularity_fix1/`

### Resultats cote cible

```text
insmod /singularity.ko
singularity: loading out-of-tree module taints kernel.
guest ready
```

Pas de panic usercopy pendant les ~90 secondes d'observation.

### Resultats cote observer

```text
############ Running use case Singularity
[Singularity] start monitoring (target_pid=0, mode=1, flags=0x0)
[Singularity] suspicious pid=11 comm=kworker/0:1 flags=0x4208060
[Singularity] total target processes observed: 50
[Singularity] module: singularity
[Singularity] DETECTED module name=singularity
[Singularity] suspicious processes: 1, module_hit=1
```

### Tableau de validation

| Critere | Avant | Apres |
|---------|-------|-------|
| Allocation table symboles | ECHEC (-12) | OK |
| `insmod singularity.ko` | OK puis panic | OK, guest stable |
| Declenchement IOCTL Singularity | OK | OK |
| Parcours processus cible | Impossible | 50 processus |
| Detection module `singularity` | Impossible | DETECTED |
| Panic guest pendant le run | Oui | Non |

---

## 5. Schema du flux valide

```text
Guest                         Observer
  |                              |
  | insmod singularity.ko        | BSS symbol tables OK
  | guest ready (stable)         | /app USE_CASE_ROOTKIT_SINGULARITY 0 1
  |                              |   -> for_each_process_in_target
  |                              |   -> scan modules
  |                              |   -> DETECTED module name=singularity
```

---

## 6. Limites restantes

1. **Faux positif heuristique** : le processus legitime `kworker/0:1` est marque suspect parce que Singularity utilise ce nom pour son reverse shell. L'heuristique sur le `comm` est trop large ; il faudra croiser avec d'autres signaux (arbre PID, creds, sockets).

2. **Libelle userspace** : l'injecteur affiche encore `USE_CASE_ALLOC_PAGES` alors que le noyau execute bien Singularity.

3. **Self-hide** : le module etait encore visible dans la liste au moment du scan (~2,4 s). Apres ~5 s Singularity se masque ; une campagne plus longue devra chercher d'autres oracles (code module orphelin, hooks ftrace).

4. **Scenario `kill -59`** : non encore joue dans cette campagne (pas d'interaction interactive dans le guest).

---

## 7. Prochaines etapes

| Priorite | Action |
|----------|--------|
| Moyenne | Affiner l'heuristique `kworker/0:1` (eviter le faux positif) |
| Moyenne | Scenario hide process (`kill -59`) + lookup PID en mode 2 |
| Basse | Corriger le libelle CLI de l'injecteur |
| Basse | Detection post self-hide (apres 5 s) |

---

## 8. Conclusion

Les deux blocages de la premiere campagne sont leves. La chaine Firecracker / guest infecte / observer VMI detecte maintenant le module Singularity charge dans la cible. C'est la premiere validation dynamique positive du use case dans GoodKit.
