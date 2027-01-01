.code64
.global context_switch
.global task_start
.extern task_exit

# void context_switch(uint64_t *old_rsp, uint64_t new_rsp)
# rdi = &old->rsp, rsi = new->rsp
context_switch:
	push %rbp
	push %rbx
	push %r12
	push %r13
	push %r14
	push %r15
	pushfq

	mov %rsp, (%rdi)
	mov %rsi, %rsp

	popfq
	pop %r15
	pop %r14
	pop %r13
	pop %r12
	pop %rbx
	pop %rbp
	ret

# Fresh tasks "return" here from context_switch.
# r12 = entry function pointer (set in the fake frame).
task_start:
	sti
	call *%r12
	call task_exit
1:
	hlt
	jmp 1b
