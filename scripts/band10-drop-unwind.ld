/* The Band 10 C module has no unwinder. The default CLI flags can emit one
 * exception-index section per function, even after ordinary section merging. */
SECTIONS
{
    /DISCARD/ : { *(.ARM.exidx .ARM.exidx.* .ARM.extab .ARM.extab.*) }
}
