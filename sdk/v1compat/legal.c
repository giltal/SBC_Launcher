/* A licence that must go along with the program: the text itself is in the app. LEGAL: the file, NOTICE: a line before it. */
__asm__(".pushsection .rodata.legal,\"aR\",%progbits\n.ascii \"" NOTICE "\\n\"\n.incbin \"" LEGAL "\"\n.byte 0\n.popsection\n");
