# Singularity dans GoodKit

Payload LKM [MatheuZSecurity/Singularity](https://github.com/MatheuZSecurity/Singularity)
vendored ici pour infecter le guest Firecracker (`guest-bloated`).

## Rôle dans GoodKit

| Côté | Artefact | Rôle |
|------|----------|------|
| **Cible (guest)** | `singularity.ko` | Rootkit : hide process/fichiers/réseau, `kill -59`, C2 ICMP |
| **Observer** | `USE_CASE_ROOTKIT_SINGULARITY` | VMI : enum tâches cible, heuristiques, scan modules |

Singularity filtre `/proc` (getdents) sans unlink de la task list :
l’observer voit encore les PIDs cachés via `for_each_process_in_target`.

## Build

```bash
# Depuis vmobserver-membrane/
make rootkit          # compile singularity.ko (+ autres RK) → guest-bloated/
make kernel ioctl     # si use_case_singularity.c a changé
# Activer guest-bloated dans ROOTFS du Makefile racine, puis :
make images
```

Si `modpost` échoue avec des symboles « undefined », restaurer :

```bash
cp linux-6.18/vmlinux.symvers linux-6.18/Module.symvers
```

(`make rootkit` le fait automatiquement.)

## Exécution

```bash
cd firecracker-main
./target/release/firecracker --no-api --config-file ../cfg_singularity.yml --no-seccomp
```

Args observer (`/app USE_CASE_ROOTKIT_SINGULARITY [pid] [mode] [flags]`) :

| mode | Comportement |
|------|----------------|
| 0 | Échantillon de processus cible |
| 1 | Heuristiques (comm suspects, PF_INVISIBLE, scan modules) |
| 2 | Lookup `pid` + scan modules |

Dans le guest, après `insmod` : `kill -59 $$` pour hide + root.
Le module se masque ~5 s après le chargement (reboot pour décharger).

## Config lab

- `include/core.h` : `YOUR_SRV_IP` (reverse shell ICMP)
- Port caché / reverse shell : **8081**
- Patterns fichiers : `singularity`, `obliviate`, `matheuz`, `zer0t`, …
