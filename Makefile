CC           := x86_64-elf-gcc
LD           := x86_64-elf-ld

VNC_DISPLAY  := :0
VNC_PORT     := 5900
NOVNC_PORT   := 6080
NOVNC_WEB    := /usr/share/novnc

SRC_DIR      := kernel/src
INC_DIR      := kernel/src/includes
BUILD_DIR    := build
ISO_DIR      := isofiles
RUN_FILES_DIR := run_files

GRUB_CFG     := grub.cfg
GRUB_PC      := /usr/lib/grub/i386-pc

KERNEL_BIN   := $(BUILD_DIR)/kernel.bin
INSTALLER_BIN:= $(BUILD_DIR)/installer.bin
ISO          := $(BUILD_DIR)/stubid_os.iso
LINKER       := kernel/linker.ld

CFLAGS       := -ffreestanding -O2 -Wall -Wextra -mcmodel=kernel -mno-red-zone -mno-mmx -mno-sse -mno-sse2 -I$(INC_DIR) -MMD -MP
LDFLAGS      := -nostdlib -n -T $(LINKER)
LIBGCC_DIR := $(dir $(shell x86_64-elf-gcc -ffreestanding -O2 -mcmodel=kernel -mno-red-zone -print-libgcc-file-name))
LDLIBS       := -L$(LIBGCC_DIR) -lgcc

C_SRCS       := $(shell find $(SRC_DIR) -type f -name '*.c')
C_OBJS       := $(patsubst $(SRC_DIR)/%.c,$(BUILD_DIR)/%.o,$(C_SRCS))

S_SRCS       := $(shell find $(SRC_DIR) -type f \( -name '*.s' -o -name '*.S' \))
S_OBJS       := $(patsubst $(SRC_DIR)/%.s,$(BUILD_DIR)/%.o,$(patsubst $(SRC_DIR)/%.S,$(BUILD_DIR)/%.o,$(S_SRCS)))

OBJS         := $(C_OBJS) $(S_OBJS)
DEPS         := $(OBJS:.o=.d)

KERNEL_OBJ   := $(BUILD_DIR)/core/kernel.o
INSTALLER_OBJ:= $(BUILD_DIR)/core/installer.o
COMMON_OBJS  := $(filter-out $(KERNEL_OBJ) $(INSTALLER_OBJ),$(OBJS))

.PHONY: all iso run clean

all: $(KERNEL_BIN) $(INSTALLER_BIN)

$(KERNEL_BIN): $(COMMON_OBJS) $(KERNEL_OBJ) $(LINKER)
	@mkdir -p $(dir $@)
	$(LD) $(LDFLAGS) $(COMMON_OBJS) $(KERNEL_OBJ) -o $@ $(LDLIBS)

$(INSTALLER_BIN): $(COMMON_OBJS) $(INSTALLER_OBJ) $(LINKER)
	@mkdir -p $(dir $@)
	$(LD) $(LDFLAGS) $(COMMON_OBJS) $(INSTALLER_OBJ) -o $@ $(LDLIBS)

$(BUILD_DIR)/%.o: $(SRC_DIR)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/grub_boot.img: $(GRUB_PC)/boot.img
	@mkdir -p $(dir $@)
	cp $< $@

$(BUILD_DIR)/grub_core.img: | $(BUILD_DIR)
	grub-mkimage -O i386-pc -p '(hd0,msdos1)/boot/grub' -o $@ biosdisk part_msdos ext2 multiboot2 normal configfile search linux echo test

$(BUILD_DIR)/core/grub_embed.o: $(SRC_DIR)/core/grub_embed.s $(BUILD_DIR)/grub_boot.img $(BUILD_DIR)/grub_core.img
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/%.o: $(SRC_DIR)/%.s
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/%.o: $(SRC_DIR)/%.S
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

iso: $(KERNEL_BIN) $(INSTALLER_BIN) $(GRUB_CFG)
	@mkdir -p $(ISO_DIR)/boot/grub
	cp $(GRUB_CFG) $(ISO_DIR)/boot/grub/grub.cfg
	cp $(INSTALLER_BIN) $(ISO_DIR)/boot/installer.bin
	cp $(KERNEL_BIN) $(ISO_DIR)/kernel.bin
	grub-mkrescue -o $(ISO) $(ISO_DIR)

$(RUN_FILES_DIR):
	mkdir $(RUN_FILES_DIR)

$(RUN_FILES_DIR)/disk.qcow2: $(RUN_FILES_DIR)
	qemu-img create -f qcow2 $(RUN_FILES_DIR)/disk.qcow2 32M
	@qemu-img info $(RUN_FILES_DIR)/disk.qcow2

run: iso $(RUN_FILES_DIR)/disk.qcow2
	@set -e; \
	qemu-system-x86_64 \
		-cdrom $(ISO) \
		-vnc 127.0.0.1$(VNC_DISPLAY) \
		-drive file=$(RUN_FILES_DIR)/disk.qcow2,format=qcow2,if=ide \
		-serial stdio & \
	QEMU_PID=$$!; \
	trap 'kill $$QEMU_PID $$WS_PID 2>/dev/null || true' EXIT INT TERM; \
	websockify --web=$(NOVNC_WEB) 0.0.0.0:$(NOVNC_PORT) 127.0.0.1:$(VNC_PORT) & \
	WS_PID=$$!; \
	echo "noVNC running at: http://127.0.0.1:$(NOVNC_PORT)/vnc.html"; \
	wait $$QEMU_PID

run-disk: $(RUN_FILES_DIR)/disk.qcow2
	@set -e; \
	qemu-system-x86_64 \
		-vnc 127.0.0.1$(VNC_DISPLAY) \
		-drive file=$(RUN_FILES_DIR)/disk.qcow2,format=qcow2,if=ide \
		-serial stdio & \
	QEMU_PID=$$!; \
	trap 'kill $$QEMU_PID $$WS_PID 2>/dev/null || true' EXIT INT TERM; \
	websockify --web=$(NOVNC_WEB) 0.0.0.0:$(NOVNC_PORT) 127.0.0.1:$(VNC_PORT) & \
	WS_PID=$$!; \
	echo "noVNC running at: http://127.0.0.1:$(NOVNC_PORT)/vnc.html"; \
	wait $$QEMU_PID

clean:
	rm -rf $(BUILD_DIR) $(ISO_DIR) $(RUN_FILES_DIR)

-include $(DEPS)
