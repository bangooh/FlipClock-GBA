@ globe projection tables, one per degree of latitude (tools/gen_proj.c)
    .section .rodata.proj, "a"
    .align 2
    .global proj_tab
proj_tab:
    .incbin "build/proj.bin"
