# Exercises every RV32I instruction. Python verification checks semantics;
# x10 is set to 1 only after every path exercised by this program succeeds.
        lui   x1, 0x1
        auipc x2, 0
        addi  x3, x0, 10
        slti  x4, x3, 11
        sltiu x5, x0, -1
        xori  x6, x0, -1
        ori   x7, x0, 0x55
        andi  x8, x7, 0x0f
        slli  x9, x3, 2
        srli  x11, x6, 28
        srai  x12, x6, 28

        add   x13, x3, x4
        sub   x14, x3, x4
        sll   x15, x4, x3
        slt   x16, x6, x0
        sltu  x17, x6, x0
        xor   x18, x7, x8
        srl   x19, x6, x8
        sra   x20, x6, x8
        or    x21, x7, x8
        and   x22, x7, x8

        addi  x1, x0, 0x400
        addi  x2, x0, -128
        sb    x2, 0(x1)
        lb    x23, 0(x1)
        lbu   x24, 0(x1)
        addi  x2, x0, -2
        sh    x2, 2(x1)
        lh    x25, 2(x1)
        lhu   x26, 2(x1)
        addi  x2, x0, 0x123
        sw    x2, 4(x1)
        lw    x27, 4(x1)

        beq   x23, x23, beq_ok
        j     fail
beq_ok: bne   x23, x24, bne_ok
        j     fail
bne_ok: blt   x23, x0, blt_ok
        j     fail
blt_ok: bge   x0, x23, bge_ok
        j     fail
bge_ok: bltu  x0, x24, bltu_ok
        j     fail
bltu_ok: bgeu x24, x0, bgeu_ok
        j     fail
bgeu_ok:
        jal   ra, jump_target
        j     jump_returned
jump_target:
        addi  x28, x0, 7
        jalr  x0, 0(ra)
jump_returned:
        fence
        fence.i
        addi  a0, x0, 1
        ecall

fail:
        addi a0, x0, 0
        ebreak
