#define _GNU_SOURCE
#include "loader.h"
#include <dlfcn.h>
#include <elf.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

static long stub_zero(void) { return 0; }

static struct { const char *name; void *target; } imports[64];
static size_t import_count;

void k115_import(const char *name, void *target) {
    if (import_count < sizeof(imports) / sizeof(imports[0])) {
        imports[import_count].name = name;
        imports[import_count].target = target;
        import_count++;
    }
}

static void *find_import(const char *name) {
    for (size_t i = 0; i < import_count; i++)
        if (!strcmp(imports[i].name, name))
            return imports[i].target;
    return dlsym(RTLD_DEFAULT, name);
}
static uint64_t zero_data[64];

int k115_load(const char *path) {
    int fd = open(path, O_RDONLY);
    struct stat st;
    if (fd < 0 || fstat(fd, &st) != 0) return -1;
    uint8_t *f = mmap(0, st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
    if (f == MAP_FAILED) return -1;
    Elf64_Ehdr *eh = (Elf64_Ehdr *)f;
    Elf64_Phdr *ph = (Elf64_Phdr *)(f + eh->e_phoff);
    uint64_t top = 0;
    for (int i = 0; i < eh->e_phnum; i++)
        if (ph[i].p_type == PT_LOAD && ph[i].p_vaddr + ph[i].p_memsz > top)
            top = ph[i].p_vaddr + ph[i].p_memsz;
    top = (top + 0xfff) & ~0xfffUL;
    if (mmap((void *)K115_BASE, top, PROT_READ | PROT_WRITE | PROT_EXEC,
             MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) == MAP_FAILED)
        return -1;
    Elf64_Dyn *dyn = 0;
    for (int i = 0; i < eh->e_phnum; i++) {
        if (ph[i].p_type == PT_LOAD)
            memcpy((void *)(K115_BASE + ph[i].p_vaddr), f + ph[i].p_offset, ph[i].p_filesz);
        if (ph[i].p_type == PT_DYNAMIC) dyn = (Elf64_Dyn *)(K115_BASE + ph[i].p_vaddr);
    }
    if (!dyn) return -1;
    Elf64_Sym *sym = 0; const char *str = 0;
    Elf64_Rela *rela = 0, *jmp = 0; size_t nrela = 0, njmp = 0;
    for (; dyn->d_tag != DT_NULL; dyn++) {
        switch (dyn->d_tag) {
        case DT_SYMTAB: sym = (void *)(K115_BASE + dyn->d_un.d_ptr); break;
        case DT_STRTAB: str = (void *)(K115_BASE + dyn->d_un.d_ptr); break;
        case DT_RELA: rela = (void *)(K115_BASE + dyn->d_un.d_ptr); break;
        case DT_RELASZ: nrela = dyn->d_un.d_val / sizeof(Elf64_Rela); break;
        case DT_JMPREL: jmp = (void *)(K115_BASE + dyn->d_un.d_ptr); break;
        case DT_PLTRELSZ: njmp = dyn->d_un.d_val / sizeof(Elf64_Rela); break;
        }
    }
    for (int pass = 0; pass < 2; pass++) {
        Elf64_Rela *r = pass ? jmp : rela; size_t n = pass ? njmp : nrela;
        for (size_t i = 0; r && i < n; i++) {
            uint64_t *where = (uint64_t *)(K115_BASE + r[i].r_offset);
            uint32_t type = ELF64_R_TYPE(r[i].r_info);
            if (type == R_X86_64_RELATIVE) { *where = K115_BASE + r[i].r_addend; continue; }
            Elf64_Sym *s = &sym[ELF64_R_SYM(r[i].r_info)];
            const char *name = str + s->st_name;
            if (s->st_shndx != SHN_UNDEF) { *where = K115_BASE + s->st_value + r[i].r_addend; continue; }
            void *host = find_import(name);
            if (host && find_import(name) != dlsym(RTLD_DEFAULT, name))
                *where = (uint64_t)host;
            else if (ELF64_ST_TYPE(s->st_info) == STT_OBJECT || !strcmp(name, "__stack_chk_guard"))
                *where = (uint64_t)zero_data;
            else
                *where = (uint64_t)(host ? host : (void *)stub_zero);
        }
    }
    return 0;
}

void k115_patch_ret(uint64_t va) {
    static const uint8_t code[] = {0x31, 0xc0, 0xc3};
    memcpy((void *)va, code, sizeof(code));
}

void k115_patch_jump(uint64_t va, void *target) {
    uint8_t code[12] = {0x48, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xe0};
    memcpy(code + 2, &target, 8);
    memcpy((void *)va, code, sizeof(code));
}
