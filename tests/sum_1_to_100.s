# Sum integers from 1 through 100 using RV32I instructions.
        addi x1, x0, 1
        addi x2, x0, 100
        addi x3, x0, 0
loop:
        add  x3, x3, x1
        addi x1, x1, 1
        sltu x4, x2, x1
        beq  x4, x0, loop
        mv   a0, x3
        ebreak
