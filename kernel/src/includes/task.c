#include <heap.h>
#include <stdint.h>
#include <stddef.h>
#include "task.h"

extern void context_switch(uint64_t *old_rsp, uint64_t new_rsp);
extern void task_start(void);

static task_t *current = NULL;
static int next_pid = 0;

static inline uint64_t read_cr3(void) {
	uint64_t v;
	__asm__ volatile("mov %%cr3, %0" : "=r"(v));
	return v;
}

static void reap_dead(void) {
	if (!current) return;

	task_t *prev = current;
	task_t *t = current->next;
	while (t != current) {
		task_t *next = t->next;
		if (t->state == TASK_DEAD) {
			prev->next = next;
			if (t->stack_base) {
				kfree(t->stack_base);
			}
			kfree(t);
			t = next;
		} else {
			prev = t;
			t = next;
		}
	}
}

static task_t *pick_next_ready(void) {
	if (!current) return NULL;
	task_t *t = current->next;
	do {
		if (t && t->state == TASK_READY) return t;
		t = t ? t->next : NULL;
	} while (t && t != current);
	if (current->state == TASK_READY || current->state == TASK_RUNNING) return current;
	return NULL;
}

void tasking_init(void) {
	/* Wrap the current execution context as task 0 (bootstrap/idle). */
	task_t *t = kmalloc(sizeof(task_t));
	t->rsp = 0; /* saved on first switch-out */
	t->cr3 = read_cr3();
	t->pid = next_pid++;
	t->state = TASK_RUNNING;
	t->stack_base = NULL; /* boot stack, not heap-owned */
	t->next = t;
	current = t;
}

void task_exit(void) {
	if (current) current->state = TASK_DEAD;
	yield();
	for (;;) {
		__asm__ volatile("hlt");
	}
}

task_t *task_create(void (*entry)(void)) {
	if (!current) return NULL;

	task_t *t = kmalloc(sizeof(task_t));
	if (!t) return NULL;
	t->stack_base = kmalloc(16384);
	if (!t->stack_base) {
		kfree(t);
		return NULL;
	}

	t->cr3 = read_cr3();
	t->pid = next_pid++;
	t->state = TASK_READY;

	uint64_t *sp = (uint64_t *)(t->stack_base + 16384);

	/*
	 * Fake frame must match what context_switch pops:
	 *   rflags, r15, r14, r13, r12, rbx, rbp, ret
	 * task_start expects r12 = entry function pointer.
	 */
	*(--sp) = (uint64_t)task_start; /* ret -> task_start */
	*(--sp) = 0;                    /* rbp */
	*(--sp) = 0;                    /* rbx */
	*(--sp) = (uint64_t)entry;      /* r12 */
	*(--sp) = 0;                    /* r13 */
	*(--sp) = 0;                    /* r14 */
	*(--sp) = 0;                    /* r15 */
	*(--sp) = 0x202;                /* rflags (IF=1) */

	t->rsp = (uint64_t)sp;

	/* Insert into circular run queue after current. */
	t->next = current->next;
	current->next = t;
	return t;
}

void yield(void) {
	reap_dead();

	task_t *prev = current;
	task_t *next = pick_next_ready();
	if (!next || next == prev) return;
	if (prev->state == TASK_RUNNING) prev->state = TASK_READY;
	next->state = TASK_RUNNING;
	current = next;
	context_switch(&prev->rsp, next->rsp);
}
