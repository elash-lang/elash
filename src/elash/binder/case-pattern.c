#include "binder-internals.h"

CasePatterns _el_bind_case_patterns(ElBinder* binder, ElSourceSpan span, ElAstVarDef* decl) {
    ElHirType* utype = el_bind_type(binder, decl->type);
    if (utype == NULL) return CP_NULL;

    ElHirType* otype = el_hir_new_opt_type(binder->arena, utype);

    CasePatterns cp = {
        .count     = decl->declarator_count,
        .utype     = utype, .otype = otype,
        .orig      = EL_DYNARENA_NEW_ARR(binder->arena, ElHirDecl*, decl->declarator_count),
        .unwrapped = EL_DYNARENA_NEW_ARR(binder->arena, ElHirDecl*, decl->declarator_count),
    };

    usize i = 0;
    for (ElAstDeclarator* d = decl->declarators; d != NULL; d = d->next, ++i) {
        EL_ASSERT(d->init != NULL, "guaranteed by the parser");

        ElHirExpr* init = el_bind_init(binder, d->init, otype, EL_STORAGECLS_LOCAL);
        if (init == NULL) return CP_NULL;

        cp.orig[i] = _el_binder_make_temp_decl(binder, span, otype, init, EL_STORAGECLS_LOCAL);

        ElHirExpr* nonnull = el_hir_new_bin_expr(
            binder->arena, span, binder->builtins->type_bool, EL_BIN_OP_NEQ,
            el_hir_new_symbol_expr(
                binder->arena, span, otype, cp.orig[i]->as.var_def.var),
            el_hir_new_null_opt_intr(binder->arena, span, otype)
        );

        // an and-operator chain, e.g. x != null && y != null && ...
        // most of the time there will be no and operators because
        // most patterns have only one declarator
        if (cp.cond == NULL) {
            cp.cond = nonnull;
        } else {
            cp.cond = el_hir_new_bin_expr(
                binder->arena, span, binder->builtins->type_bool, EL_BIN_OP_AND,
                cp.cond, nonnull
            );
        }

        ElHirExpr* unwrap = el_hir_new_unary_expr(
                binder->arena, span, utype, EL_UNARY_OP_OPT_UNWRAP,
                el_hir_new_symbol_expr(
                    binder->arena, span, otype, cp.orig[i]->as.var_def.var));

        ElHirSymbol* usym = el_hir_new_var_symbol(binder->arena, binder->sym_id_counter++, d->name->name, utype);
        cp.unwrapped[i] = el_hir_new_var_def(binder->arena, span, usym, unwrap, EL_STORAGECLS_LOCAL);
    }

    return cp;
}
