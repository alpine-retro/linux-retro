/* SPDX-License-Identifier: GPL-2.0 */
#ifndef __SPARC_CTX_LIST_H
#define __SPARC_CTX_LIST_H

/* MMU context bookkeeping shared by the srmmu and sun4c implementations.
 * In 3.x this lived in asm/pgtable_32.h; it became private to srmmu.c when
 * sun4c was removed, so it is pulled back out here.
 */

#include <linux/mm_types.h>

#define NO_CONTEXT	-1

struct ctx_list {
	struct ctx_list *next;
	struct ctx_list *prev;
	unsigned int ctx_number;
	struct mm_struct *ctx_mm;
};

extern struct ctx_list *ctx_list_pool;
extern struct ctx_list ctx_free;
extern struct ctx_list ctx_used;

static inline void remove_from_ctx_list(struct ctx_list *entry)
{
	entry->next->prev = entry->prev;
	entry->prev->next = entry->next;
}

static inline void add_to_ctx_list(struct ctx_list *head, struct ctx_list *entry)
{
	entry->next = head;
	(entry->prev = head->prev)->next = entry;
	head->prev = entry;
}

void sparc_context_init(int numctx);

#define add_to_free_ctxlist(entry) add_to_ctx_list(&ctx_free, entry)
#define add_to_used_ctxlist(entry) add_to_ctx_list(&ctx_used, entry)

#endif /* __SPARC_CTX_LIST_H */
