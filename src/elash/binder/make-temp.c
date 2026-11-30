#include "binder-internals.h"

ElHirSymbol* _el_binder_make_temp(ElBinder* binder, ElHirType* type) {
    return el_hir_new_var_symbol(
        binder->arena,
        binder->sym_id_counter++,
        EL_SV_NULL,
        type
    );
}

ElHirDecl* _el_binder_make_temp_decl(
    ElBinder* binder,
    ElSourceSpan span,
    ElHirType* type,
    ElHirExpr* init,
    ElStorageClass scls
) {
    ElHirSymbol* temp = _el_binder_make_temp(binder, type);
    return el_hir_new_var_def(binder->arena, span, temp, init, scls);
}
