#include "binder-internals.h"

CasePatterns _el_bind_case_patterns(ElBinder* binder, ElSourceSpan span, ElAstVarDef* decl) {
    ElHirType* utype = el_bind_type(binder, decl->type);
    if (utype == NULL) return CP_NULL;

    ElHirType* otype = el_hir_new_opt_type(binder->arena, utype);

    CasePatterns cp = {
        .orig      = EL_DYNARENA_NEW_ARR(binder->arena, ElHirDecl*, decl->declarator_count),
        .unwrapped = EL_DYNARENA_NEW_ARR(binder->arena, ElHirDecl*, decl->declarator_count),
    };

    usize i = 0;
    for (ElAstDeclarator* d = decl->declarators; d != NULL; d = d->next, ++i) {
        EL_ASSERT(d->init != NULL, "guaranteed by the parser");

        ElHirExpr* init = el_bind_init(binder, d->init, otype, EL_STORAGECLS_LOCAL);
        if (init == NULL) return CP_NULL;

        cp.orig[i] = _el_binder_make_temp_decl(binder, span, otype, init, EL_STORAGECLS_LOCAL);

        ElHirExpr* unwrap = el_hir_new_unary_expr(
                binder->arena, span, utype, EL_UNARY_OP_OPT_UNWRAP,
                el_hir_new_symbol_expr(
                    binder->arena, span, otype, cp.orig[i]->as.var_def.var));

        cp.unwrapped[i] = _el_binder_make_temp_decl(binder, span, utype, unwrap, EL_STORAGECLS_LOCAL);
    }

    return cp;
}
