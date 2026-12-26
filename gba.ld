ENTRY(_start)
MEMORY {
    ROM (rx) : ORIGIN = 0x08000000, LENGTH = 32M
    EWRAM (rw) : ORIGIN = 0x02000000, LENGTH = 256K
    IWRAM (rw) : ORIGIN = 0x03000000, LENGTH = 30K
}
SECTIONS {
    .text : {
        KEEP(*(.gba_header))
        KEEP(*(.text.startup))
        *(.text*)
        KEEP(*(.save_type))
        *(.rodata*)
        . = ALIGN(4);
    } > ROM
    /* Keep the linker-generated relocation section out of the overlay chain. */
    .rel.dyn : { *(.rel.iplt) } > ROM
    .iwram : {
        . = ALIGN(4);
        _siwram = .;
        *(.iwram*)
        . = ALIGN(4);
        _eiwram = .;
    } > IWRAM AT > ROM
    _liwram = LOADADDR(.iwram);
    _fast_code_src = _liwram + SIZEOF(.iwram);
    /* Foreground frame producers share code and working data. IRQ code and
       anything it or an asynchronous DMA can read stay outside this window. */
    OVERLAY ALIGN(4) : NOCROSSREFS AT (_fast_code_src) {
        .fast_field { *(.fast_field*) . = ALIGN(4); }
        .fast_sequence { *(.fast_sequence*) . = ALIGN(4); }
        .fast_recorded { *(.fast_recorded*) . = ALIGN(4); }
        .fast_lavos { *(.fast_lavos*) . = ALIGN(4); }
        .fast_stage { *(.fast_stage*) . = ALIGN(4); }
        .fast_epoch { *(.fast_epoch*) . = ALIGN(4); }
        .fast_ending { *(.fast_ending*) . = ALIGN(4); }
        .fast_portal { *(.fast_portal*) . = ALIGN(4); }
    } > IWRAM
    _fast_code = ADDR(.fast_field);
    /* Empty banks are omitted in test cartridges. Advance by image size
       so the next ROM section still has a load address in the cartridge. */
    _field_code_src = _fast_code_src;
    _field_code_size = SIZEOF(.fast_field);
    _sequence_code_src = _field_code_src + _field_code_size;
    _sequence_code_size = SIZEOF(.fast_sequence);
    _recorded_code_src = _sequence_code_src + _sequence_code_size;
    _recorded_code_size = SIZEOF(.fast_recorded);
    _lavos_code_src = _recorded_code_src + _recorded_code_size;
    _lavos_code_size = SIZEOF(.fast_lavos);
    _stage_code_src = _lavos_code_src + _lavos_code_size;
    _stage_code_size = SIZEOF(.fast_stage);
    _epoch_code_src = _stage_code_src + _stage_code_size;
    _epoch_code_size = SIZEOF(.fast_epoch);
    _ending_code_src = _epoch_code_src + _epoch_code_size;
    _ending_code_size = SIZEOF(.fast_ending);
    _portal_code_src = _ending_code_src + _ending_code_size;
    _portal_code_size = SIZEOF(.fast_portal);
    /* The work bank survives renderer-bank changes. Battle logic, scene
       expansion and field-loan setup run synchronously; IRQ and DMA never read it. */
    _work_code_src = _portal_code_src + _portal_code_size;
    OVERLAY ALIGN(4) : NOCROSSREFS AT (_work_code_src) {
        .work_storage { *(.work_storage*) . = ALIGN(4); }
        .work_battle { *(.work_battle*) . = ALIGN(4); }
        .work_render { *(.work_render*) . = ALIGN(4); }
        .work_wave { *(.work_wave*) . = ALIGN(4); }
        .work_epoch { *(.work_epoch*) . = ALIGN(4); }
        .work_window { *(.work_window*) . = ALIGN(4); }
        .work_mask { *(.work_mask*) . = ALIGN(4); }
    } > IWRAM
    _work_code = ADDR(.work_storage);
    _storage_code_src = _work_code_src;
    _storage_code_size = SIZEOF(.work_storage);
    _battle_code_src = _storage_code_src + _storage_code_size;
    _battle_code_size = SIZEOF(.work_battle);
    _render_code_src = _battle_code_src + _battle_code_size;
    _render_code_size = SIZEOF(.work_render);
    _wave_code_src = _render_code_src + _render_code_size;
    _wave_code_size = SIZEOF(.work_wave);
    _epoch_work_src = _wave_code_src + _wave_code_size;
    _epoch_work_size = SIZEOF(.work_epoch);
    _window_code_src = _epoch_work_src + _epoch_work_size;
    _window_code_size = SIZEOF(.work_window);
    _mask_code_src = _window_code_src + _window_code_size;
    _mask_code_size = SIZEOF(.work_mask);
    _iwram_used = . - ORIGIN(IWRAM);
    /* A movie replaces everything in IWRAM below the stack; movie_player.c
       copies its code in and src/movie/theater.c restarts the game afterwards. */
    _movie_code_src = _mask_code_src + _mask_code_size;
    OVERLAY ORIGIN(IWRAM) : NOCROSSREFS AT (_movie_code_src) {
        .movie_fast { *(.movie_fast*) . = ALIGN(4); }
    } > IWRAM
    _movie_code = ADDR(.movie_fast);
    _movie_code_size = SIZEOF(.movie_fast);
    .mailbox (NOLOAD) : {
        KEEP(*(.mailbox))
        . = ALIGN(4);
        /* Neither a movie nor the startup code writes this. */
        *(.restart_record)
        . = ALIGN(4);
    } > EWRAM
    _movie_ram = ADDR(.mailbox) + SIZEOF(.mailbox);
    .data : AT (_movie_code_src + _movie_code_size) {
        . = ALIGN(4);
        _sdata = .;
        *(.data*)
        . = ALIGN(4);
        _edata = .;
    } > EWRAM
    _sidata = LOADADDR(.data);
    .bss (NOLOAD) : {
        . = ALIGN(4);
        _sbss = .;
        *(.bss*) *(COMMON)
        . = ALIGN(4);
        _ebss = .;
    } > EWRAM
    _ewram_used = _ebss - ORIGIN(EWRAM);
    /* A movie's pictures and tables lie over the game's data. */
    .movie_ram _movie_ram (NOLOAD) : { *(.movie_ram*) }
    _movie_ram_end = _movie_ram + SIZEOF(.movie_ram);
    _rom_end = LOADADDR(.data) + SIZEOF(.data);
    ASSERT(_ewram_used <= 256K, "EWRAM overflow")
    ASSERT(_movie_ram_end <= ORIGIN(EWRAM) + 256K, "Movie EWRAM overflow")
    ASSERT(_movie_code_size <= 30K, "Movie IWRAM overflow or stack overlap")
    ASSERT(_iwram_used <= 30K, "IWRAM overflow or stack overlap")
    ASSERT(_rom_end - ORIGIN(ROM) <= 32M, "Cartridge exceeds GBA ROM limit")
    /DISCARD/ : { *(.comment) *(.ARM.exidx*) *(.ARM.extab*) }
}

