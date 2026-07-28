#ifndef _LINUX_VIRTIO_OBSERVER_UC_ROOTKIT_SINGULARITY_H // by bala : garde-fou contre les inclusions multiples
#define _LINUX_VIRTIO_OBSERVER_UC_ROOTKIT_SINGULARITY_H // by bala : définition du garde-fou

#include <linux/virtio_observer_tools.h> // by bala : inclusion des outils observer
#include <linux/virtio_observer_core.h> // by bala : inclusion du coeur observer
#include <linux/virtio_observer_structs.h> // by bala : inclusion des structures observer
#include <linux/virtio_observer_transporter.h> /* apporte la définition de struct observer_use_case_args */

/* Prototype mis à jour pour accepter la structure d'arguments UAPI */
int run_use_case_monitoring_singularity(struct virtio_obs_transporter *vo, struct observer_use_case_args *args);

#endif /* _LINUX_VIRTIO_OBSERVER_UC_ROOTKIT_SINGULARITY_H */ // by bala : fin du garde-fou
