; Moves one triangle corner onto the screen and works out its light.
;
; In:  r0-r2 position, r3-r5 normal, r6-r7 texture position (u, v)
;      c0-c15 camera matrix, last row already divided by the near distance
;      c16-c18 light direction, c19 minimum light
;      c20-c23 scale and offset that turn x and y into pixels
.vertex

DP3 r8,  r0, c0,  c3      ; x before division
DP3 r9,  r0, c4,  c7      ; y
DP3 r10, r0, c8,  c11     ; z
DP3 r11, r0, c12, c15     ; distance / near
RCP r11, r11              ; q
MUL r8,  r8,  r11
MUL r9,  r9,  r11
MUL r10, r10, r11         ; final depth
MAD r8,  r8,  c20, c21    ; to pixels
MAD r9,  r9,  c22, c23
DP3 r12, r3,  c16, 0      ; normal . light direction
MAX r12, r12, c19         ; minimum light
MUL r12, r12, r11
MUL r6,  r6,  r11
MUL r7,  r7,  r11
OUT.0 r8, r9, r10         ; x, y, z
OUT.1 r11, r6, r7         ; q, u, v
OUT.2.end r12, 0, 0       ; light
