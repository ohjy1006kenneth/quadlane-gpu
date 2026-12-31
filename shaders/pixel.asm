; Colors a pixel with a texture, darkened by the light.
;
; In:  r0 q, r1 u, r2 v, r3 light (r1-r3 are still multiplied by q)
.pixel

RCP r5, r0                ; undo the division by distance
MUL r1, r1, r5            ; u
MUL r2, r2, r5            ; v
MUL r3, r3, r5            ; light
TEX r6, r1, r2            ; r6, r7, r8 = red, green, blue
MUL r6, r6, r3
MUL r7, r7, r3
MUL r8, r8, r3
OUT.0.end r6, r7, r8
