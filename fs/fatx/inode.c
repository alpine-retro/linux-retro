// SPDX-License-Identifier: GPL-2.0-only
/*
 *  linux/fs/fatx/inode.c
 *
 *  Written 1992,1993 by Werner Almesberger
 *  VFAT extensions by Gordon Chaffee, merged with fatx fs by Henrik Storner
 *  Rewritten for the constant inumbers support by Al Viro
 *
 *  Fixes:
 *
 *	Max Cohan: Fixed invalid FSINFO offset when info_sector is 0
 *
 *  FATX port 2005 by Edgar Hucek
 *
 */

#include <linux/module.h>
#include <linux/init.h>
#include <linux/time.h>
#include <linux/slab.h>
#include <linux/seq_file.h>
#include <linux/fatx_fs.h>
#include <linux/pagemap.h>
#include <linux/buffer_head.h>
#include <linux/mount.h>
#include <linux/vfs.h>
#include <linux/fs_context.h>
#include <linux/fs_parser.h>
#include <linux/iversion.h>
#include <linux/blkdev.h>
#include <linux/timekeeping.h>
#include <linux/mpage.h>
#include <linux/unaligned.h>

#ifndef CONFIG_FAT_DEFAULT_IOCHARSET
/* if user don't select VFAT, this is undefined. */
#define CONFIG_FAT_DEFAULT_IOCHARSET	""
#endif

unsigned int fatx_debug = 0;

#define PRINTK(format, args...) do { if (fatx_debug) printk( format, ##args ); } while(0)



static __s64 fatx_add_cluster(struct inode *inode)
{
	__s64 err, cluster;

	PRINTK("FATX: %s\n", __FUNCTION__);
	err = fatx_alloc_clusters(inode, &cluster, 1);
	if (err) {
		PRINTK("FATX: %s fatx_alloc_clusters error cluster 0x%08llx\n", __FUNCTION__, cluster);
		return err;
	}
	/* FIXME: this cluster should be added after data of this
	 * cluster is writed */
	err = fatx_chain_add(inode, cluster, 1);
	if (err) {
		PRINTK("FATX: %s fatx_chain_add error cluster 0x%08llx\n", __FUNCTION__, cluster);
		fatx_free_clusters(inode, cluster);
	}
	return err;
}

static int fatx_get_block(struct inode *inode, sector_t iblock,
			 struct buffer_head *bh_result, int create)
{
	struct super_block *sb = inode->i_sb;
	sector_t phys;
	__s64 err;

	err = fatx_bmap(inode, iblock, &phys);
	if (err)
		return err;
	if (phys) {
		map_bh(bh_result, sb, phys);
		return 0;
	}
	if (!create)
		return 0;
	if (iblock != FATX_I(inode)->mmu_private >> sb->s_blocksize_bits) {
		fatx_fs_panic(sb, "corrupted file size (i_pos %lld, %lld)",
			     FATX_I(inode)->i_pos, FATX_I(inode)->mmu_private);
		return -EIO;
	}
	if (!((unsigned long)iblock & (FATX_SB(sb)->sec_per_clus - 1))) {
		PRINTK("FATX: fatx_get_block -> fatx_add_cluster 0x%08lx\n",
			(unsigned long)iblock);
		err = fatx_add_cluster(inode);
		if (err)
			return err;
	}
	FATX_I(inode)->mmu_private += sb->s_blocksize;
	err = fatx_bmap(inode, iblock, &phys);
	if (err)
		return err;
	if (!phys)
		BUG();
	set_buffer_new(bh_result);
	map_bh(bh_result, sb, phys);
	return 0;
}

static void fatx_write_failed(struct address_space *mapping, loff_t to)
{
	struct inode *inode = mapping->host;

	if (to > inode->i_size) {
		truncate_pagecache(inode, inode->i_size);
		fatx_truncate(inode);
	}
}

static int fatx_write_begin(struct file *file, struct address_space *mapping,
			    loff_t pos, unsigned int len,
			    struct folio **foliop, void **fsdata)
{
	int err;

	err = cont_write_begin(file, mapping, pos, len, foliop, fsdata,
			       fatx_get_block,
			       &FATX_I(mapping->host)->mmu_private);
	if (err < 0)
		fatx_write_failed(mapping, pos + len);
	return err;
}

static int fatx_write_end(struct file *file, struct address_space *mapping,
			  loff_t pos, unsigned int len, unsigned int copied,
			  struct folio *folio, void *fsdata)
{
	struct inode *inode = mapping->host;
	struct timespec64 now;
	int err;

	err = generic_write_end(file, mapping, pos, len, copied, folio, fsdata);
	if (err < len)
		fatx_write_failed(mapping, pos + len);
	if (err >= 0 && !(FATX_I(inode)->i_attrs & ATTR_ARCH)) {
		now = current_time(inode);
		inode_set_ctime_to_ts(inode, now);
		inode_set_mtime_to_ts(inode, now);
		FATX_I(inode)->i_attrs |= ATTR_ARCH;
		mark_inode_dirty(inode);
	}
	return err;
}

static int fatx_read_folio(struct file *file, struct folio *folio)
{
	return mpage_read_folio(folio, fatx_get_block);
}

static void fatx_readahead(struct readahead_control *rac)
{
	mpage_readahead(rac, fatx_get_block);
}

static int fatx_writepages(struct address_space *mapping,
			   struct writeback_control *wbc)
{
	return mpage_writepages(mapping, wbc, fatx_get_block);
}

static sector_t _fatx_bmap(struct address_space *mapping, sector_t block)
{
	return generic_block_bmap(mapping, block, fatx_get_block);
}

static const struct address_space_operations fatx_aops = {
	.read_folio	= fatx_read_folio,
	.readahead	= fatx_readahead,
	.writepages	= fatx_writepages,
	.write_begin	= fatx_write_begin,
	.write_end	= fatx_write_end,
	.bmap		= _fatx_bmap,
	.migrate_folio	= buffer_migrate_folio,
};

/*
 * New FAT inode stuff. We do the following:
 *	a) i_ino is constant and has nothing with on-disk location.
 *	b) FAT manages its own cache of directory entries.
 *	c) *This* cache is indexed by on-disk location.
 *	d) inode has an associated directory entry, all right, but
 *		it may be unhashed.
 *	e) currently entries are stored within struct inode. That should
 *		change.
 *	f) we deal with races in the following way:
 *		1. readdir() and lookup() do FAT-dir-cache lookup.
 *		2. rename() unhashes the F-d-c entry and rehashes it in
 *			a new place.
 *		3. unlink() and rmdir() unhash F-d-c entry.
 *		4. fatx_write_inode() checks whether the thing is unhashed.
 *			If it is we silently return. If it isn't we do bread(),
 *			check if the location is still valid and retry if it
 *			isn't. Otherwise we do changes.
 *		5. Spinlock is used to protect hash/unhash/location check/lookup
 *		6. fatx_clear_inode() unhashes the F-d-c entry.
 *		7. lookup() and readdir() do igrab() if they find a F-d-c entry
 *			and consider negative result as cache miss.
 */

static void fatx_hash_init(struct super_block *sb)
{
	struct fatx_sb_info *sbi = FATX_SB(sb);
	int i;

	spin_lock_init(&sbi->inode_hash_lock);
	for (i = 0; i < FAT_HASH_SIZE; i++)
		INIT_HLIST_HEAD(&sbi->inode_hashtable[i]);
}

static inline unsigned long fatx_hash(struct super_block *sb, loff_t i_pos)
{
	unsigned long tmp = (unsigned long)i_pos | (unsigned long) sb;
	tmp = tmp + (tmp >> FAT_HASH_BITS) + (tmp >> FAT_HASH_BITS * 2);
	return tmp & FAT_HASH_MASK;
}

void fatx_attach(struct inode *inode, loff_t i_pos)
{
	struct super_block *sb = inode->i_sb;
	struct fatx_sb_info *sbi = FATX_SB(sb);

	spin_lock(&sbi->inode_hash_lock);
	FATX_I(inode)->i_pos = i_pos;
	hlist_add_head(&FATX_I(inode)->i_fatx_hash,
			sbi->inode_hashtable + fatx_hash(sb, i_pos));
	spin_unlock(&sbi->inode_hash_lock);
}

EXPORT_SYMBOL(fatx_attach);

void fatx_detach(struct inode *inode)
{
	struct fatx_sb_info *sbi = FATX_SB(inode->i_sb);
	spin_lock(&sbi->inode_hash_lock);
	FATX_I(inode)->i_pos = 0;
	hlist_del_init(&FATX_I(inode)->i_fatx_hash);
	spin_unlock(&sbi->inode_hash_lock);
}

EXPORT_SYMBOL(fatx_detach);

struct inode *fatx_iget(struct super_block *sb, loff_t i_pos)
{
	struct fatx_sb_info *sbi = FATX_SB(sb);
	struct hlist_head *head = sbi->inode_hashtable + fatx_hash(sb, i_pos);
	struct fatx_inode_info *i;
	struct inode *inode = NULL;

	spin_lock(&sbi->inode_hash_lock);
	hlist_for_each_entry(i, head, i_fatx_hash) {
		BUG_ON(i->vfs_inode.i_sb != sb);
		if (i->i_pos != i_pos)
			continue;
		inode = igrab(&i->vfs_inode);
		if (inode)
			break;
	}
	spin_unlock(&sbi->inode_hash_lock);
	return inode;
}

static int fatx_calc_dir_size(struct inode *inode)
{
	struct fatx_sb_info *sbi = FATX_SB(inode->i_sb);
	__s64 ret;
	int fclus, dclus;

	inode->i_size = 0;
	if (FATX_I(inode)->i_start == 0)
		return 0;

	ret = fatx_get_cluster(inode, FAT_ENT_EOF, &fclus, &dclus);
	if (ret < 0)
		return ret;
	inode->i_size = (fclus + 1) << sbi->cluster_bits;

	return 0;
}

/* doesn't deal with root inode */
static int fatx_fill_inode(struct inode *inode, struct fatx_dir_entry *de)
{
	struct fatx_sb_info *sbi = FATX_SB(inode->i_sb);
	struct timespec64 ts;
	int error;

	FATX_I(inode)->i_pos = 0;
	inode->i_uid = sbi->options.fs_uid;
	inode->i_gid = sbi->options.fs_gid;
	inode_inc_iversion(inode);
	inode->i_generation = (unsigned int)ktime_get_real_seconds();

	if ((de->attr & ATTR_DIR) && !IS_FREE(de)) {
		inode->i_generation &= ~1;
		inode->i_mode = FATX_MKMODE(de->attr, S_IRWXUGO & ~sbi->options.fs_dmask) | S_IFDIR;
		inode->i_op = sbi->dir_ops;
		inode->i_fop = &fatx_dir_operations;

		FATX_I(inode)->i_start = le32_to_cpu(de->start);
		FATX_I(inode)->i_logstart = FATX_I(inode)->i_start;
		error = fatx_calc_dir_size(inode);
		if (error < 0) {
			PRINTK("FATX: %s fatx_calc_dir_size failed\n", __FUNCTION__);
			return error;
		}
		FATX_I(inode)->mmu_private = inode->i_size;

		set_nlink(inode, fatx_subdirs(inode) + 2);
	} else { /* not a directory */
		inode->i_generation |= 1;
		inode->i_mode = FATX_MKMODE(de->attr, S_IRWXUGO & ~sbi->options.fs_fmask) | S_IFREG;
		FATX_I(inode)->i_start = le32_to_cpu(de->start);
		FATX_I(inode)->i_logstart = FATX_I(inode)->i_start;
		inode->i_size = le32_to_cpu(de->size);
		inode->i_op = &fatx_file_inode_operations;
		inode->i_fop = &fatx_file_operations;
		inode->i_mapping->a_ops = &fatx_aops;
		FATX_I(inode)->mmu_private = inode->i_size;
	}
	FATX_I(inode)->i_attrs = de->attr & ATTR_UNUSED;
	/* this is as close to the truth as we can get ... */
	inode->i_blocks = ((inode->i_size + (sbi->cluster_size - 1))
			   & ~((loff_t)sbi->cluster_size - 1)) >> 9;
	ts.tv_sec = fatx_date_dos2unix(le16_to_cpu(de->time),
				       le16_to_cpu(de->date));
	ts.tv_nsec = 0;
	inode_set_mtime_to_ts(inode, ts);
	inode_set_atime_to_ts(inode, ts);
	inode_set_ctime_to_ts(inode, ts);
	return 0;
}

struct inode *fatx_build_inode(struct super_block *sb,
			struct fatx_dir_entry *de, loff_t i_pos)
{
	struct inode *inode;
	int err;

	inode = fatx_iget(sb, i_pos);
	if (inode)
		goto out;

	inode = new_inode(sb);
	if (!inode) {
		inode = ERR_PTR(-ENOMEM);
		goto out;
	}
	inode->i_ino = iunique(sb, FATX_ROOT_INO);
	inode_set_iversion(inode, 1);
	err = fatx_fill_inode(inode, de);
	if (err) {
		iput(inode);
		inode = ERR_PTR(err);
		goto out;
	}
	fatx_attach(inode, i_pos);
	insert_inode_hash(inode);
out:
	return inode;
}

EXPORT_SYMBOL(fatx_build_inode);

static void fatx_evict_inode(struct inode *inode)
{
	truncate_inode_pages_final(&inode->i_data);
	if (!inode->i_nlink) {
		inode->i_size = 0;
		fatx_truncate(inode);
	}
	invalidate_inode_buffers(inode);
	clear_inode(inode);
	fatx_cache_inval_inode(inode);
	fatx_detach(inode);
}

static void fatx_put_super(struct super_block *sb)
{
	struct fatx_sb_info *sbi = FATX_SB(sb);

	if (sbi->nls_io) {
		unload_nls(sbi->nls_io);
		sbi->nls_io = NULL;
	}

	sb->s_fs_info = NULL;
	kfree(sbi);
}

static struct kmem_cache *fatx_inode_cachep;

static struct inode *fatx_alloc_inode(struct super_block *sb)
{
	struct fatx_inode_info *ei;

	ei = kmem_cache_alloc(fatx_inode_cachep, GFP_KERNEL);
	if (!ei)
		return NULL;
	return &ei->vfs_inode;
}

static void fatx_destroy_inode(struct inode *inode)
{
	kmem_cache_free(fatx_inode_cachep, FATX_I(inode));
}

static void init_once(void *foo)
{
	struct fatx_inode_info *ei = (struct fatx_inode_info *)foo;

	spin_lock_init(&ei->cache_lru_lock);
	ei->nr_caches = 0;
	ei->cache_valid_id = FAT_CACHE_VALID + 1;
	INIT_LIST_HEAD(&ei->cache_lru);
	INIT_HLIST_NODE(&ei->i_fatx_hash);
	inode_init_once(&ei->vfs_inode);
}

static int __init fatx_init_inodecache(void)
{
	fatx_inode_cachep = kmem_cache_create("fatx_inode_cache",
					     sizeof(struct fatx_inode_info),
					     0, (SLAB_RECLAIM_ACCOUNT |
						 SLAB_ACCOUNT),
					     init_once);
	if (fatx_inode_cachep == NULL)
		return -ENOMEM;
	return 0;
}

static void __exit fatx_destroy_inodecache(void)
{
	rcu_barrier();
	kmem_cache_destroy(fatx_inode_cachep);
}

static int fatx_statfs(struct dentry *dentry, struct kstatfs *buf)
{
	struct super_block *sb = dentry->d_sb;
	struct fatx_sb_info *sbi = FATX_SB(sb);

	/* If the count of free cluster is still unknown, counts it here. */
	if (sbi->free_clusters == -1) {
		__s64 err = fatx_count_free_clusters(sb);
		if (err)
			return err;
	}

	buf->f_type = sb->s_magic;
	buf->f_bsize = sbi->cluster_size;
	buf->f_blocks = sbi->max_cluster - FAT_START_ENT;
	buf->f_bfree = sbi->free_clusters;
	buf->f_bavail = sbi->free_clusters;
	buf->f_namelen = FATX_NAME;
	buf->f_fsid = u64_to_fsid(huge_encode_dev(sb->s_bdev->bd_dev));

	return 0;
}

static int __fatx_write_inode(struct inode *inode, int wait)
{
	struct super_block *sb = inode->i_sb;
	struct fatx_sb_info *sbi = FATX_SB(sb);
	struct buffer_head *bh;
	struct fatx_dir_entry *raw_entry;
	loff_t i_pos;
	int err = 0;

retry:
	i_pos = FATX_I(inode)->i_pos;
	if (inode->i_ino == FATX_ROOT_INO || !i_pos)
		return 0;

	bh = sb_bread(sb, i_pos >> sbi->dir_per_block_bits);
	if (!bh) {
		printk(KERN_ERR "FATX: unable to read inode block for updating (i_pos %lld)\n",
		       i_pos);
		return -EIO;
	}
	spin_lock(&sbi->inode_hash_lock);
	if (i_pos != FATX_I(inode)->i_pos) {
		spin_unlock(&sbi->inode_hash_lock);
		brelse(bh);
		goto retry;
	}

	raw_entry = &((struct fatx_dir_entry *)bh->b_data)
	    [i_pos & (sbi->dir_per_block - 1)];
	if (S_ISDIR(inode->i_mode))
		raw_entry->size = 0;
	else
		raw_entry->size = cpu_to_le32(inode->i_size);
	raw_entry->attr = fatx_attr(inode);
	raw_entry->start = cpu_to_le32(FATX_I(inode)->i_logstart);
	fatx_date_unix2dos(inode_get_mtime_sec(inode), &raw_entry->time,
			   &raw_entry->date);

	spin_unlock(&sbi->inode_hash_lock);
	mark_buffer_dirty(bh);
	if (wait)
		err = sync_dirty_buffer(bh);
	brelse(bh);
	return err;
}

static int fatx_write_inode(struct inode *inode, struct writeback_control *wbc)
{
	return __fatx_write_inode(inode, wbc->sync_mode == WB_SYNC_ALL);
}

int fatx_sync_inode(struct inode *inode)
{
	return __fatx_write_inode(inode, 1);
}

EXPORT_SYMBOL(fatx_sync_inode);

static int fatx_show_options(struct seq_file *m, struct dentry *root);

static const struct super_operations fatx_sops = {
	.alloc_inode	= fatx_alloc_inode,
	.show_options	= fatx_show_options,
	.destroy_inode	= fatx_destroy_inode,
	.evict_inode	= fatx_evict_inode,
	.write_inode	= fatx_write_inode,
	.put_super	= fatx_put_super,
	.statfs		= fatx_statfs,
};

enum {
	Opt_uid,
	Opt_gid,
	Opt_umask,
	Opt_dmask,
	Opt_fmask,
	Opt_quiet,
};

static const struct fs_parameter_spec fatx_fs_parameters[] = {
	fsparam_uid	("uid",		Opt_uid),
	fsparam_gid	("gid",		Opt_gid),
	fsparam_u32oct	("umask",	Opt_umask),
	fsparam_u32oct	("dmask",	Opt_dmask),
	fsparam_u32oct	("fmask",	Opt_fmask),
	fsparam_flag	("quiet",	Opt_quiet),
	{}
};

static int fatx_parse_param(struct fs_context *fc, struct fs_parameter *param)
{
	struct fatx_mount_options *opts = fc->fs_private;
	struct fs_parse_result result;
	int opt;

	opt = fs_parse(fc, fatx_fs_parameters, param, &result);
	if (opt < 0)
		return opt;

	switch (opt) {
	case Opt_uid:
		opts->fs_uid = result.uid;
		break;
	case Opt_gid:
		opts->fs_gid = result.gid;
		break;
	case Opt_umask:
		opts->fs_fmask = opts->fs_dmask = result.uint_32;
		break;
	case Opt_dmask:
		opts->fs_dmask = result.uint_32;
		break;
	case Opt_fmask:
		opts->fs_fmask = result.uint_32;
		break;
	case Opt_quiet:
		opts->quiet = 1;
		break;
	default:
		return -EINVAL;
	}

	return 0;
}

static int fatx_show_options(struct seq_file *m, struct dentry *root)
{
	struct fatx_sb_info *sbi = FATX_SB(root->d_sb);
	struct fatx_mount_options *opts = &sbi->options;

	if (!uid_eq(opts->fs_uid, GLOBAL_ROOT_UID))
		seq_printf(m, ",uid=%u", from_kuid_munged(&init_user_ns, opts->fs_uid));
	if (!gid_eq(opts->fs_gid, GLOBAL_ROOT_GID))
		seq_printf(m, ",gid=%u", from_kgid_munged(&init_user_ns, opts->fs_gid));
	seq_printf(m, ",fmask=%04o", opts->fs_fmask);
	seq_printf(m, ",dmask=%04o", opts->fs_dmask);
	if (opts->quiet)
		seq_puts(m, ",quiet");
	return 0;
}

static int fatx_read_root(struct inode *inode)
{
	struct super_block *sb = inode->i_sb;
	struct fatx_sb_info *sbi = FATX_SB(sb);
	struct timespec64 ts = { };
	int error;

	FATX_I(inode)->i_pos = 0;
	inode->i_uid = sbi->options.fs_uid;
	inode->i_gid = sbi->options.fs_gid;
	inode_set_iversion(inode, 1);
	inode->i_generation = 0;
	inode->i_mode = (S_IRWXUGO & ~sbi->options.fs_dmask) | S_IFDIR;
	inode->i_op = sbi->dir_ops;
	inode->i_fop = &fatx_dir_operations;
	FATX_I(inode)->i_start = 0;
	error = fatx_calc_dir_size(inode);
	if (error < 0)
		return error;
	inode->i_size = sbi->dir_entries * sizeof(struct fatx_dir_entry);
	inode->i_blocks = ((inode->i_size + (sbi->cluster_size - 1)) &
			   ~((loff_t)sbi->cluster_size - 1)) >> 9;
	FATX_I(inode)->i_logstart = 0;
	FATX_I(inode)->mmu_private = inode->i_size;
	FATX_I(inode)->i_attrs = ATTR_NONE;
	inode_set_mtime_to_ts(inode, ts);
	inode_set_atime_to_ts(inode, ts);
	inode_set_ctime_to_ts(inode, ts);
	set_nlink(inode, fatx_subdirs(inode) + 2);

	return 0;
}

static void fatx_default_options(struct fatx_mount_options *opts)
{
	opts->fs_uid = current_fsuid();
	opts->fs_gid = current_fsgid();
	opts->fs_fmask = opts->fs_dmask = current_umask();
	opts->quiet = 0;
}

/*
 * Read the super block of an Xbox FATX filesystem.
 */
static int fatx_fill_super(struct super_block *sb, struct fs_context *fc)
{
	struct inode *root_inode = NULL;
	struct buffer_head *bh;
	struct fatx_boot_sector *b;
	struct fatx_sb_info *sbi;
	u32 total_sectors;
	unsigned long cl_count, fatx_length;
	int error;

	sbi = kzalloc(sizeof(*sbi), GFP_KERNEL);
	if (!sbi)
		return -ENOMEM;
	sb->s_fs_info = sbi;
	if (fc->fs_private)
		sbi->options = *(struct fatx_mount_options *)fc->fs_private;
	else
		fatx_default_options(&sbi->options);

	sb->s_flags |= SB_NODIRATIME;
	sb->s_magic = FATX_SUPER_MAGIC;
	sb->s_op = &fatx_sops;
	sbi->dir_ops = &fatx_dir_inode_operations;

	error = -EIO;
	sb_min_blocksize(sb, 512);
	bh = sb_bread(sb, 0);
	if (!bh) {
		printk(KERN_ERR "FATX: unable to read boot sector\n");
		goto out_fail;
	}
	b = (struct fatx_boot_sector *)bh->b_data;
	if (b->magic != FATX_SUPER_MAGIC) {
		printk(KERN_ERR "FATX: bad magic in boot sector\n");
		brelse(bh);
		goto out_fail;
	}
	brelse(bh);

	sbi->sec_per_clus = CLUSTER_SIZE;
	sbi->cluster_size = sb->s_blocksize * sbi->sec_per_clus;
	sbi->cluster_bits = ffs(sbi->cluster_size) - 1;
	sbi->fatxs = 1;
	sbi->fatx_start = 8;
	sbi->root_cluster = 0;
	sbi->free_clusters = -1;
	sbi->prev_free = 0;

	total_sectors = bdev_nr_sectors(sb->s_bdev);
	cl_count = total_sectors / sbi->sec_per_clus;
	if (cl_count >= 0xfff4)
		sbi->fatx_bits = 32;
	else
		sbi->fatx_bits = 16;
	sb->s_maxbytes = 0xffffffff;

	fatx_length = cl_count * (sbi->fatx_bits >> 3);
	if (fatx_length % 4096)
		fatx_length = ((fatx_length / 4096) + 1) * 4096;
	sbi->fatx_length = fatx_length / 512;

	sbi->dir_per_block = sb->s_blocksize / sizeof(struct fatx_dir_entry);
	sbi->dir_per_block_bits = ffs(sbi->dir_per_block) - 1;
	sbi->dir_start = sbi->fatx_start + sbi->fatx_length;
	sbi->dir_entries = 256;
	sbi->data_start = sbi->dir_start + sbi->sec_per_clus;
	sbi->max_cluster = ((total_sectors - sbi->data_start) /
			    sbi->sec_per_clus) + FAT_START_ENT;

	fatx_hash_init(sb);
	fatx_ent_access_init(sb);

	error = -ENOMEM;
	root_inode = new_inode(sb);
	if (!root_inode)
		goto out_fail;
	root_inode->i_ino = FATX_ROOT_INO;
	error = fatx_read_root(root_inode);
	if (error < 0)
		goto out_fail;
	insert_inode_hash(root_inode);
	sb->s_root = d_make_root(root_inode);
	if (!sb->s_root) {
		root_inode = NULL;
		error = -ENOMEM;
		goto out_fail;
	}

	(void)fc;
	return 0;

out_fail:
	iput(root_inode);
	if (sbi->nls_io)
		unload_nls(sbi->nls_io);
	kfree(sbi);
	sb->s_fs_info = NULL;
	return error;
}

static int fatx_get_tree(struct fs_context *fc)
{
	return get_tree_bdev(fc, fatx_fill_super);
}

static void fatx_free_fc(struct fs_context *fc)
{
	kfree(fc->fs_private);
}

static const struct fs_context_operations fatx_context_ops = {
	.free		= fatx_free_fc,
	.parse_param	= fatx_parse_param,
	.get_tree	= fatx_get_tree,
};

static int fatx_init_fs_context(struct fs_context *fc)
{
	struct fatx_mount_options *opts;

	opts = kzalloc(sizeof(*opts), GFP_KERNEL);
	if (!opts)
		return -ENOMEM;
	opts->fs_uid = current_fsuid();
	opts->fs_gid = current_fsgid();
	opts->fs_fmask = opts->fs_dmask = current_umask();
	fc->fs_private = opts;
	fc->ops = &fatx_context_ops;
	return 0;
}

static struct file_system_type fatx_fs_type = {
	.owner		= THIS_MODULE,
	.name		= "fatx",
	.init_fs_context	= fatx_init_fs_context,
	.kill_sb	= kill_block_super,
	.fs_flags	= FS_REQUIRES_DEV,
};
MODULE_ALIAS_FS("fatx");

static int __init init_fatx_fs(void)
{
	int ret;

	ret = fatx_cache_init();
	if (ret < 0)
		return ret;
	ret = fatx_init_inodecache();
	if (ret < 0) {
		fatx_cache_destroy();
		return ret;
	}
	return register_filesystem(&fatx_fs_type);
}

static void __exit exit_fatx_fs(void)
{
	fatx_destroy_inodecache();
	fatx_cache_destroy();
	unregister_filesystem(&fatx_fs_type);
}

module_init(init_fatx_fs)
module_exit(exit_fatx_fs)

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("FATX filesystem support");
module_param(fatx_debug, uint, 0644);
MODULE_PARM_DESC(fatx_debug, "turn on FATX debugging output");
