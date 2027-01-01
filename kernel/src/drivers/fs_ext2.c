#include "fs_ext2.h"
#include "file.h"
#include <heap.h>
#include <memory.h>
#include <serial.h>
#include <stdio.h>

static int sputc(char c){ serial_putc(c); return 0; }

static int ext2_read_block(ext2_fs_t *fs, uint32_t block, void *buf) {
	if (!fs || !fs->mounted || block == 0) return -1;
	uint32_t sectors_per_block = fs->block_size / fs->dev->sector_size;
	if (sectors_per_block == 0) sectors_per_block = 1;
	uint64_t lba = (uint64_t)block * fs->block_size / fs->dev->sector_size;
	return fs->dev->read_sectors(fs->dev, lba, sectors_per_block, buf);
}

static int ext2_write_block(ext2_fs_t *fs, uint32_t block, const void *buf) {
	if (!fs || !fs->mounted || block == 0) return -1;
	uint32_t sectors_per_block = fs->block_size / fs->dev->sector_size;
	if (sectors_per_block == 0) sectors_per_block = 1;
	uint64_t lba = (uint64_t)block * fs->block_size / fs->dev->sector_size;
	return fs->dev->write_sectors(fs->dev, lba, sectors_per_block, buf);
}

static int ext2_read_bgdt(ext2_fs_t *fs, uint32_t group, ext2_bgdt_t *out) {
	uint32_t bgdt_offset = fs->bgdt_block * fs->block_size + group * sizeof(ext2_bgdt_t);
	uint32_t block = bgdt_offset / fs->block_size;
	uint32_t off = bgdt_offset % fs->block_size;
	uint8_t *buf = kmalloc(fs->block_size);
	if (!buf) return -1;
	if (ext2_read_block(fs, block, buf) != 0) { kfree(buf); return -1; }
	memcpy(out, buf + off, sizeof(*out));
	kfree(buf);
	return 0;
}

static int ext2_write_bgdt(ext2_fs_t *fs, uint32_t group, const ext2_bgdt_t *in) {
	uint32_t bgdt_offset = fs->bgdt_block * fs->block_size + group * sizeof(ext2_bgdt_t);
	uint32_t block = bgdt_offset / fs->block_size;
	uint32_t off = bgdt_offset % fs->block_size;
	uint8_t *buf = kmalloc(fs->block_size);
	if (!buf) return -1;
	if (ext2_read_block(fs, block, buf) != 0) { kfree(buf); return -1; }
	memcpy(buf + off, in, sizeof(*in));
	int r = ext2_write_block(fs, block, buf);
	kfree(buf);
	return r;
}

static int ext2_read_inode(ext2_fs_t *fs, uint32_t inode_no, ext2_inode_t *out) {
	if (!fs || !fs->mounted || inode_no == 0) return -1;
	uint32_t group = (inode_no - 1) / fs->sb.s_inodes_per_group;
	uint32_t index = (inode_no - 1) % fs->sb.s_inodes_per_group;
	ext2_bgdt_t gd;
	if (ext2_read_bgdt(fs, group, &gd) != 0) return -1;

	uint32_t offset = gd.bg_inode_table * fs->block_size + index * fs->inode_size;
	uint32_t block = offset / fs->block_size;
	uint32_t off = offset % fs->block_size;
	uint8_t *buf = kmalloc(fs->block_size);
	if (!buf) return -1;
	if (ext2_read_block(fs, block, buf) != 0) { kfree(buf); return -1; }
	memset(out, 0, sizeof(*out));
	memcpy(out, buf + off, sizeof(*out) < fs->inode_size ? sizeof(*out) : fs->inode_size);
	kfree(buf);
	return 0;
}

static int ext2_write_inode(ext2_fs_t *fs, uint32_t inode_no, const ext2_inode_t *in) {
	if (!fs || !fs->mounted || inode_no == 0) return -1;
	uint32_t group = (inode_no - 1) / fs->sb.s_inodes_per_group;
	uint32_t index = (inode_no - 1) % fs->sb.s_inodes_per_group;
	ext2_bgdt_t gd;
	if (ext2_read_bgdt(fs, group, &gd) != 0) return -1;

	uint32_t offset = gd.bg_inode_table * fs->block_size + index * fs->inode_size;
	uint32_t block = offset / fs->block_size;
	uint32_t off = offset % fs->block_size;
	uint8_t *buf = kmalloc(fs->block_size);
	if (!buf) return -1;
	if (ext2_read_block(fs, block, buf) != 0) { kfree(buf); return -1; }
	memcpy(buf + off, in, sizeof(*in) < fs->inode_size ? sizeof(*in) : fs->inode_size);
	int r = ext2_write_block(fs, block, buf);
	kfree(buf);
	return r;
}

static int ext2_write_super(ext2_fs_t *fs) {
	uint8_t buf[1024];
	memset(buf, 0, sizeof(buf));
	memcpy(buf, &fs->sb, sizeof(fs->sb));
	/* superblock is at byte 1024 -> sector 2 */
	return fs->dev->write_sectors(fs->dev, 2, 2, buf);
}

static uint32_t ext2_get_inode_block(ext2_fs_t *fs, ext2_inode_t *ino, uint32_t n) {
	uint32_t ptrs = fs->block_size / 4;

	if (n < 12) return ino->i_block[n];
	n -= 12;

	if (n < ptrs) {
		if (ino->i_block[EXT2_IND_BLOCK] == 0) return 0;
		uint32_t *ind = kmalloc(fs->block_size);
		if (!ind) return 0;
		if (ext2_read_block(fs, ino->i_block[EXT2_IND_BLOCK], ind) != 0) { kfree(ind); return 0; }
		uint32_t v = ind[n];
		kfree(ind);
		return v;
	}
	n -= ptrs;

	if (n < ptrs * ptrs) {
		if (ino->i_block[EXT2_DIND_BLOCK] == 0) return 0;
		uint32_t *ind = kmalloc(fs->block_size);
		if (!ind) return 0;
		if (ext2_read_block(fs, ino->i_block[EXT2_DIND_BLOCK], ind) != 0) { kfree(ind); return 0; }
		uint32_t ind2_block = ind[n / ptrs];
		kfree(ind);
		if (ind2_block == 0) return 0;
		ind = kmalloc(fs->block_size);
		if (!ind) return 0;
		if (ext2_read_block(fs, ind2_block, ind) != 0) { kfree(ind); return 0; }
		uint32_t v = ind[n % ptrs];
		kfree(ind);
		return v;
	}

	/* triple indirect not implemented */
	return 0;
}

static int ext2_set_inode_block(ext2_fs_t *fs, uint32_t inode_no, ext2_inode_t *ino, uint32_t n, uint32_t block_no) {
	uint32_t ptrs = fs->block_size / 4;

	if (n < 12) {
		ino->i_block[n] = block_no;
		return ext2_write_inode(fs, inode_no, ino);
	}
	n -= 12;

	if (n < ptrs) {
		uint32_t *ind = kmalloc(fs->block_size);
		if (!ind) return -1;
		if (ino->i_block[EXT2_IND_BLOCK] == 0) return (kfree(ind), -1);
		if (ext2_read_block(fs, ino->i_block[EXT2_IND_BLOCK], ind) != 0) { kfree(ind); return -1; }
		ind[n] = block_no;
		int r = ext2_write_block(fs, ino->i_block[EXT2_IND_BLOCK], ind);
		kfree(ind);
		return r;
	}
	n -= ptrs;

	if (n < ptrs * ptrs) {
		if (ino->i_block[EXT2_DIND_BLOCK] == 0) return -1;
		uint32_t *ind = kmalloc(fs->block_size);
		if (!ind) return -1;
		if (ext2_read_block(fs, ino->i_block[EXT2_DIND_BLOCK], ind) != 0) { kfree(ind); return -1; }
		uint32_t ind2_block = ind[n / ptrs];
		kfree(ind);
		if (ind2_block == 0) return -1;
		ind = kmalloc(fs->block_size);
		if (!ind) return -1;
		if (ext2_read_block(fs, ind2_block, ind) != 0) { kfree(ind); return -1; }
		ind[n % ptrs] = block_no;
		int r = ext2_write_block(fs, ind2_block, ind);
		kfree(ind);
		return r;
	}

	return -1;
}

static int bitmap_test(uint8_t *bm, uint32_t i) { return (bm[i / 8] >> (i % 8)) & 1; }
static void bitmap_set(uint8_t *bm, uint32_t i)  { bm[i / 8] |= (uint8_t)(1u << (i % 8)); }

static int ext2_alloc_block(ext2_fs_t *fs, uint32_t *out_block) {
	uint8_t *bm = kmalloc(fs->block_size);
	if (!bm) return -1;

	for (uint32_t g = 0; g < fs->groups_count; g++) {
		ext2_bgdt_t gd;
		if (ext2_read_bgdt(fs, g, &gd) != 0) continue;
		if (gd.bg_free_blocks_count == 0) continue;
		if (ext2_read_block(fs, gd.bg_block_bitmap, bm) != 0) continue;

		for (uint32_t i = 0; i < fs->sb.s_blocks_per_group; i++) {
			uint32_t abs = g * fs->sb.s_blocks_per_group + fs->sb.s_first_data_block + i;
			if (abs >= fs->sb.s_blocks_count) break;
			if (!bitmap_test(bm, i)) {
				bitmap_set(bm, i);
				if (ext2_write_block(fs, gd.bg_block_bitmap, bm) != 0) { kfree(bm); return -1; }
				gd.bg_free_blocks_count--;
				if (ext2_write_bgdt(fs, g, &gd) != 0) { kfree(bm); return -1; }
				if (fs->sb.s_free_blocks_count > 0) fs->sb.s_free_blocks_count--;
				ext2_write_super(fs);
				/* zero the block */
				uint8_t *zero = kmalloc(fs->block_size);
				if (zero) { memset(zero, 0, fs->block_size); ext2_write_block(fs, abs, zero); kfree(zero); }
				*out_block = abs;
				kfree(bm);
				return 0;
			}
		}
	}

	kfree(bm);
	return -1;
}

static int ext2_alloc_inode(ext2_fs_t *fs, uint32_t *out_inode) {
	uint8_t *bm = kmalloc(fs->block_size);
	if (!bm) return -1;

	for (uint32_t g = 0; g < fs->groups_count; g++) {
		ext2_bgdt_t gd;
		if (ext2_read_bgdt(fs, g, &gd) != 0) continue;
		if (gd.bg_free_inodes_count == 0) continue;
		if (ext2_read_block(fs, gd.bg_inode_bitmap, bm) != 0) continue;

		for (uint32_t i = 0; i < fs->sb.s_inodes_per_group; i++) {
			uint32_t ino = g * fs->sb.s_inodes_per_group + i + 1;
			if (ino < fs->sb.s_first_ino) continue;
			if (!bitmap_test(bm, i)) {
				bitmap_set(bm, i);
				if (ext2_write_block(fs, gd.bg_inode_bitmap, bm) != 0) { kfree(bm); return -1; }
				gd.bg_free_inodes_count--;
				if (ext2_write_bgdt(fs, g, &gd) != 0) { kfree(bm); return -1; }
				if (fs->sb.s_free_inodes_count > 0) fs->sb.s_free_inodes_count--;
				ext2_write_super(fs);
				*out_inode = ino;
				kfree(bm);
				return 0;
			}
		}
	}

	kfree(bm);
	return -1;
}

static int ext2_ensure_block(ext2_fs_t *fs, uint32_t inode_no, ext2_inode_t *ino, uint32_t n, uint32_t *out_block) {
	uint32_t b = ext2_get_inode_block(fs, ino, n);
	if (b != 0) { *out_block = b; return 0; }

	uint32_t newb = 0;
	if (ext2_alloc_block(fs, &newb) != 0) return -1;

	/* For indirect blocks we may need to allocate the indirection block too (simple case: direct + single) */
	uint32_t ptrs = fs->block_size / 4;
	if (n >= 12 && n < 12 + ptrs) {
		if (ino->i_block[EXT2_IND_BLOCK] == 0) {
			uint32_t indb = 0;
			if (ext2_alloc_block(fs, &indb) != 0) return -1;
			ino->i_block[EXT2_IND_BLOCK] = indb;
			ino->i_blocks += (fs->block_size / 512);
			ext2_write_inode(fs, inode_no, ino);
		}
	} else if (n >= 12 + ptrs) {
		uint32_t dn = n - 12 - ptrs;
		if (ino->i_block[EXT2_DIND_BLOCK] == 0) {
			uint32_t dindb = 0;
			if (ext2_alloc_block(fs, &dindb) != 0) return -1;
			ino->i_block[EXT2_DIND_BLOCK] = dindb;
			ino->i_blocks += (fs->block_size / 512);
			ext2_write_inode(fs, inode_no, ino);
		}
		uint32_t *ind = kmalloc(fs->block_size);
		if (!ind) return -1;
		if (ext2_read_block(fs, ino->i_block[EXT2_DIND_BLOCK], ind) != 0) { kfree(ind); return -1; }
		uint32_t ind2_block = ind[dn / ptrs];
		if (ind2_block == 0) {
			if (ext2_alloc_block(fs, &ind2_block) != 0) { kfree(ind); return -1; }
			ind[dn / ptrs] = ind2_block;
			ext2_write_block(fs, ino->i_block[EXT2_DIND_BLOCK], ind);
			ino->i_blocks += (fs->block_size / 512);
			ext2_write_inode(fs, inode_no, ino);
		}
		kfree(ind);
	}

	if (ext2_set_inode_block(fs, inode_no, ino, n, newb) != 0) return -1;
	ino->i_blocks += (fs->block_size / 512);
	ext2_write_inode(fs, inode_no, ino);
	*out_block = newb;
	return 0;
}

static int raw_write_block(struct disk_dev *dev, uint32_t block, uint32_t bs, const void *buf) {
	uint32_t spb = bs / dev->sector_size;
	if (spb == 0) return -1;
	return dev->write_sectors(dev, (uint64_t)block * spb, spb, buf);
}

static int is_backup_group(uint32_t g) {
	if (g == 0 || g == 1) return 1;
	uint32_t p;
	for (p = 3; p <= g; p *= 3) if (p == g) return 1;
	for (p = 5; p <= g; p *= 5) if (p == g) return 1;
	for (p = 7; p <= g; p *= 7) if (p == g) return 1;
	return 0;
}

int ext2_format(struct disk_dev *dev) {
	serial_puts("[ext2] format start\n");
	if (!dev || !dev->present || dev->read_only) { serial_puts("[ext2] bad dev/present/ro\n"); return -1; }
	if (dev->type == DISK_TYPE_ATAPI) { serial_puts("[ext2] atapi\n"); return -1; }
	if (dev->sector_size == 0 || dev->sector_count == 0) { serial_puts("[ext2] bad geometry\n"); return -1; }

	uint32_t bs = 4096;
	uint32_t inode_size = 256;
	uint32_t spb = bs / dev->sector_size;
	if (spb == 0) return -1;

	uint64_t total_bytes = (uint64_t)dev->sector_count * dev->sector_size;
	uint32_t blocks_count = (uint32_t)(total_bytes / bs);
	uint32_t blocks_per_group = bs * 8;
	uint32_t inodes_per_group = bs * 8;
	if (inodes_per_group > 65536) inodes_per_group = 65536;
	uint32_t groups = (blocks_count + blocks_per_group - 1) / blocks_per_group;
	if (groups == 0) groups = 1;

	fprintf(&sputc, "[ext2] blocks=%d groups=%d bs=%d inodes/g=%d\n", (int)blocks_count, (int)groups, (int)bs, (int)inodes_per_group);
	if (blocks_count < 64) { serial_puts("[ext2] too small\n"); return -1; }

	uint32_t inode_table_blocks = (inodes_per_group * inode_size + bs - 1) / bs;
	uint32_t gdt_blocks = (groups * sizeof(ext2_bgdt_t) + bs - 1) / bs;
	uint32_t first_data_block = (bs == 1024) ? 1 : 0;

	uint8_t *zero = kmalloc(bs);
	uint8_t *bbm = kmalloc(bs);
	uint8_t *ibm = kmalloc(bs);
	uint8_t *blk = kmalloc(bs);
	ext2_bgdt_t *gdt = kmalloc(gdt_blocks * bs);
	if (!zero || !bbm || !ibm || !blk || !gdt) {
		serial_puts("[ext2] kmalloc failed\n");
		if (zero) kfree(zero);
		if (bbm) kfree(bbm);
		if (ibm) kfree(ibm);
		if (blk) kfree(blk);
		if (gdt) kfree(gdt);
		return -1;
	}
	memset(zero, 0, bs);
	memset(gdt, 0, gdt_blocks * bs);

	ext2_superblock_t sb;
	memset(&sb, 0, sizeof(sb));
	sb.s_inodes_count = inodes_per_group * groups;
	sb.s_blocks_count = blocks_count;
	sb.s_r_blocks_count = 0;
	sb.s_first_data_block = first_data_block;
	sb.s_log_block_size = (bs == 1024) ? 0 : (bs == 2048 ? 1 : 2);
	sb.s_log_frag_size = sb.s_log_block_size;
	sb.s_blocks_per_group = blocks_per_group;
	sb.s_frags_per_group = blocks_per_group;
	sb.s_inodes_per_group = inodes_per_group;
	sb.s_magic = EXT2_SUPER_MAGIC;
	sb.s_state = 1;
	sb.s_errors = 1;
	sb.s_rev_level = 1;
	sb.s_first_ino = 11;
	sb.s_inode_size = (uint16_t)inode_size;
	sb.s_max_mnt_count = (uint16_t)-1;

	/* First pass: compute layout and init bitmaps/inode tables */
	uint32_t total_free_blocks = 0;
	uint32_t total_free_inodes = 0;

	/* Zero full region up to blocks_count (metadata will be overwritten) */
	for (uint32_t b = 0; b < blocks_count; b++) {
		/* only zero metadata areas later; avoid wiping huge disks here */
		(void)b;
		break;
	}

	for (uint32_t g = 0; g < groups; g++) {
		uint32_t group_first = first_data_block + g * blocks_per_group;
		uint32_t backup = is_backup_group(g) ? (1 + gdt_blocks) : 0; /* sb + gdt */
		uint32_t bbm_block = group_first + backup;
		uint32_t ibm_block = bbm_block + 1;
		uint32_t it_block = ibm_block + 1;
		uint32_t data_start = it_block + inode_table_blocks;

		gdt[g].bg_block_bitmap = bbm_block;
		gdt[g].bg_inode_bitmap = ibm_block;
		gdt[g].bg_inode_table = it_block;
		gdt[g].bg_used_dirs_count = 0;

		/* Block bitmap */
		memset(bbm, 0, bs);
		uint32_t group_blocks = blocks_per_group;
		if (group_first + group_blocks > blocks_count) group_blocks = blocks_count - group_first;
		/* mark metadata blocks used */
		uint32_t meta_end = data_start;
		for (uint32_t i = 0; i < group_blocks; i++) {
			uint32_t abs = group_first + i;
			if (abs < meta_end) bbm[i / 8] |= (uint8_t)(1u << (i % 8));
		}
		/* mark blocks beyond filesystem end as used */
		for (uint32_t i = group_blocks; i < blocks_per_group; i++) {
			bbm[i / 8] |= (uint8_t)(1u << (i % 8));
		}
		uint32_t free_blocks = 0;
		for (uint32_t i = 0; i < group_blocks; i++) {
			if (!(bbm[i / 8] & (1u << (i % 8)))) free_blocks++;
		}
		gdt[g].bg_free_blocks_count = (uint16_t)free_blocks;
		total_free_blocks += free_blocks;

		/* Inode bitmap */
		memset(ibm, 0, bs);
		uint32_t group_inodes = inodes_per_group;
		uint32_t first_ino_in_group = g * inodes_per_group + 1;
		for (uint32_t i = 0; i < group_inodes; i++) {
			uint32_t ino = first_ino_in_group + i;
			if (ino < sb.s_first_ino || ino == 0) {
				ibm[i / 8] |= (uint8_t)(1u << (i % 8));
			}
		}
		/* root inode = 2 */
		if (g == 0) {
			ibm[(2 - 1) / 8] |= (uint8_t)(1u << ((2 - 1) % 8));
		}
		uint32_t free_inodes = 0;
		for (uint32_t i = 0; i < group_inodes; i++) {
			if (!(ibm[i / 8] & (1u << (i % 8)))) free_inodes++;
		}
		gdt[g].bg_free_inodes_count = (uint16_t)free_inodes;
		total_free_inodes += free_inodes;

		/* write bitmaps */
		if (raw_write_block(dev, bbm_block, bs, bbm) != 0) { serial_puts("[ext2] bbm write fail\n"); }
		if (raw_write_block(dev, ibm_block, bs, ibm) != 0) { serial_puts("[ext2] ibm write fail\n"); }

		/* zero inode table */
		for (uint32_t i = 0; i < inode_table_blocks; i++) {
			if (raw_write_block(dev, it_block + i, bs, zero) != 0) { serial_puts("[ext2] it zero fail\n"); break; }
		}
	}

	/* Create root directory in group 0 */
	uint32_t g0_first = first_data_block;
	uint32_t g0_backup = 1 + gdt_blocks;
	uint32_t g0_bbm = g0_first + g0_backup;
	uint32_t g0_it = g0_bbm + 2;
	uint32_t g0_data = g0_it + inode_table_blocks;
	uint32_t root_block = g0_data; /* first data block in group 0 */

	/* mark root_block used in group 0 block bitmap */
	raw_write_block(dev, g0_bbm, bs, zero); /* will reload properly */
	/* rebuild g0 bbm */
	{
		uint32_t g = 0;
		uint32_t group_first = first_data_block + g * blocks_per_group;
		uint32_t backup = is_backup_group(g) ? (1 + gdt_blocks) : 0;
		uint32_t bbm_block = group_first + backup;
		uint32_t it_block = bbm_block + 2;
		uint32_t data_start = it_block + inode_table_blocks;
		memset(bbm, 0, bs);
		uint32_t group_blocks = blocks_per_group;
		if (group_first + group_blocks > blocks_count) group_blocks = blocks_count - group_first;
		for (uint32_t i = 0; i < group_blocks; i++) {
			uint32_t abs = group_first + i;
			if (abs < data_start || abs == root_block) bbm[i / 8] |= (uint8_t)(1u << (i % 8));
		}
		for (uint32_t i = group_blocks; i < blocks_per_group; i++) bbm[i / 8] |= (uint8_t)(1u << (i % 8));
		uint32_t free_blocks = 0;
		for (uint32_t i = 0; i < group_blocks; i++) {
			if (!(bbm[i / 8] & (1u << (i % 8)))) free_blocks++;
		}
		gdt[0].bg_free_blocks_count = (uint16_t)free_blocks;
		/* recompute total free blocks */
		total_free_blocks = 0;
		for (uint32_t gg = 0; gg < groups; gg++) total_free_blocks += gdt[gg].bg_free_blocks_count;
		raw_write_block(dev, bbm_block, bs, bbm);
	}

	gdt[0].bg_used_dirs_count = 1;

	/* root dir content */
	memset(blk, 0, bs);
	ext2_dirent_t *dot = (ext2_dirent_t *)blk;
	dot->inode = EXT2_ROOT_INO;
	dot->rec_len = 12;
	dot->name_len = 1;
	dot->file_type = EXT2_FT_DIR;
	dot->name[0] = '.';
	ext2_dirent_t *dotdot = (ext2_dirent_t *)(blk + 12);
	dotdot->inode = EXT2_ROOT_INO;
	dotdot->rec_len = (uint16_t)(bs - 12);
	dotdot->name_len = 2;
	dotdot->file_type = EXT2_FT_DIR;
	dotdot->name[0] = '.';
	dotdot->name[1] = '.';
	if (raw_write_block(dev, root_block, bs, blk) != 0) serial_puts("[ext2] root block write fail\n");

	/* root inode */
	ext2_inode_t root;
	memset(&root, 0, sizeof(root));
	root.i_mode = EXT2_S_IFDIR | 0755;
	root.i_links_count = 2;
	root.i_size = bs;
	root.i_blocks = bs / 512;
	root.i_block[0] = root_block;
	memset(blk, 0, bs);
	memcpy(blk + (EXT2_ROOT_INO - 1) * inode_size, &root, sizeof(root));
	if (raw_write_block(dev, g0_it, bs, blk) != 0) serial_puts("[ext2] root inode write fail\n");

	/* finalize superblock */
	sb.s_free_blocks_count = total_free_blocks;
	sb.s_free_inodes_count = total_free_inodes;
	memset(blk, 0, bs);
	memcpy(blk, &sb, (sizeof(sb) < bs) ? sizeof(sb) : bs);

	/* write superblock + GDT to group 0 (and backups) */
	for (uint32_t g = 0; g < groups; g++) {
		if (!is_backup_group(g)) continue;
		uint32_t group_first = first_data_block + g * blocks_per_group;
		/* superblock */
		if (bs == 1024) {
			raw_write_block(dev, group_first, bs, blk);
		} else {
			/* for bs>1024, superblock is at byte 1024 (within block 0 of disk/group) */
			uint8_t sbblk[1024];
			memset(sbblk, 0, sizeof(sbblk));
			memcpy(sbblk, &sb, sizeof(sb));
					if (dev->write_sectors(dev, 2 + (uint64_t)group_first * spb, 2, sbblk) != 0) serial_puts("[ext2] sb write fail\n");
		}
		/* gdt */
		uint32_t gdt_start = group_first + ((bs == 1024) ? 2 : 1);
		uint8_t *gdtbytes = (uint8_t *)gdt;
		for (uint32_t i = 0; i < gdt_blocks; i++) {
			memset(blk, 0, bs);
			memcpy(blk, gdtbytes + i * bs, bs);
			if (raw_write_block(dev, gdt_start + i, bs, blk) != 0) serial_puts("[ext2] gdt write fail\n");
		}
	}

	kfree(gdt);
	kfree(blk);
	kfree(ibm);
	kfree(bbm);
	kfree(zero);
	serial_puts("[ext2] format done\n");
	return 0;
}

int ext2_mount(ext2_fs_t *fs, struct disk_dev *dev) {
	if (!fs || !dev) return -1;
	memset(fs, 0, sizeof(*fs));
	fs->dev = dev;

	uint8_t buf[1024];
	if (dev->read_sectors(dev, 2, 2, buf) != 0) return -1;
	memcpy(&fs->sb, buf, sizeof(fs->sb));
	if (fs->sb.s_magic != EXT2_SUPER_MAGIC) return -1;

	fs->block_size = 1024u << fs->sb.s_log_block_size;
	fs->inode_size = (fs->sb.s_rev_level >= 1 && fs->sb.s_inode_size) ? fs->sb.s_inode_size : 128;
	fs->groups_count = (fs->sb.s_blocks_count + fs->sb.s_blocks_per_group - 1) / fs->sb.s_blocks_per_group;
	fs->bgdt_block = (fs->block_size == 1024) ? 2 : 1;
	fs->mounted = true;
	return 0;
}

static int name_eq(const char *name, uint8_t name_len, const char *needle) {
	size_t nlen = 0;
	while (needle[nlen]) nlen++;
	if (nlen != name_len) return 0;
	for (uint8_t i = 0; i < name_len; i++) if (name[i] != needle[i]) return 0;
	return 1;
}

static int ext2_dir_lookup(ext2_fs_t *fs, ext2_inode_t *dir, const char *name, uint32_t *out_ino) {
	uint8_t *block = kmalloc(fs->block_size);
	if (!block) return -1;

	uint32_t blocks = (dir->i_size + fs->block_size - 1) / fs->block_size;
	for (uint32_t bi = 0; bi < blocks; bi++) {
		uint32_t b = ext2_get_inode_block(fs, dir, bi);
		if (b == 0) continue;
		if (ext2_read_block(fs, b, block) != 0) { kfree(block); return -1; }

		uint32_t pos = 0;
		while (pos < fs->block_size) {
			ext2_dirent_t *e = (ext2_dirent_t *)(block + pos);
			if (e->rec_len == 0) break;
			if (e->inode != 0 && name_eq(e->name, e->name_len, name)) {
				*out_ino = e->inode;
				kfree(block);
				return 0;
			}
			pos += e->rec_len;
		}
	}

	kfree(block);
	return -1;
}

static int ext2_dir_add(ext2_fs_t *fs, uint32_t dir_ino, ext2_inode_t *dir, const char *name, uint32_t child_ino, uint8_t file_type) {
	size_t nlen = 0;
	while (name[nlen]) nlen++;
	uint16_t needed = (uint16_t)((8 + nlen + 3) & ~3);

	uint8_t *block = kmalloc(fs->block_size);
	if (!block) return -1;

	uint32_t blocks = (dir->i_size + fs->block_size - 1) / fs->block_size;
	for (uint32_t bi = 0; bi < blocks; bi++) {
		uint32_t b = ext2_get_inode_block(fs, dir, bi);
		if (b == 0) continue;
		if (ext2_read_block(fs, b, block) != 0) { kfree(block); return -1; }

		uint32_t pos = 0;
		while (pos < fs->block_size) {
			ext2_dirent_t *e = (ext2_dirent_t *)(block + pos);
			if (e->rec_len == 0) break;
			uint16_t actual = (uint16_t)((8 + e->name_len + 3) & ~3);
			if (e->inode != 0 && e->rec_len >= actual + needed) {
				uint16_t old = e->rec_len;
				e->rec_len = actual;
				ext2_dirent_t *ne = (ext2_dirent_t *)(block + pos + actual);
				ne->inode = child_ino;
				ne->rec_len = (uint16_t)(old - actual);
				ne->name_len = (uint8_t)nlen;
				ne->file_type = file_type;
				memcpy(ne->name, name, nlen);
				int r = ext2_write_block(fs, b, block);
				kfree(block);
				return r;
			}
			if (e->inode == 0 && e->rec_len >= needed) {
				e->inode = child_ino;
				e->name_len = (uint8_t)nlen;
				e->file_type = file_type;
				memcpy(e->name, name, nlen);
				int r = ext2_write_block(fs, b, block);
				kfree(block);
				return r;
			}
			pos += e->rec_len;
		}
	}

	/* Need a new block for this directory */
	uint32_t newb = 0;
	uint32_t new_index = blocks;
	if (ext2_ensure_block(fs, dir_ino, dir, new_index, &newb) != 0) { kfree(block); return -1; }
	memset(block, 0, fs->block_size);
	ext2_dirent_t *ne = (ext2_dirent_t *)block;
	ne->inode = child_ino;
	ne->rec_len = (uint16_t)fs->block_size;
	ne->name_len = (uint8_t)nlen;
	ne->file_type = file_type;
	memcpy(ne->name, name, nlen);
	int r = ext2_write_block(fs, newb, block);
	dir->i_size += fs->block_size;
	ext2_write_inode(fs, dir_ino, dir);
	kfree(block);
	return r;
}

static int ext2_resolve_path(ext2_fs_t *fs, const char *path, uint32_t *out_ino) {
	if (!fs || !path || !path[0]) return -1;
	uint32_t ino = EXT2_ROOT_INO;
	if (path[0] == '/' && path[1] == '\0') { *out_ino = ino; return 0; }

	const char *p = path;
	if (*p == '/') p++;

	char part[128];
	while (*p) {
		size_t i = 0;
		while (p[i] && p[i] != '/' && i < sizeof(part) - 1) { part[i] = p[i]; i++; }
		part[i] = '\0';
		if (i == 0) { if (p[i] == '/') { p++; continue; } break; }

		ext2_inode_t dir;
		if (ext2_read_inode(fs, ino, &dir) != 0) return -1;
		if ((dir.i_mode & 0xF000) != EXT2_S_IFDIR) return -1;
		uint32_t next = 0;
		if (ext2_dir_lookup(fs, &dir, part, &next) != 0) return -1;
		ino = next;

		p += i;
		if (*p == '/') p++;
	}

	*out_ino = ino;
	return 0;
}

static int ext2_resolve_parent(ext2_fs_t *fs, const char *path, uint32_t *parent_ino, char *leaf, size_t leaf_size) {
	if (!path || path[0] != '/') return -1;
	/* find last slash */
	const char *last = path;
	for (const char *p = path; *p; p++) if (*p == '/') last = p;
	/* leaf */
	size_t li = 0;
	const char *lp = last + 1;
	while (*lp && li + 1 < leaf_size) leaf[li++] = *lp++;
	leaf[li] = '\0';
	if (li == 0) return -1;

	char parent[256];
	size_t plen = (size_t)(last - path);
	if (plen == 0) { parent[0] = '/'; parent[1] = '\0'; }
	else {
		if (plen >= sizeof(parent)) plen = sizeof(parent) - 1;
		memcpy(parent, path, plen);
		parent[plen] = '\0';
	}
	return ext2_resolve_path(fs, parent, parent_ino);
}

static uint32_t parse_mode(const char *mode) {
	uint32_t f = 0;
	if (!mode) return EXT2_O_READ;
	bool plus = false;
	for (const char *p = mode; *p; p++) if (*p == '+') plus = true;
	switch (mode[0]) {
		case 'r': f = EXT2_O_READ | (plus ? EXT2_O_WRITE : 0); break;
		case 'w': f = EXT2_O_WRITE | EXT2_O_CREATE | EXT2_O_TRUNC | (plus ? EXT2_O_READ : 0); break;
		case 'a': f = EXT2_O_WRITE | EXT2_O_CREATE | EXT2_O_APPEND | (plus ? EXT2_O_READ : 0); break;
		default: f = EXT2_O_READ; break;
	}
	return f;
}

FILE *ext2_fopen(ext2_fs_t *fs, const char *name, const char *mode) {
	if (!fs || !fs->mounted || !name) return NULL;
	uint32_t flags = parse_mode(mode);

	uint32_t ino_no = 0;
	int found = ext2_resolve_path(fs, name, &ino_no);

	if (!found) {
		/* found */
	} else {
		if (!(flags & EXT2_O_CREATE)) return NULL;
		/* create file */
		char leaf[128];
		uint32_t parent_ino = 0;
		if (ext2_resolve_parent(fs, name, &parent_ino, leaf, sizeof(leaf)) != 0) return NULL;
		ext2_inode_t parent;
		if (ext2_read_inode(fs, parent_ino, &parent) != 0) return NULL;
		if ((parent.i_mode & 0xF000) != EXT2_S_IFDIR) return NULL;

		uint32_t new_ino = 0;
		if (ext2_alloc_inode(fs, &new_ino) != 0) return NULL;
		ext2_inode_t ni;
		memset(&ni, 0, sizeof(ni));
		ni.i_mode = EXT2_S_IFREG | 0644;
		ni.i_links_count = 1;
		ni.i_size = 0;
		if (ext2_write_inode(fs, new_ino, &ni) != 0) return NULL;
		if (ext2_dir_add(fs, parent_ino, &parent, leaf, new_ino, EXT2_FT_REG_FILE) != 0) return NULL;
		ino_no = new_ino;
		found = 0;
	}

	ext2_inode_t ino;
	if (ext2_read_inode(fs, ino_no, &ino) != 0) return NULL;

	if ((flags & EXT2_O_TRUNC) && (flags & EXT2_O_WRITE)) {
		/* simple truncate: drop size (blocks left allocated for simplicity) */
		ino.i_size = 0;
		ext2_write_inode(fs, ino_no, &ino);
	}

	FILE *f = kmalloc(sizeof(FILE));
	if (!f) return NULL;
	memset(f, 0, sizeof(*f));
	f->fs = fs;
	f->inode_no = ino_no;
	f->inode = ino;
	f->pos = (flags & EXT2_O_APPEND) ? ino.i_size : 0;
	f->flags = flags;
	f->eof = false;
	f->error = false;
	f->used = true;
	return f;
}

size_t ext2_fread(void *ptr, size_t size, size_t nmemb, FILE *stream) {
	if (!ptr || !stream || !stream->used || !stream->fs) return 0;
	if (!(stream->flags & EXT2_O_READ)) { stream->error = true; return 0; }
	size_t total = size * nmemb;
	if (total == 0) return 0;

	uint8_t *out = (uint8_t *)ptr;
	size_t bytes_read = 0;
	ext2_fs_t *fs = stream->fs;

	while (bytes_read < total) {
		if (stream->pos >= stream->inode.i_size) { stream->eof = true; break; }
		uint32_t block_index = stream->pos / fs->block_size;
		uint32_t block_off = stream->pos % fs->block_size;
		uint32_t b = ext2_get_inode_block(fs, &stream->inode, block_index);
		if (b == 0) { stream->eof = true; break; }

		uint8_t *buf = kmalloc(fs->block_size);
		if (!buf) { stream->error = true; break; }
		if (ext2_read_block(fs, b, buf) != 0) { kfree(buf); stream->error = true; break; }

		size_t avail = fs->block_size - block_off;
		size_t remain_file = stream->inode.i_size - stream->pos;
		size_t remain_req = total - bytes_read;
		size_t chunk = avail;
		if (chunk > remain_file) chunk = remain_file;
		if (chunk > remain_req) chunk = remain_req;

		memcpy(out + bytes_read, buf + block_off, chunk);
		kfree(buf);

		stream->pos += (uint32_t)chunk;
		bytes_read += chunk;
	}

	return (size == 0) ? 0 : (bytes_read / size);
}

size_t ext2_fwrite(const void *ptr, size_t size, size_t nmemb, FILE *stream) {
	if (!ptr || !stream || !stream->used || !stream->fs) return 0;
	if (!(stream->flags & EXT2_O_WRITE)) { stream->error = true; return 0; }
	size_t total = size * nmemb;
	if (total == 0) return 0;

	const uint8_t *in = (const uint8_t *)ptr;
	size_t bytes_written = 0;
	ext2_fs_t *fs = stream->fs;

	while (bytes_written < total) {
		uint32_t block_index = stream->pos / fs->block_size;
		uint32_t block_off = stream->pos % fs->block_size;
		uint32_t b = 0;
		if (ext2_ensure_block(fs, stream->inode_no, &stream->inode, block_index, &b) != 0) {
			stream->error = true;
			break;
		}

		uint8_t *buf = kmalloc(fs->block_size);
		if (!buf) { stream->error = true; break; }
		if (ext2_read_block(fs, b, buf) != 0) { memset(buf, 0, fs->block_size); }

		size_t avail = fs->block_size - block_off;
		size_t remain_req = total - bytes_written;
		size_t chunk = avail < remain_req ? avail : remain_req;
		memcpy(buf + block_off, in + bytes_written, chunk);

		if (ext2_write_block(fs, b, buf) != 0) { kfree(buf); stream->error = true; break; }
		kfree(buf);

		stream->pos += (uint32_t)chunk;
		bytes_written += chunk;
		if (stream->pos > stream->inode.i_size) {
			stream->inode.i_size = stream->pos;
			ext2_write_inode(fs, stream->inode_no, &stream->inode);
		}
	}

	/* persist inode size */
	ext2_write_inode(fs, stream->inode_no, &stream->inode);
	return (size == 0) ? 0 : (bytes_written / size);
}

int ext2_fseek(FILE *stream, long offset, int whence) {
	if (!stream || !stream->used) return -1;
	long base = 0;
	switch (whence) {
		case SEEK_SET: base = 0; break;
		case SEEK_CUR: base = (long)stream->pos; break;
		case SEEK_END: base = (long)stream->inode.i_size; break;
		default: return -1;
	}
	long np = base + offset;
	if (np < 0) return -1;
	stream->pos = (uint32_t)np;
	stream->eof = false;
	return 0;
}

long ext2_ftell(FILE *stream) {
	if (!stream || !stream->used) return -1;
	return (long)stream->pos;
}

int ext2_fclose(FILE *stream) {
	if (!stream || !stream->used) return -1;
	ext2_write_inode(stream->fs, stream->inode_no, &stream->inode);
	stream->used = false;
	kfree(stream);
	return 0;
}

static int ext2_dir_remove(ext2_fs_t *fs, uint32_t dir_ino, ext2_inode_t *dir, const char *name, uint32_t *out_ino) {
	uint8_t *block = kmalloc(fs->block_size);
	if (!block) return -1;

	uint32_t blocks = (dir->i_size + fs->block_size - 1) / fs->block_size;
	for (uint32_t bi = 0; bi < blocks; bi++) {
		uint32_t b = ext2_get_inode_block(fs, dir, bi);
		if (b == 0) continue;
		if (ext2_read_block(fs, b, block) != 0) { kfree(block); return -1; }

		uint32_t pos = 0;
		ext2_dirent_t *prev = NULL;
		while (pos < fs->block_size) {
			ext2_dirent_t *e = (ext2_dirent_t *)(block + pos);
			if (e->rec_len == 0) break;
			if (e->inode != 0 && name_eq(e->name, e->name_len, name)) {
				if (out_ino) *out_ino = e->inode;
				if (prev) {
					prev->rec_len = (uint16_t)(prev->rec_len + e->rec_len);
				} else {
					e->inode = 0;
				}
				int r = ext2_write_block(fs, b, block);
				kfree(block);
				return r;
			}
			prev = e;
			pos += e->rec_len;
		}
	}

	kfree(block);
	return -1;
}

int ext2_mkdir(ext2_fs_t *fs, const char *path) {
	if (!fs || !fs->mounted || !path) return -1;

	uint32_t existing = 0;
	if (ext2_resolve_path(fs, path, &existing) == 0) return -1; /* already exists */

	char leaf[128];
	uint32_t parent_ino = 0;
	if (ext2_resolve_parent(fs, path, &parent_ino, leaf, sizeof(leaf)) != 0) return -1;

	ext2_inode_t parent;
	if (ext2_read_inode(fs, parent_ino, &parent) != 0) return -1;
	if ((parent.i_mode & 0xF000) != EXT2_S_IFDIR) return -1;

	uint32_t new_ino = 0;
	if (ext2_alloc_inode(fs, &new_ino) != 0) return -1;

	ext2_inode_t ino;
	memset(&ino, 0, sizeof(ino));
	ino.i_mode = EXT2_S_IFDIR | 0755;
	ino.i_links_count = 2; /* . and parent's entry */
	ino.i_size = 0;

	/* allocate one data block for '.' and '..' */
	uint32_t bno = 0;
	if (ext2_alloc_block(fs, &bno) != 0) return -1;
	ino.i_block[0] = bno;
	ino.i_blocks = (fs->block_size / 512);
	ino.i_size = fs->block_size;
	if (ext2_write_inode(fs, new_ino, &ino) != 0) return -1;

	uint8_t *block = kmalloc(fs->block_size);
	if (!block) return -1;
	memset(block, 0, fs->block_size);

	ext2_dirent_t *dot = (ext2_dirent_t *)block;
	dot->inode = new_ino;
	dot->name_len = 1;
	dot->file_type = EXT2_FT_DIR;
	dot->name[0] = '.';
	dot->rec_len = 12;

	ext2_dirent_t *dotdot = (ext2_dirent_t *)(block + 12);
	dotdot->inode = parent_ino;
	dotdot->name_len = 2;
	dotdot->file_type = EXT2_FT_DIR;
	dotdot->name[0] = '.';
	dotdot->name[1] = '.';
	dotdot->rec_len = (uint16_t)(fs->block_size - 12);

	if (ext2_write_block(fs, bno, block) != 0) { kfree(block); return -1; }
	kfree(block);

	if (ext2_dir_add(fs, parent_ino, &parent, leaf, new_ino, EXT2_FT_DIR) != 0) return -1;

	/* parent gained a link via '..' (re-read in case dir_add updated size) */
	if (ext2_read_inode(fs, parent_ino, &parent) != 0) return -1;
	parent.i_links_count++;
	ext2_write_inode(fs, parent_ino, &parent);

	/* update group used dirs count */
	uint32_t group = (new_ino - 1) / fs->sb.s_inodes_per_group;
	ext2_bgdt_t gd;
	if (ext2_read_bgdt(fs, group, &gd) == 0) {
		gd.bg_used_dirs_count++;
		ext2_write_bgdt(fs, group, &gd);
	}

	return 0;
}

int ext2_rename(ext2_fs_t *fs, const char *oldpath, const char *newpath) {
	if (!fs || !fs->mounted || !oldpath || !newpath) return -1;

	uint32_t old_ino_no = 0;
	if (ext2_resolve_path(fs, oldpath, &old_ino_no) != 0) return -1;

	ext2_inode_t old_ino;
	if (ext2_read_inode(fs, old_ino_no, &old_ino) != 0) return -1;

	char old_leaf[128];
	uint32_t old_parent_ino = 0;
	if (ext2_resolve_parent(fs, oldpath, &old_parent_ino, old_leaf, sizeof(old_leaf)) != 0) return -1;

	char new_leaf[128];
	uint32_t new_parent_ino = 0;
	if (ext2_resolve_parent(fs, newpath, &new_parent_ino, new_leaf, sizeof(new_leaf)) != 0) return -1;

	/* If target exists, refuse for now (simple/safe) */
	uint32_t existing = 0;
	if (ext2_resolve_path(fs, newpath, &existing) == 0) return -1;

	/* Add new entry first */
	ext2_inode_t new_parent;
	if (ext2_read_inode(fs, new_parent_ino, &new_parent) != 0) return -1;
	uint8_t ftype = ((old_ino.i_mode & 0xF000) == EXT2_S_IFDIR) ? EXT2_FT_DIR : EXT2_FT_REG_FILE;
	if (ext2_dir_add(fs, new_parent_ino, &new_parent, new_leaf, old_ino_no, ftype) != 0) return -1;
	/* re-read because dir_add may have updated size */
	if (ext2_read_inode(fs, new_parent_ino, &new_parent) != 0) return -1;

	/* Remove old entry */
	ext2_inode_t old_parent;
	if (ext2_read_inode(fs, old_parent_ino, &old_parent) != 0) return -1;
	if (ext2_dir_remove(fs, old_parent_ino, &old_parent, old_leaf, NULL) != 0) return -1;
	if (ext2_read_inode(fs, old_parent_ino, &old_parent) != 0) return -1;

	/* If directory moved across parents, fix '..' and link counts */
	if (((old_ino.i_mode & 0xF000) == EXT2_S_IFDIR) && old_parent_ino != new_parent_ino) {
		/* update '..' in moved directory */
		uint8_t *block = kmalloc(fs->block_size);
		if (block) {
			uint32_t b = ext2_get_inode_block(fs, &old_ino, 0);
			if (b && ext2_read_block(fs, b, block) == 0) {
				uint32_t pos = 0;
				while (pos < fs->block_size) {
					ext2_dirent_t *e = (ext2_dirent_t *)(block + pos);
					if (e->rec_len == 0) break;
					if (e->inode != 0 && e->name_len == 2 && e->name[0] == '.' && e->name[1] == '.') {
						e->inode = new_parent_ino;
						ext2_write_block(fs, b, block);
						break;
					}
					pos += e->rec_len;
				}
			}
			kfree(block);
		}

		/* old parent lost a '..' link, new parent gained it */
		if (old_parent.i_links_count > 0) old_parent.i_links_count--;
		ext2_write_inode(fs, old_parent_ino, &old_parent);
		new_parent.i_links_count++;
		ext2_write_inode(fs, new_parent_ino, &new_parent);
	}

	return 0;
}
