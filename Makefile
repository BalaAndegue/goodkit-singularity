.ONESHELL:
SHELL := /bin/sh

# ---------- Config ----------
ROOTFS := guest observer injector-redis guest-fork-rate
#ROOTFS := guest observer guest-bloated injector-redis phoronix guest-fork-rate
# RK := spy diamorphine sutekh adore-ng cred-load singularity
RK := cred-load singularity
# Disabled: spy diamorphine sutekh adore-ng
# singularity = payload LKM MatheuZSecurity (USE_CASE_ROOTKIT_SINGULARITY)

FC_DIR      := firecracker-main
KERNEL_DIR  := linux-6.18
IMG_DIR     := images_builder/rootfs
IOCTL_DIR   := ioctl_injector
CONTAINER_ENGINE := $(shell command -v docker 2> /dev/null || echo podman)

# Binaires/artefacts
FIRECRACKER := $(FC_DIR)/target/release/firecracker
VMLINUX     := $(KERNEL_DIR)/vmlinux
IMAGES      := $(addprefix $(IMG_DIR)/,$(addsuffix .ext4,$(ROOTFS)))
IOCTL       := $(IOCTL_DIR)/bin/app
RK_MOD  	:= $(foreach r,$(RK),usecase/$(r)/$(r).ko)
GST_BLOAT  	:= $(foreach r,$(RK),images_builder/guest-bloated/$(r).ko)
CONFIG     := $(KERNEL_DIR)/.config


.PHONY: all run firecracker kernel images ioctl clean help rootkit

all: run

help:
	@echo "Cibles utiles :"
	@echo "  make run        : construit tout et lance (placeholder)"
	@echo "  make firecracker: construit le binaire Firecracker"
	@echo "  make kernel     : construit vmlinux"
	@echo "  make images     : génère les rootfs ($(ROOTFS))"
	@echo "  make ioctl      : construit l'injecteur"
	@echo "  make rootkit    : construit les rootkits"
	@echo "  make clean      : nettoyage des artefacts locaux"

run: $(FIRECRACKER) $(VMLINUX) $(IMAGES) $(IOCTL)

# force reevaluation
check:

# ---------- Firecracker ----------
$(FIRECRACKER): check
	cargo build --release --manifest-path $(FC_DIR)/Cargo.toml
firecracker: $(FIRECRACKER)

$(VMLINUX): check $(CONFIG)
	@echo "==> Build kernel vmlinux…"
	$(MAKE) -C $(KERNEL_DIR) -j$$(nproc) KCFLAGS="-Wno-missing-declarations -Wno-missing-prototypes -Wno-unused-variable -Wno-int-conversion -Wno-incompatible-pointer-types -Wno-return-type" vmlinux 
	
kernel: $(VMLINUX)

$(CONFIG):
	cp $(KERNEL_DIR)/fc_5.10.config $(CONFIG)
	$(MAKE) -C $(KERNEL_DIR) olddefconfig 
	./$(KERNEL_DIR)/scripts/kconfig/merge_config.sh -m $(CONFIG) ./$(KERNEL_DIR)/patch.config
	mv .config $(CONFIG)
	$(MAKE) -C $(KERNEL_DIR) olddefconfig 


## add special dep for some image building
images_builder/rootfs/guest-bloated.ext4: $(GST_BLOAT)
$(GST_BLOAT): $(RK_MOD)
	@cp $(RK_MOD) images_builder/guest-bloated/

images_builder/rootfs/observer.ext4: images_builder/observer/app

images_builder/observer/app: $(IOCTL)
	cp "$<" images_builder/observer

$(IMG_DIR)/%.ext4: images_builder/%/Dockerfile $(IMG_DIR)
	# Build the image
	$(CONTAINER_ENGINE) build -t $* images_builder/$*
	
	# Create container and capture ID
	$(eval CONTAINER_ID := $(shell $(CONTAINER_ENGINE) create $*))
	
	# Export and Cleanup
	$(CONTAINER_ENGINE) export --output="/tmp/$*.tar" $(CONTAINER_ID)
	$(CONTAINER_ENGINE) rm $(CONTAINER_ID)
	
	# Sizing logic
	if [ "$*" = "phoronix" ]; then \
		size=9024000; \
	else \
		size=90240; \
	fi; \
	
	# Filesystem creation
	mkdir /tmp/$* -p ;\
	sudo tar -pxf /tmp/$*.tar -C /tmp/$*;\
	sudo mkfs.ext4 -b 4096 -d /tmp/$* -F $@ $$size; \
	sudo rm -rf /tmp/$* ;\
	sudo chown $$USER $@

$(IMG_DIR):
	mkdir -p $(IMG_DIR)
images: $(IMAGES)

$(IOCTL): check
	$(MAKE) -C $(IOCTL_DIR)
ioctl: $(IOCTL)


# Module.symvers peut être écrasé (incomplet) par un build externe ;
# on le restaure depuis vmlinux.symvers avant de compiler les LKM.
$(RK_MOD): check
	@if [ -f $(KERNEL_DIR)/vmlinux.symvers ]; then \
		cp -f $(KERNEL_DIR)/vmlinux.symvers $(KERNEL_DIR)/Module.symvers; \
	fi
	cd $(@D) && $(MAKE)

rootkit: $(RK_MOD)
	@cp -f $(RK_MOD) images_builder/guest-bloated/ 2>/dev/null || true

clean:
	@echo "==> Nettoyage…"
	-$(MAKE) -C $(KERNEL_DIR) clean
	-$(MAKE) -C $(IOCTL_DIR) clean
	-$(MAKE) -C usecase/$(RK) clean
	@rm -rf "$(FC_DIR)/target"
	@rm -rf "$(IMG_DIR)/guest" "$(IMG_DIR)/observer"
	@rm -f images_builder/observer/app
	@rm -f images_builder/guest-bloated/$(addsuffix .ko,$(RK))
