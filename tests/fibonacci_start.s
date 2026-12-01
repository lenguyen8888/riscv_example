.text
.globl _start
_start:
        addi a0, zero, 10
        jal ra, fibonacci
        ebreak
