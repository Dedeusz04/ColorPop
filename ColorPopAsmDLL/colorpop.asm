; colorpop.asm 
OPTION CASEMAP:NONE

.data
ALIGN 16
const_255   DD 255, 255, 255, 255

.code

PUBLIC DllMain
PUBLIC processImage

DllMain PROC
    mov eax, 1
    ret
DllMain ENDP

processImage PROC
    ; Parametry x64 calling convention:
    ; rcx = input buffer
    ; rdx = output buffer
    ; r8d = width
    ; r9d = height
    ; [rsp+40] = channels (4 dla BGRA)
    ; [rsp+48] = color array [B,G,R]
    ; [rsp+56] = tolerance
    ; [rsp+64] = brightnessOffset
    
    push  rbx
    push  rsi
    push  rdi
    push  r12
    push  r14
    sub   rsp, 32
    
    ; Parametry shadow space: [rsp+32+40] = [rsp+72]
    
    mov   r11, [rsp+72+48]       ; color array (+120)
    mov   ebx, [rsp+72+56]       ; tolerance (+128)
    mov   r10d, [rsp+72+64]      ; brightnessOffset (+136)
    
    ; Zapisz input/output pointers bezpiecznie
    mov   rsi, rcx               ; input buffer
    mov   rdi, rdx               ; output buffer
    
    ; tolerance^2 → r14d
    mov   eax, ebx
    imul  eax, eax
    mov   r14d, eax
    
    ; Broadcast tolerance² do XMM15
    movd   xmm15, r14d
    pshufd xmm15, xmm15, 0
    
    ; Załaduj target color bezpiecznie (sprawdź czy r11 != NULL)
    test   r11, r11
    jz     error_exit
    
    ; XMM14 = [Bt, Bt, Bt, Bt]
    movzx  eax, byte ptr [r11]
    movd   xmm14, eax
    pshufd xmm14, xmm14, 0
    
    ; XMM13 = [Gt, Gt, Gt, Gt]
    movzx  eax, byte ptr [r11+4]
    movd   xmm13, eax
    pshufd xmm13, xmm13, 0
    
    ; XMM12 = [Rt, Rt, Rt, Rt]
    movzx  eax, byte ptr [r11+8]
    movd   xmm12, eax
    pshufd xmm12, xmm12, 0
    
    ; Wagi grayscale
    mov    eax, 114
    movd   xmm11, eax
    pshufd xmm11, xmm11, 0
    
    mov    eax, 587
    movd   xmm10, eax
    pshufd xmm10, xmm10, 0
    
    mov    eax, 299
    movd   xmm9, eax
    pshufd xmm9, xmm9, 0
    
    ; Stałe
    movdqa xmm8, xmmword ptr [const_255]
    
    ; Oblicz total pixels
    mov   eax, r8d
    imul  eax, r9d
    mov   r12d, eax
    
    ; Sprawdź czy są jakieś piksele
    test  r12d, r12d
    jz    pixel_done
    
    xor   ecx, ecx
    
pixel_loop:
    ; Sprawdź pozostałe piksele
    mov   eax, r12d
    sub   eax, ecx
    cmp   eax, 4
    jl    handle_remaining
    
    ; WCZYTAJ 4 PIKSELE BGRA
    movdqu xmm0, xmmword ptr [rsi]
    
    ; EKSTRAKTUJ KANAŁY 
    movdqa xmm1, xmm0
    pand   xmm1, xmm8             ; B
    
    movdqa xmm2, xmm0
    psrld  xmm2, 8
    pand   xmm2, xmm8             ; G
    
    movdqa xmm3, xmm0
    psrld  xmm3, 16
    pand   xmm3, xmm8             ; R
    
    movdqa xmm7, xmm0
    psrld  xmm7, 24               ; A
    
    ; OBLICZ ODLEGŁOŚĆ
    movdqa xmm4, xmm1
    psubd  xmm4, xmm14
    pmulld xmm4, xmm4
    
    movdqa xmm5, xmm2
    psubd  xmm5, xmm13
    pmulld xmm5, xmm5
    paddd  xmm4, xmm5
    
    movdqa xmm5, xmm3
    psubd  xmm5, xmm12
    pmulld xmm5, xmm5
    paddd  xmm4, xmm5             ; XMM4 = dist²
    
    ; PORÓWNAJ 
    movdqa xmm6, xmm4
    pcmpgtd xmm6, xmm15           ; 0xFFFFFFFF gdzie grayscale
    
    ;GRAYSCALE
    movdqa xmm4, xmm1
    pmulld xmm4, xmm11
    
    movdqa xmm5, xmm2
    pmulld xmm5, xmm10
    paddd  xmm4, xmm5
    
    movdqa xmm5, xmm3
    pmulld xmm5, xmm9
    paddd  xmm4, xmm5
    
    psrld  xmm4, 10               ; gray
    
    ;BRIGHTNESS OFFSET
    movd   xmm5, r10d
    pshufd xmm5, xmm5, 0
    paddd  xmm4, xmm5
    
    ; Ogranicz 0-255
    pxor   xmm5, xmm5
    pmaxsd xmm4, xmm5
    pminud xmm4, xmm8
    
    ;WYBIERZ KOLOR/GRAYSCALE
    ; B
    movdqa xmm5, xmm6
    pand   xmm5, xmm4
    movdqa xmm0, xmm6
    pandn  xmm0, xmm1
    por    xmm0, xmm5
    
    ; G
    movdqa xmm5, xmm6
    pand   xmm5, xmm4
    movdqa xmm1, xmm6
    pandn  xmm1, xmm2
    por    xmm1, xmm5
    
    ; R
    movdqa xmm5, xmm6
    pand   xmm5, xmm4
    movdqa xmm2, xmm6
    pandn  xmm2, xmm3
    por    xmm2, xmm5
    
    ;ZAPAKUJ BGRA
    pslld  xmm1, 8
    por    xmm0, xmm1
    
    pslld  xmm2, 16
    por    xmm0, xmm2
    
    pslld  xmm7, 24
    por    xmm0, xmm7
    
    ;ZAPISZ
    movdqu xmmword ptr [rdi], xmm0
    
    add   rsi, 16
    add   rdi, 16
    add   ecx, 4
    jmp   pixel_loop
    
handle_remaining:
    cmp   ecx, r12d
    jge   pixel_done
    
    ; Pojedynczy piksel
    movd   xmm0, dword ptr [rsi]
    
    movdqa xmm1, xmm0
    pand   xmm1, xmm8
    
    movdqa xmm2, xmm0
    psrld  xmm2, 8
    pand   xmm2, xmm8
    
    movdqa xmm3, xmm0
    psrld  xmm3, 16
    pand   xmm3, xmm8
    
    movdqa xmm7, xmm0
    psrld  xmm7, 24
    
    ; Odległość
    movdqa xmm4, xmm1
    psubd  xmm4, xmm14
    pmulld xmm4, xmm4
    
    movdqa xmm5, xmm2
    psubd  xmm5, xmm13
    pmulld xmm5, xmm5
    paddd  xmm4, xmm5
    
    movdqa xmm5, xmm3
    psubd  xmm5, xmm12
    pmulld xmm5, xmm5
    paddd  xmm4, xmm5
    
    ; Porównaj
    movd   eax, xmm4
    cmp    eax, r14d
    jbe    rem_color
    
    ; Grayscale
    movdqa xmm4, xmm1
    pmulld xmm4, xmm11
    movdqa xmm5, xmm2
    pmulld xmm5, xmm10
    paddd  xmm4, xmm5
    movdqa xmm5, xmm3
    pmulld xmm5, xmm9
    paddd  xmm4, xmm5
    psrld  xmm4, 10
    
    ; Brightness
    movd   xmm5, r10d
    paddd  xmm4, xmm5
    
    pxor   xmm5, xmm5
    pmaxsd xmm4, xmm5
    pminud xmm4, xmm8
    
    movdqa xmm0, xmm4
    movdqa xmm1, xmm4
    movdqa xmm2, xmm4
    jmp    rem_pack
    
rem_color:
    movdqa xmm0, xmm1
    movdqa xmm1, xmm2
    movdqa xmm2, xmm3
    
rem_pack:
    pslld  xmm1, 8
    por    xmm0, xmm1
    pslld  xmm2, 16
    por    xmm0, xmm2
    pslld  xmm7, 24
    por    xmm0, xmm7
    
    movd   dword ptr [rdi], xmm0
    
    add   rsi, 4
    add   rdi, 4
    inc   ecx
    jmp   handle_remaining
    
pixel_done:
    add   rsp, 32
    pop   r14
    pop   r12
    pop   rdi
    pop   rsi
    pop   rbx
    ret
    
error_exit:
    ; Bezpieczne wyjście w przypadku błędu
    add   rsp, 32
    pop   r14
    pop   r12
    pop   rdi
    pop   rsi
    pop   rbx
    ret
    
processImage ENDP

END