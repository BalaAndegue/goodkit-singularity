# goodkit-singularity

Intégration du rootkit LKM [Singularity](https://github.com/MatheuZSecurity/Singularity) comme cas d'usage d'introspection live (LVMI) dans le cadre **GOODKIT** (Firecracker / KVM, linux-6.18).

| | |
|---|---|
| Laboratoire | [BetaLab](https://betalab.fr/) |
| Auteur | Bala Andegue |
| Encadrement académique | Pr. Alain Tchana |
| Encadrement laboratoire | Dr Bessala Bessala Parfait Célestin |
| Rapport | [`rapport_singularity.pdf`](rapport_singularity.pdf) |
| Release | [`v1.1.0`](https://github.com/BalaAndegue/goodkit-singularity/releases/tag/v1.1.0) |

**Mots-clés :** VMI · LVMI · KVM · Firecracker · Linux · LKM · rootkit · introspection · microVM · cross-view · `/proc` · `task_struct`

---

## Objectif

Ce dépôt instancie GOODKIT avec Singularity comme charge adversariale : le rootkit masque un processus aux interfaces in-guest (`/proc`, `ps`) tout en laissant intactes certaines structures noyau. Un observeur colocalisé dans le même processus Firecracker lit la RAM cible mappée et compare :

1. **STEP1** — anomalie cross-view (`/proc` *versus* `task_struct`) ;
2. **STEP2** — corrélation avec le module `singularity` tant qu'il reste listé (~5 s avant `list_del`).

Le travail vise la **faisabilité** et la **mesure reproductible**, pas une détection générique ni une attribution causale. Voir le rapport pour le périmètre épistémologique complet.

---

## Résultats (campagnes `2026-08-25_eval`)

| Protocole | Objectif | N | Résultat principal |
|-----------|----------|---|-------------------|
| **A** | Contrôle négatif (Linux sain) | 30 | STEP1 = STEP2 = 0 % |
| **B** | Répétitions Singularity à *t* = 4 s | 30 | STEP1 = STEP2 = 100 % |
| **C** | Balayage temporel *t* ∈ {1…8} s | 160 | STEP2 = 100 % si *t* ≤ 4 s, 0 % si *t* ≥ 5 s |
| **D** | Latence wall-clock hôte | 10 | médiane ~160 s / run |
| **E** | Robustesse RAM / vCPU / charge | 4 | STEP1 / STEP2 OK sur les 4 configs |

Traces agrégées : `documents/rapports/campagne_protocol_{A-E}_2026-08-25_eval/`  
Macros LaTeX : `documents/rapports/campagne_stats_2026-08-25_eval.tex`

---

## Démarrage rapide

### Prérequis

- Linux avec accès **KVM** (`/dev/kvm`)
- Rust, Docker (images rootfs), toolchain noyau (voir [Compilation](#compilation))
- Firecracker GOODKIT compilé : `firecracker-main/target/release/firecracker`

### Campagne de référence (un run)

```bash
./scripts/build_rootfs_nodocker.sh   # si init.sh ou payload modifiés
cd firecracker-main && cargo build --release && cd ..

TIMEOUT=90 ./scripts/run_singularity_campaign.sh /tmp/campagne_live
```

Configuration : [`cfg_singularity.yml`](cfg_singularity.yml) (cible 1024 MiB, observeur 2048 MiB, IOCTL 21).  
Le script utilise le socket API Firecracker (`--api-sock`) — **ne pas** passer `--no-api` sur ce fork.

### Évaluation étendue (protocoles A–E)

```bash
./scripts/campagne/run_protocol.sh all
python3 scripts/campagne/gen_report_figures.py --tag 2026-08-25_eval
```

Documentation détaillée : [`scripts/campagne/README.md`](scripts/campagne/README.md)

---

## Architecture Singularity dans GOODKIT

```
Hôte Linux + KVM
└── Firecracker (un processus VMM)
    ├── MicroVM cible (1 GiB) — singularity.ko, init.sh, kill -59
    │   └── /proc filtré · task_struct intact
    └── MicroVM observeur (2 GiB) — walker STEP1 / STEP2, /app, IOCTL 21
        └── mmap RAM cible (membrane 1 GiB)
```

Fichiers clés :

| Composant | Emplacement |
|-----------|-------------|
| Payload Singularity | `usecase/singularity/` |
| Walker observeur | `linux-6.18/drivers/virtio/virtio_observer/use_case_singularity.c` |
| Cas d'usage (id 16, IOCTL 21) | `virtio_observer_transporter.c` |
| Init cible / observeur | `images_builder/guest-bloated/init.sh`, `images_builder/observer/init.sh` |
| Config banc | `cfg_singularity.yml`, `cfg_singularity_lowmem.yml` (protocole E) |
| Lancement campagne | `scripts/run_singularity_campaign.sh` |

---

## Structure du dépôt

| Répertoire | Rôle |
|------------|------|
| `firecracker-main/` | Fork Firecracker GOODKIT (colocation cible + observeur) |
| `linux-6.18/` | Noyau invité + module observeur |
| `images_builder/` | Construction des rootfs (`guest-bloated.ext4`, `observer.ext4`) |
| `ioctl_injector/` | Binaire `/app` dans la microVM observeur |
| `usecase/` | Payloads et cas d'usage (dont Singularity) |
| `scripts/campagne/` | Protocoles expérimentaux A–E, agrégation, figures |
| `documents/rapports/` | Rapports d'avancement, campagnes, figures |

Index des rapports : [`documents/rapports/README.md`](documents/rapports/README.md)

---

## Compilation

### Makefile (recommandé)

```bash
make                  # Firecracker + noyau + ioctl + images (selon cibles disponibles)
make firecracker
make kernel
make ioctl
make images
```

### Noyau (Ubuntu / Debian)

```bash
sudo apt-get install -y build-essential libncurses-dev bison flex \
  libssl-dev libelf-dev bc dwarves
cd linux-6.18 && make -j"$(nproc)" vmlinux
```

Le fichier `.config` est fourni dans `linux-6.18/`.

### Firecracker

```bash
curl --proto '=https' --tlsv1.2 -sSf https://sh.rustup.rs | sh
source "$HOME/.cargo/env"
cd firecracker-main && cargo build --release
```

### Nix (optionnel)

```bash
nix build
nix run .#build-rootfs -- observer guest
```

---

## Rapport et documentation

- **Rapport principal (LaTeX / PDF) :** [`rapport_singularity.tex`](rapport_singularity.tex) · [`rapport_singularity.pdf`](rapport_singularity.pdf)
- **Brouillon Markdown :** [`documents/rapports/2026-08-23_rapport_stage_integration_singularity.md`](documents/rapports/2026-08-23_rapport_stage_integration_singularity.md)
- **Note compatibilité noyau :** [`documents/rapports/2026-08-23_compatibilite_singularity_kernel.md`](documents/rapports/2026-08-23_compatibilite_singularity_kernel.md)

---

## Références

| Ressource | Lien |
|-----------|------|
| GOODKIT (cadre LVMI) | Teguia et al., *Inside Out: A Paradigm Shift In Live VM Introspection* |
| Singularity (payload) | [MatheuZSecurity/Singularity](https://github.com/MatheuZSecurity/Singularity) |
| Firecracker | [firecracker-microvm/firecracker](https://github.com/firecracker-microvm/firecracker) |
| LibVMI | [libvmi.com](https://libvmi.com/) |

---

## Licence

Ce dépôt est sous [Apache-2.0](LICENSE). Singularity et les composants tiers conservent leurs licences respectives (voir `usecase/singularity/LICENSE`, `firecracker-main/LICENSE`).

---

## Avertissement

Projet à visée **recherche et enseignement**. N'exécuter Singularity que sur des systèmes dont vous êtes propriétaire ou pour lesquels vous disposez d'une autorisation écrite explicite.
