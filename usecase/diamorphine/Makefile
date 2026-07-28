obj-m += diamorphine.o

KDIR ?= ../../linux-6.18/
all:
	make -C $(KDIR) M=$(PWD) modules

clean:
	make -C $(KDIR) M=$(PWD) clean
