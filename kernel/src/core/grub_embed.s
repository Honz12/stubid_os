.section .rodata
.align 512
.global grub_boot_img
.global grub_boot_img_end
.global grub_boot_img_size
grub_boot_img:
.incbin "build/grub_boot.img"
grub_boot_img_end:
grub_boot_img_size:
	.quad grub_boot_img_end - grub_boot_img

.align 512
.global grub_core_img
.global grub_core_img_end
.global grub_core_img_size
grub_core_img:
.incbin "build/grub_core.img"
grub_core_img_end:
grub_core_img_size:
	.quad grub_core_img_end - grub_core_img
