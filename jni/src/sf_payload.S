// The shared library is embedded as data; the launcher has no payload DT_NEEDED entry.
.section .rodata.surface_lab_payload,"a",%progbits
.balign 16
.global AYCPU_PayloadStart
.global AYCPU_PayloadEnd
.hidden AYCPU_PayloadStart
.hidden AYCPU_PayloadEnd
.type AYCPU_PayloadStart, %object
AYCPU_PayloadStart:
.incbin "dist/arm64-v8a/libsurface_lab.so"
AYCPU_PayloadEnd:
.size AYCPU_PayloadStart, AYCPU_PayloadEnd - AYCPU_PayloadStart
.section .note.GNU-stack,"",%progbits
