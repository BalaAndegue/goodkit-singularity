# Rapport d'avancement — Compatibilite du module Singularity avec le noyau GoodKit

**Projet :** GoodKit / Singularity integration  
**Date :** 23 aout 2026  
**Statut :** hypothese initiale corrigee ; link `modpost` et chargement runtime valides (rejeu terminal integre OK)

---

## 1. Contexte

L'objectif de cette campagne etait d'aboutir a une validation fonctionnelle du payload `Singularity` dans le framework GoodKit, en utilisant le noyau source custom de `linux-6.18` et la configuration de build associee. La cible est la validation d'un LKM (Linux Kernel Module) charge dans un guest Firecracker et observe depuis l'architecture GoodKit.

La campagne a ete construite en plusieurs etapes :

1. recompilation du noyau custom ;
2. generation des images racines pour la VM cible et la VM observeur ;
3. compilation des composants pilotes et de l'injecteur `ioctl` ;
4. compilation du module `singularity.ko` au travers du mecanisme out-of-tree Linux ;
5. validation du chargement effectif du module dans la cible VM.

---

## 2. Objectif de la validation

Verifier si le module `singularity` pouvait etre compile et charge sur le noyau `linux-6.18` du projet, puis injecte dans le guest comme payload de validation de la detection VMI.

Protocole initial :

```bash
cd /home/bala/goodkit-singularity/linux-6.18
cp -f fc_5.10.config .config
./scripts/kconfig/merge_config.sh -m .config patch.config
make olddefconfig
make -j"$(nproc)" vmlinux modules

cd /home/bala/goodkit-singularity/usecase/singularity
make -C ../../linux-6.18 M=$PWD modules
```

---

## 3. Diagnostic initial (conserve comme historique)

Les premiers blocages concernaient `Module.symvers` / `vmlinux.symvers` et une config noyau incoherente (`CONFIG_MODULES` / `CONFIG_MODVERSIONS`).

Une fois la config corrigee (`CONFIG_MODULES=y`, `CONFIG_MODVERSIONS=y`), le frontend C compilait, mais `modpost` echouait :

```text
ERROR: modpost: "vmalloc_to_page" [singularity.ko] undefined!
ERROR: modpost: "consume_skb" [singularity.ko] undefined!
ERROR: modpost: "memmove" [singularity.ko] undefined!
ERROR: modpost: "snprintf" [singularity.ko] undefined!
ERROR: modpost: "fget" [singularity.ko] undefined!
ERROR: modpost: "register_ftrace_function" [singularity.ko] undefined!
WARNING: modpost: suppressed 64 unresolved symbol warnings
```

`Module.symvers` ne contenait alors que **131 symboles** (~7 Ko). Une premiere lecture a conclu a une incompatibilite ABI entre Singularity et Linux 6.18.

Cette conclusion etait trop large.

---

## 4. Relecture du diagnostic

Une rupture ABI de version casserait surtout a la compilation (prototypes, champs de structures) ou au chargement (`insmod` / vermagic). Ici :

- les sources Singularity compilent contre les headers 6.18 (`main.o`, `singularity.o`) ;
- Singularity declare un support 6.8–6.17, mais les API utilisees sont encore presentes en 6.18 (`struct module`, flags ftrace, kprobes) ;
- `kallsyms_lookup_name` n'est plus exporte depuis le **5.7** ; Singularity le contourne deja via kprobe.

Les symboles signales `undefined` par `modpost` etaient pourtant dans `System.map` :

| Symbole | `System.map` | `Module.symvers` (avant correction) |
|---------|--------------|--------------------------------------|
| `snprintf`, `memmove`, `fget`, `register_ftrace_function`, `consume_skb`, … | present | absent |

Cause reelle, dans `linux-6.18/patch.config` :

```text
CONFIG_TRIM_UNUSED_KSYMS=y
CONFIG_UNUSED_KSYMS_WHITELIST=""
```

`TRIM_UNUSED_KSYMS` retire de la ksymtab les `EXPORT_SYMBOL` non utilises par les modules in-tree. Sur un noyau Firecracker minimal, presque aucun module in-tree n'utilise `snprintf` / `fget` / `consume_skb`. Le Kconfig le dit : pour des modules out-of-tree, il faut desactiver cette option.

Comptage sur `singularity.o` avant correction :

| Categorie | Nombre |
|-----------|--------|
| Symboles indefinis | 101 |
| Deja dans `Module.symvers` | 26 |
| Dans `System.map`, non exportes | **74** |
| Absents de `System.map` | 1 (`__this_module`, injecte par le build de module) |

Le Makefile GoodKit tentait deja de restaurer `vmlinux.symvers` vers `Module.symvers`, mais ce fichier etait absent. Copier une table plus complete n'aurait de toute facon pas suffi : le trim retire aussi les symboles du binaire noyau, donc `insmod` aurait echoue avec `Unknown symbol`.

---

## 5. Experience : desactiver le trim

Modification dans `linux-6.18/patch.config` :

```text
# CONFIG_TRIM_UNUSED_KSYMS is not set
# CONFIG_UNUSED_KSYMS_WHITELIST is not set
```

`CONFIG_MODVERSIONS=y` est conserve. Puis :

```bash
cd linux-6.18
cp -f fc_5.10.config .config
./scripts/kconfig/merge_config.sh -m .config patch.config
make olddefconfig
make -j"$(nproc)" vmlinux modules

cd ../usecase/singularity
make clean
make -C ../../linux-6.18 M=$PWD modules
```

### Resultats

| Element | Avant | Apres |
|---------|-------|-------|
| `CONFIG_TRIM_UNUSED_KSYMS` | `y` | `is not set` |
| `Module.symvers` | 131 symboles, 7 Ko | **8928 symboles, 491 Ko** |
| `modpost` Singularity | echec, symboles undefined | **succes** |
| `singularity.ko` | absent | **279 Ko** |
| `vermagic` | — | `6.18.0 SMP preempt mod_unload modversions` |

Les symboles qui faisaient echouer `modpost` sont maintenant exportes (`snprintf`, `memmove`, `fget`, `register_ftrace_function`, `consume_skb`, `vmalloc_to_page`, `call_usermodehelper_setup`, etc.).

Des warnings de compilation preexistants restent (`copy_to_user` non teste, prototypes manquants). Ils ne constituent pas une rupture ABI 6.18.

---

## 6. Conclusion corrigee

1. Le noyau GoodKit compile et expose bien `CONFIG_MODULES` / `CONFIG_MODVERSIONS`.
2. Le premier echec `modpost` etait reel, mais mal attribue.
3. **Ce n'est pas une incompatibilite de version Linux 6.18.** C'est `CONFIG_TRIM_UNUSED_KSYMS=y` sur un noyau minimal, qui vide la ksymtab.
4. Une fois le trim desactive, `singularity.ko` se lie contre `linux-6.18`.

---

## 7. Validation runtime (23 aout 2026)

`guest-bloated.ext4` a ete reconstruit avec le nouveau `singularity.ko`, puis la campagne Membrane a ete lancee :

```bash
TIMEOUT=90 ./scripts/run_singularity_campaign.sh \
  documents/rapports/campagne_2026-08-23_singularity
```

Journaux : `documents/rapports/campagne_2026-08-23_singularity/`.

### Guest (`console_target.out`)

```text
insmod /singularity.ko
singularity: loading out-of-tree module taints kernel.
singularity: module verification failed: signature and/or required key missing - tainting kernel
CAMPAIGN_KILL59=start
MARKER_PID=399
MARKER_COMM_BEFORE=sg_marker
TRIGGER kill -59 399
MARKER_PROC_AFTER=hidden
MARKER_PS=absent_from_proc
CAMPAIGN_KILL59=done
guest ready
```

Aucun `Unknown symbol`. Le taint / l'absence de signature sont attendus pour un LKM out-of-tree non signe. `kill -59` cache le marqueur dans `/proc`.

### Observer (`observer_console.txt`)

```text
Lunch usecase: USE_CASE_ROOTKIT_SINGULARITY 0 1
[Singularity] HIDDEN_MARKER_FOUND pid=399 comm=sg_marker ... (visible to VMI after kill -59)
[Singularity] DETECTED module name=singularity
[Singularity] suspicious processes: 1, module_hit=1, marker_found=1
[Singularity] cross-view: marker pid 399 (sg_marker) still in task_struct list
```

La detection VMI fonctionne : le PID cache reste visible dans la task list cible. L'observer se termine ensuite par `Kernel panic: Attempted to kill init` quand `/app` rend la main — comportement deja vu sur cette image, sans impact sur le chargement du LKM.

### Rejeu terminal integre (soir, config normale)

Les relances depuis le terminal integre de l'IDE tombaient a 448 octets (`Parsed VM resources` seulement). Cause : `timeout` placait Firecracker dans un nouveau groupe de processus ; le binaire lisait encore le TTY et recevait SIGTTIN. Les runs hors TTY aboutissaient.

Correctif dans `scripts/run_singularity_campaign.sh` : `timeout --foreground` et stdin sur `/dev/null`.

Rejeu dans le terminal integre, config 1024+2048 MiB :

```text
/tmp/campagne_soir5  (copie : documents/rapports/campagne_2026-08-23_soir5/)
console_target.out : 18246 octets
Target VM built in 74329 us
insmod /singularity.ko
MARKER_PID=399 MARKER_PROC_AFTER=hidden
guest ready
HIDDEN_MARKER_FOUND pid=399 comm=sg_marker
DETECTED module name=singularity
cross-view: marker pid 399 still in task_struct list
```

Aucun `Unknown symbol`. Le taint / l'absence de signature restent attendus.

---

## 8. Prochaines etapes

| Priorite | Action |
|----------|--------|
| Moyenne | Stabiliser la sortie observer (init qui ne meurt pas apres `/app`) |
| Basse | Documenter le delta de config `TRIM_UNUSED_KSYMS` dans le README noyau si besoin |

---

## 9. Synthese

Le module Singularity n'etait pas incompatible avec Linux 6.18 en tant que version. Il etait incompatible avec **ce build GoodKit** tant que `TRIM_UNUSED_KSYMS` elaguait les exports. L'experience (trim off, 131 → 8928 symboles, `singularity.ko` produit, `insmod` OK, detection VMI OK) confirme cette lecture.

**Fin du rapport**
