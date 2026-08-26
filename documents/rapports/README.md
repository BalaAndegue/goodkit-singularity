# Rapports d'avancement

Chaque etape importante du projet GoodKit / Singularity est documentee ici.

| Date | Fichier | Sujet |
|------|---------|-------|
| 2026-07-28 | [2026-07-28_integration_singularity.md](2026-07-28_integration_singularity.md) | Integration payload Singularity + detection VMI |
| 2026-07-28 | [2026-07-28_campagne_dynamique_singularity.md](2026-07-28_campagne_dynamique_singularity.md) | Campagne Firecracker bout-en-bout (resultats et blocages) |
| 2026-07-28 | [2026-07-28_validation_singularity_fix1.md](2026-07-28_validation_singularity_fix1.md) | Correctifs ENOMEM/usercopy + detection module OK |
| 2026-07-28 | [2026-07-28_campagne_kill59.md](2026-07-28_campagne_kill59.md) | Campagne kill -59 : marqueur cache visible VMI |
| 2026-08-23 | [2026-08-23_rapport_stage_integration_singularity.md](2026-08-23_rapport_stage_integration_singularity.md) | Brouillon Markdown du rapport |
| 2026-08-24 | [../../rapport_singularity.tex](../../rapport_singularity.tex) / [../../rapport_singularity.pdf](../../rapport_singularity.pdf) | Rapport LaTeX (campagne live, évaluation A–E) |
| 2026-08-23 | [2026-08-23_compatibilite_singularity_kernel.md](2026-08-23_compatibilite_singularity_kernel.md) | Note technique : TRIM_UNUSED_KSYMS et validation runtime |

Journaux bruts :

- `campagne_2026-07-28_singularity_fix1/` — detection module
- `campagne_2026-07-28_kill59e/` — marqueur + cross-view
- `campagne_2026-08-22_singularity/` — tentative Firecracker bloquee (rootfs `guest-bloated.ext4` absent)
- `campagne_2026-08-23_singularity/` — premiere validation du matin (`insmod` + VMI)
- `campagne_2026-08-24_live/` — campagne de référence du rapport (pid 399, STEP1 et STEP2)
- `campagne_protocol_{A-E}_2026-08-25_eval/` — protocoles expérimentaux (contrôle négatif, répétitions, balayage temporel, latence, robustesse)

Convention : un fichier `YYYY-MM-DD_sujet_court.md` par realisation.
