// Le um modulo ELF (ET_DYN, AArch64) e monta a imagem na memoria. Sem libnx: testavel no PC.
#pragma once
#include <elf.h>
#include <cstdint>
#include <cstring>
#include <cstddef>
#include <string>

namespace gbm {

constexpr uint64_t kPage = 0x1000;
constexpr uint64_t kNone = ~0ull;  // funcao ausente (o offset 0 e valido)
struct Export { const char* name; void* addr; };
struct Range { uint64_t offset, size; uint32_t permission, reserved; };  // permissao: 1=R 3=RW 5=RX
struct Image {
    Range ranges[8];
    size_t count = 0;
    uint64_t size = 0, init = 0, initSize = 0, handle = kNone, start = kNone, stop = kNone;  // offsets na imagem
};

inline bool inside(uint64_t off, uint64_t len, uint64_t total) { return off <= total && len <= total - off; }

// tamanho da imagem (arredondado a pagina); 0 = arquivo invalido
inline uint64_t measure(const uint8_t* f, size_t n) {
    Elf64_Ehdr e;
    if (n < sizeof e) return 0;
    memcpy(&e, f, sizeof e);
    if (memcmp(e.e_ident, ELFMAG, SELFMAG) || e.e_ident[EI_CLASS] != ELFCLASS64 || e.e_type != ET_DYN || e.e_machine != EM_AARCH64 ||
        e.e_phentsize != sizeof(Elf64_Phdr) || !inside(e.e_phoff, uint64_t(e.e_phnum) * sizeof(Elf64_Phdr), n))
        return 0;
    uint64_t top = 0;
    for (unsigned i = 0; i < e.e_phnum; i++) {
        Elf64_Phdr p;
        memcpy(&p, f + e.e_phoff + i * sizeof p, sizeof p);
        if (p.p_type == PT_TLS) return 0;
        if (p.p_type != PT_LOAD) continue;
        if (p.p_vaddr > 0x1000000 || p.p_memsz > 0x1000000 || p.p_filesz > p.p_memsz || !inside(p.p_offset, p.p_filesz, n)) return 0;
        if (p.p_vaddr + p.p_memsz > top) top = p.p_vaddr + p.p_memsz;
    }
    return (top + kPage - 1) & ~(kPage - 1);
}

// preenche dest (size = measure) como se estivesse no endereco base. "" = ok, senao o motivo
inline std::string load(const uint8_t* f, size_t n, uint8_t* dest, uint64_t base, const Export* ex, size_t nex, Image& img) {
    const uint64_t size = measure(f, n);
    if (!size) return "arquivo nao e um modulo AArch64 valido";
    img = Image();
    img.size = size;
    memset(dest, 0, size);
    Elf64_Ehdr e;
    memcpy(&e, f, sizeof e);
    uint64_t dynOff = 0, dynSize = 0, end = 0;
    for (unsigned i = 0; i < e.e_phnum; i++) {
        Elf64_Phdr p;
        memcpy(&p, f + e.e_phoff + i * sizeof p, sizeof p);
        if (p.p_type == PT_DYNAMIC) { dynOff = p.p_vaddr; dynSize = p.p_memsz; }
        if (p.p_type != PT_LOAD || !p.p_memsz) continue;
        if ((p.p_vaddr & (kPage - 1)) || p.p_vaddr < end) return "segmentos precisam comecar em pagina propria";
        if (img.count == 8) return "segmentos demais";
        const uint32_t perm = (p.p_flags & PF_X) ? ((p.p_flags & PF_W) ? 0 : 5) : (p.p_flags & PF_W) ? 3 : 1;
        if (!perm) return "segmento com escrita e execucao";
        memcpy(dest + p.p_vaddr, f + p.p_offset, p.p_filesz);
        end = (p.p_vaddr + p.p_memsz + kPage - 1) & ~(kPage - 1);
        img.ranges[img.count++] = {p.p_vaddr, end - p.p_vaddr, perm, 0};
    }
    if (!img.count || !dynSize || !inside(dynOff, dynSize, size)) return "modulo sem secao dinamica";

    uint64_t rela = 0, relaSize = 0, plt = 0, pltSize = 0;
    for (uint64_t i = 0; i + sizeof(Elf64_Dyn) <= dynSize; i += sizeof(Elf64_Dyn)) {
        Elf64_Dyn d;
        memcpy(&d, dest + dynOff + i, sizeof d);
        if (d.d_tag == DT_NULL) break;
        if (d.d_tag == DT_RELA) rela = d.d_un.d_ptr;
        if (d.d_tag == DT_RELASZ) relaSize = d.d_un.d_val;
        if (d.d_tag == DT_JMPREL) plt = d.d_un.d_ptr;
        if (d.d_tag == DT_PLTRELSZ) pltSize = d.d_un.d_val;
        if (d.d_tag == DT_INIT_ARRAY) img.init = d.d_un.d_ptr;
        if (d.d_tag == DT_INIT_ARRAYSZ) img.initSize = d.d_un.d_val;
        if (d.d_tag == DT_TEXTREL) return "modulo compilado sem -fPIC";
    }
    if (!inside(img.init, img.initSize, size)) return "init_array fora da imagem";

    // tabela de simbolos pelas secoes (da a quantidade)
    if (e.e_shentsize != sizeof(Elf64_Shdr) || !inside(e.e_shoff, uint64_t(e.e_shnum) * sizeof(Elf64_Shdr), n)) return "modulo sem cabecalhos de secao";
    Elf64_Shdr sym {}, str {};
    for (unsigned i = 0; i < e.e_shnum; i++) {
        Elf64_Shdr s;
        memcpy(&s, f + e.e_shoff + i * sizeof s, sizeof s);
        if (s.sh_type != SHT_DYNSYM || s.sh_link >= e.e_shnum) continue;
        sym = s;
        memcpy(&str, f + e.e_shoff + s.sh_link * sizeof str, sizeof str);
    }
    if (!sym.sh_size || !inside(sym.sh_offset, sym.sh_size, n) || !str.sh_size || !inside(str.sh_offset, str.sh_size, n) ||
        f[str.sh_offset + str.sh_size - 1])
        return "modulo sem simbolos";
    const uint64_t nsym = sym.sh_size / sizeof(Elf64_Sym);
    auto symbol = [&](uint64_t i, Elf64_Sym& s) -> const char* {
        memcpy(&s, f + sym.sh_offset + i * sizeof s, sizeof s);
        return s.st_name < str.sh_size ? reinterpret_cast<const char*>(f + str.sh_offset + s.st_name) : "";
    };
    auto apply = [&](uint64_t table, uint64_t bytes) -> std::string {
        if (!bytes) return "";
        if (!inside(table, bytes, size)) return "relocacoes fora da imagem";
        for (uint64_t i = 0; i + sizeof(Elf64_Rela) <= bytes; i += sizeof(Elf64_Rela)) {
            Elf64_Rela r;
            memcpy(&r, dest + table + i, sizeof r);
            const uint32_t type = ELF64_R_TYPE(r.r_info);
            if (type == R_AARCH64_NONE) continue;
            if (!inside(r.r_offset, 8, size)) return "relocacao fora da imagem";
            uint64_t value = 0;
            if (type == R_AARCH64_RELATIVE) value = base + r.r_addend;
            else if (type == R_AARCH64_ABS64 || type == R_AARCH64_GLOB_DAT || type == R_AARCH64_JUMP_SLOT) {
                const uint64_t idx = ELF64_R_SYM(r.r_info);
                if (idx >= nsym) return "simbolo invalido";
                Elf64_Sym s;
                const char* name = symbol(idx, s);
                if (s.st_shndx != SHN_UNDEF) value = base + s.st_value;
                else {
                    for (size_t k = 0; k < nex && !value; k++)
                        if (!strcmp(ex[k].name, name)) value = reinterpret_cast<uint64_t>(ex[k].addr);
                    if (!value && ELF64_ST_BIND(s.st_info) != STB_WEAK) return std::string("simbolo que o carregador nao tem: ") + name;
                }
                if (value) value += r.r_addend;
            } else return "tipo de relocacao nao suportado: " + std::to_string(type);
            memcpy(dest + r.r_offset, &value, 8);
        }
        return "";
    };
    std::string err = apply(rela, relaSize);
    if (err.empty()) err = apply(plt, pltSize);
    if (!err.empty()) return err;

    for (uint64_t i = 1; i < nsym; i++) {
        Elf64_Sym s;
        const char* name = symbol(i, s);
        if (s.st_shndx == SHN_UNDEF || s.st_value >= size) continue;
        if (!strcmp(name, "gb_module_handle")) img.handle = s.st_value;
        if (!strcmp(name, "gb_module_init")) img.start = s.st_value;
        if (!strcmp(name, "gb_module_exit")) img.stop = s.st_value;
    }
    return img.handle != kNone ? "" : "modulo sem gb_module_handle";
}

}  // namespace gbm
