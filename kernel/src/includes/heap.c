#include <stdint.h>
#include "heap.h"

#define HEAP_LIMIT 0x200000UL
#define ALIGN16(x) (((x) + 15UL) & ~15UL)

typedef struct block {
	size_t size;
	int free; // 1 = free, 0 = used
	struct block *next;
} block_t;

extern uint8_t __bss_end;

static block_t *head;

static void coalesce(void) {
	block_t *b = head;
	while (b && b->next) {
		if (b->free && b->next->free) {
			b->size += sizeof(block_t) + b->next->size;
			b->next = b->next->next;
		} else {
			b = b->next;
		}
	}
}

void heap_init(void) {
	uintptr_t start = ALIGN16((uintptr_t)&__bss_end);
	uintptr_t end = HEAP_LIMIT;

	if (start + sizeof(block_t) >= end) {
		head = NULL;
		return;
	}

	head = (block_t *)start;
	head->size = end - start - sizeof(block_t);
	head->free = 1;
	head->next = NULL;
}

void *kmalloc(size_t size) {
	if (size == 0 || head == NULL) return NULL;

	size = ALIGN16(size);

	block_t *cur = head;
	while (cur) {
		if (cur->free && cur->size >= size) {
			/* split if remainder can hold a header + at least 16 bytes payload */
			size_t remaining = cur->size - size;
			if (remaining >= sizeof(block_t) + 16) {
				block_t *split = (block_t *)((uint8_t *)cur + sizeof(block_t) + size);
				split->size = remaining - sizeof(block_t);
				split->free = 1;
				split->next = cur->next;
				cur->next = split;
				cur->size = size;
			}
			cur->free = 0;
			return (uint8_t *)cur + sizeof(block_t);
		}
		cur = cur->next;
	}

	return NULL; /* out of memory */
}

void kfree(void *ptr) {
	if (ptr == NULL) return;

	block_t *b = (block_t *)((uint8_t *)ptr - sizeof(block_t));

	/* basic bounds sanity check */
	uintptr_t addr = (uintptr_t)b;
	if (addr < (uintptr_t)&__bss_end || addr >= HEAP_LIMIT) return;

	b->free = 1;
	coalesce();
}

