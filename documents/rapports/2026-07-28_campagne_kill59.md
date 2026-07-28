# Rapport d'avancement — Campagne kill -59 et détection cross-view

**Projet :** GoodKit / vmobserver-membrane  
**Date :** 28 juillet 2026  
**Statut :** validation positive (module + marqueur caché visible VMI)

---

## 1. Objectif

Après la détection du module `singularity` (campagne fix1), valider le scénario signature de Singularity :

1. lancer un processus marqueur `sg_marker` dans le guest ;
2. le cacher via `kill -59 <pid>` (filtrage `/proc`, pas unlink de la task list) ;
3. le retrouver depuis l'observer par marche `for_each_process_in_target` ;
4. supprimer le faux positif `kworker/0:1` (vrai kthread).

---

## 2. Modifications

### Heuristique kworker (`use_case_singularity.c`)

Un processus n'est suspect comme faux `kworker/0:1` que s'il :

- porte ce `comm` ;
- **n'a pas** `PF_KTHREAD` ;
- a un `mm != NULL` (processus userspace).

Détection explicite du marqueur : `HIDDEN_MARKER_FOUND` + compteur `marker_found`.

### Guest (`images_builder/guest-bloated/init.sh`)

Campagne automatisée après `insmod` :

- `HAVE_SG` mémorisé **avant** `insmod` (Singularity masque ensuite les chemins contenant `singularity`) ;
- sous-shell qui écrit `sg_marker` dans `/proc/self/comm` puis boucle sur `sleep` **sans** `exec` (un `exec` réécrit `comm` avec le basename du binaire) ;
- `kill -59` puis vérification d'absence dans `/proc`.

### Observer

`sleep 4` avant `/app` pour laisser le guest finir insmod + hide.

### Build rootfs

`build_rootfs_nodocker.sh` copie désormais l'`init.sh` de campagne tel quel (plus de `sed` qui cassait la boucle).

---

## 3. Pièges rencontrés

| Tentative | Symptôme | Cause |
|-----------|----------|-------|
| `cp busybox /tmp/sg_marker` + exec | `comm=missing` | applet busybox inconnu → process mort |
| `printf > /proc/self/comm` puis `exec sleep` | `comm=busybox` | `exec` réécrit `comm` |
| `printf > /proc/$pid/comm` depuis le parent | `MARKER_RENAME=failed` | write cross-process → `EACCES` sans la bonne capa |
| rename dans le shell + boucle sleep | OK | le shell garde `comm=sg_marker` |

---

## 4. Campagne de validation

```bash
./scripts/build_rootfs_nodocker.sh
TIMEOUT=90 ./scripts/run_singularity_campaign.sh \
  documents/rapports/campagne_2026-07-28_kill59e
```

Artefacts : `documents/rapports/campagne_2026-07-28_kill59e/`

### Côté cible

```text
CAMPAIGN_KILL59=start
MARKER_PID=398
MARKER_COMM_BEFORE=sg_marker
TRIGGER kill -59 398
MARKER_PROC_AFTER=hidden
MARKER_PS=absent_from_proc
CAMPAIGN_KILL59=done
guest ready
```

### Côté observer

```text
[Singularity] HIDDEN_MARKER_FOUND pid=398 comm=sg_marker ...
[Singularity] DETECTED module name=singularity
[Singularity] suspicious processes: 1, module_hit=1, marker_found=1
[Singularity] cross-view: marker pid 398 (sg_marker) still in task_struct list
```

Pas de faux positif `kworker`.

---

## 5. Schéma cross-view

```text
Guest (in-VM)                    Observer (VMI)
─────────────────                ─────────────────────────────
sg_marker pid=398                for_each_process_in_target
       │                                    │
 kill -59 398                               ▼
       │                         task_struct.comm == "sg_marker"
       ▼                                    │
 /proc : PID filtré              HIDDEN_MARKER_FOUND
 ps    : absent                  + module list : singularity
```

L'écart in-guest vs VMI est exactement ce que GoodKit doit exposer pour ce use case.

---

## 6. Bilan

| Critère | Résultat |
|---------|----------|
| Module détecté | oui |
| Marqueur `sg_marker` visible VMI | oui (pid 398) |
| Marqueur absent de `/proc` guest | oui |
| Faux positif kworker | non |
| Guest stable après insmod | oui |

---

## 7. Suite possible

- mode 2 avec PID explicite ;
- détection après self-hide du module (~5 s) ;
- corriger le libellé userspace erroné `USE_CASE_ALLOC_PAGES` ;
- remote Git pour push.
