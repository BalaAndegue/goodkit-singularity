# Campagnes protocole A–E (GOODKIT / Singularity)

Scripts pour l'évaluation expérimentale décrite dans `rapport_singularity.tex` (section Limites).

## Prérequis

```bash
# 1. Images rootfs (après toute modification de init.sh)
./scripts/build_rootfs_nodocker.sh

# 2. Firecracker GOODKIT
cd firecracker-main && cargo build --release && cd ..

# 3. KVM accessible
ls -l /dev/kvm
```

Les `init.sh` guest et observer acceptent désormais :

| Paramètre (cmdline) | Rôle |
|---|---|
| `CAMPAIGN_PROFILE=control` | Pas de `singularity.ko`, pas de kill-59 (**protocole A**) |
| `CAMPAIGN_PROFILE=singularity` | Campagne de référence (défaut) |
| `CAMPAIGN_PROFILE=load` | Singularity + spinners CPU (**protocole E**) |
| `OBSERVER_SLEEP=N` | Délai observeur avant IOCTL (**protocole C**) |

## Lancement

```bash
# Smoke test (2 runs / config réduite)
QUICK=1 ./scripts/campagne/run_protocol.sh B

# Protocole A — contrôle négatif (30 runs)
N=30 ./scripts/campagne/run_protocol.sh A

# Protocole B — répétitions Singularity
N=30 ./scripts/campagne/run_protocol.sh B

# Protocole C — balayage temporel 1..8 s, 20 reps/point
REPS=20 ./scripts/campagne/run_protocol.sh C

# Protocole D — performance
N=10 ./scripts/campagne/run_protocol.sh D

# Protocole E — robustesse (RAM, vCPU, charge)
./scripts/campagne/run_protocol.sh E

# Un seul run paramétré
./scripts/campagne/run_one.sh --out /tmp/run_test --profile control --sleep 4
```

## Sorties

Chaque protocole crée un dossier :

```
documents/rapports/campagne_protocol_{A|B|C|D|E}_YYYY-MM-DD_HHMMSS/
  manifest.json
  run_0001/
    cfg.run.yml
    console_target.out
    observer_console.txt
    firecracker.log
    wall_time_ms.txt
    run_meta.json
  results.csv      # agrégat
  summary.md       # taux STEP1/STEP2, etc.
```

## Métriques extraites (`run_meta.json`)

| Champ | Source |
|---|---|
| `step1` | `HIDDEN_MARKER_FOUND` / `STEP1 kernel-state` (observeur) |
| `step2` | `DETECTED module name=singularity` |
| `marker_proc_hidden` | `MARKER_PROC_AFTER=hidden` (cible) |
| `processes_enumerated` | `total target processes observed` |
| `wall_time_ms` | durée hôte du run |
| `timings` | lignes `OBSERVER_TIMING` / `GUEST_TIMING` |

## Limites connues

- **Instrumentation kernel** (durée IOCTL, STEP1/STEP2 séparés) : non implémentée ; protocole D mesure wall-clock hôte et marqueurs invité.
- **Protocole C** avec `REPS=20` et 8 délais = 160 runs (~4 h selon machine) ; ajuster `REPS` / `--timeout`.
- Le timeout par défaut est `70 + 15 × OBSERVER_SLEEP` secondes (minimum 100).
- Reconstruire les rootfs **obligatoire** après modification des `init.sh` (vérifié via le contenu de `/init.sh` dans les images).

## Rétrocompatibilité

La campagne historique reste disponible :

```bash
./scripts/run_singularity_campaign.sh
```

(équivalent à profil `singularity`, sleep 4 s, sans agrégation.)
