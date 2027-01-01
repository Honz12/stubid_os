#pragma once
#include <stdint.h>
#include <stddef.h>

typedef enum { TASK_READY, TASK_RUNNING, TASK_BLOCKED, TASK_DEAD } task_state_t;

typedef struct task {
	uint64_t rsp;          // saved kernel stack pointer
	uint64_t cr3;          // address space root; same for kernel threads
	int pid;
	task_state_t state;
	struct task *next;     // circular run queue
	uint8_t *stack_base;   // for kfree later
} task_t;

void tasking_init(void);
task_t *task_create(void (*entry)(void));
void yield(void);
void task_exit(void);
