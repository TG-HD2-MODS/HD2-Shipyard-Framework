    {
        extern void* mmap(void*, size_t, int, int, int, long);
        uint8_t* code = mmap(NULL, 0x1400000, 7, 0x22, -1, 0);
        uint64_t to = (uint64_t)(uintptr_t)Teleported;
        free(game);
        game = code;
        code[0x5A2BB0] = 0x48; code[0x5A2BB1] = 0xB8; memcpy(code + 0x5A2BB2, &to, 8); code[0x5A2BBA] = 0xFF; code[0x5A2BBB] = 0xE0; /* mov rax, to; jmp rax */
    }
