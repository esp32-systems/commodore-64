;
;       6510 programs for the speed test. Each starts at a multiple of $400 from $2000, and never ends.
;
        * = $2000
ordinary:                                       ; (zp),Y, calls, adding, branches
        lda #$00
        sta $20
        sta $22
        lda #$40
        sta $21
        lda #$50
        sta $23
-       ldy #0
_l1     lda ($20),y
        clc
        adc $24
        sta ($22),y
        sta $24
        jsr add
        iny
        bne _l1
        lda $21
        eor #1
        sta $21
        jmp -
add:    ldx $25
        inx
        stx $25
        cpx #$80
        bcc +
        inc $26
+       rts

        .align $400
banks:  sei                                     ; Changing what $01 has there
-       ldx #$34
        stx $01
        lda $A000,y
        ldx #$37
        stx $01
        adc $A000,y
        ldx #$34
        stx $01
        sta $6000,y
        iny
        jmp -

        .align $400
rom:    lda #$37                                ; 8K of ROM with no loops, that jumps to itself
        sta $01
        jmp $A000
