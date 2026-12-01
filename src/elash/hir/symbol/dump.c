#include <elash/hir/symbol/dump.h>
#include <elash/hir/symbol.h>

void el_dump_symbol(ElHirSymbol* symbol, ElWriter out) {
    if (el_sv_is_null(symbol->name)) {
        return el_writef(out, "#%u", symbol->id);
    }
    el_writef(out, EL_SV_FMT"#%u", EL_SV_FARG(symbol->name), symbol->id);
}
