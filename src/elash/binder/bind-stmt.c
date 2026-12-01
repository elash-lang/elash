#include "binder-internals.h"

#include <elash/diag/engine.h>
#include <elash/util/assert.h>
#include <elash/util/todo.h>

#include <elash/hir/tree/stmt/block.h>
#include <elash/hir/tree/stmt/return.h>

bool _el_binder_is_lvalue(ElHirExpr* expr) {
    if (expr == NULL) return false;
    return (expr->kind == EL_HIR_EXPR_UNARY && expr->as.unary.op == EL_UNARY_OP_DEREF)
        || (expr->kind == EL_HIR_EXPR_UNARY && expr->as.unary.op == EL_UNARY_OP_OPT_UNWRAP)
        || (expr->kind == EL_HIR_EXPR_BINARY && expr->as.binary.op == EL_BIN_OP_INDEX)
        || (expr->kind == EL_HIR_EXPR_SYMBOL)
        || (expr->kind == EL_HIR_EXPR_MEMBER)
        || (expr->kind == EL_HIR_EXPR_TMEMBER);
}

ElHirBlockStmt _el_bind_block(ElBinder* binder, ElAstBlockStmt* in) {
    ElHirStmt* head = NULL;
    ElHirStmt* tail = NULL;

    for (ElAstStmt* curr = in->stmts; curr != NULL; curr = curr->next) {
        ElHirStmt* binded = el_bind_stmt(binder, curr);
        if (binded != NULL) {
            el_hir_stmt_list_append(&head, &tail, binded);
        }
    }

    return (ElHirBlockStmt) { .stmts = head };
}

static ElHirStmt* bind_return(ElBinder* binder, ElAstStmt* in) {
    ElHirExpr* val = NULL;
    if (in->as.return_.value != NULL) {
        val = el_bind_init(
            binder, in->as.return_.value,
            binder->current_func->as.func.type->as.func.ret_type,
            EL_STORAGECLS_LOCAL
        );
        if (val == NULL) goto skip;
    }

    bool is_void_func
        = el_hir_type_eql(binder->current_func->as.func.type->as.func.ret_type, binder->builtins->type_void);

    if (val == NULL) {
        if (!is_void_func) {
            el_diag_report(
                binder->diag, EL_DIAG_ERROR, "sema.return-val-expected",
                in->span, "expected return value in non-void function",
            );
        }
    } else {
        bool is_val_void = el_hir_type_eql(val->type, binder->builtins->type_void);
        if (is_void_func) {
            if (!is_val_void) {
                el_diag_report(
                    binder->diag, EL_DIAG_ERROR, "sema.return-val-in-void-func",
                    in->span, "void function should not return a value",
                );
            }
        } else {
            if (is_val_void) {
                el_diag_report(
                    binder->diag, EL_DIAG_ERROR, "sema.returning-void",
                    in->span, "cannot return void value from non-void function",
                );
            } else {
                val = _el_binder_implicit_cast(binder, in->span, val, binder->current_func->as.func.type->as.func.ret_type);
                if (val == NULL) return NULL;
            }
        }
    }

skip:
    return el_hir_new_return_stmt(binder->arena, in->span, val);
}

#define REPORT_ASSIGN_TO_RVALUE(BINDER, SPAN)                \
    el_diag_report(                                          \
        (BINDER)->diag, EL_DIAG_ERROR, "sema.assign-rvalue", \
        (SPAN), "cannot assign to rvalue",                   \
    )                                                        \

static ElHirStmt* bind_assign(ElBinder* binder, ElAstStmt* in, ElAstAssignStmt* assign) {
    ElHirExpr* target = el_bind_expr(binder, assign->target);
    if (!_el_binder_is_lvalue(target)) {
        REPORT_ASSIGN_TO_RVALUE(binder, in->span);
        return NULL;
    }
    if (!_el_binder_ensure_writable(binder, assign->target->span, target))
        return NULL;

    ElHirExpr* value = el_bind_init(binder, assign->value, target->type, EL_STORAGECLS_LOCAL);
    if (value == NULL) return NULL;

    return el_hir_new_assign_stmt(
        binder->arena, in->span,
        target, value
    );
}

static ElHirStmt* bind_compound_assign(ElBinder* binder, ElAstStmt* in, ElAstCompoundAssignStmt* cassign) {
    ElHirExpr* target = el_bind_expr(binder, cassign->target);
    if (!_el_binder_is_lvalue(target)) {
        REPORT_ASSIGN_TO_RVALUE(binder, in->span);
        return NULL;
    }
    if (!_el_binder_ensure_writable(binder, cassign->target->span, target))
        return NULL;

    ElHirExpr* value = el_bind_init(binder, cassign->value, target->type, EL_STORAGECLS_LOCAL);
    if (value == NULL) return NULL;

    return el_hir_new_compound_assign_stmt(
        binder->arena, in->span,
        cassign->op, target, value
    );
}

static ElHirExpr* bind_cond_expr(ElBinder* binder, ElAstExpr* in) {
    ElHirExpr* expr = el_bind_expr(binder, in);
    if (expr == NULL) return NULL;
    return _el_binder_implicit_cast(binder, in->span, expr, binder->builtins->type_bool);
}

static ElHirStmt* bind_if(ElBinder* binder, ElAstStmt* in, ElAstIfStmt* if_) {
    bool has_init = if_->init != NULL;
    if (has_init) _el_binder_push_scope(binder);

    ElHirStmt* init = NULL;
    if (has_init) {
        init = el_bind_stmt(binder, if_->init);
        if (init == NULL) goto e1;
    }

    ElHirExpr* cond = bind_cond_expr(binder, if_->cond);
    if (cond == NULL) goto e1;

    ElHirStmt* then = el_bind_stmt(binder, if_->then);
    if (then == NULL) goto e1;

    ElHirStmt* else_ = NULL;
    if (if_->else_ != NULL) {
        else_ = el_bind_stmt(binder, if_->else_);
        if (else_ == NULL) goto e1;
    }

    if (has_init) _el_binder_pop_scope(binder);

    ElHirStmt* if_stmt = el_hir_new_if_stmt(
        binder->arena, in->span,
        cond, then, else_
    );

    if (!has_init) return if_stmt;

    // we perform desugaring directly here so we don't need to add any
    // additional logic to the lowerer and new fields to the hir structures
    ElHirStmt *head = NULL, *tail = NULL;
    el_hir_stmt_list_append(&head, &tail, init);
    el_hir_stmt_list_append(&head, &tail, if_stmt);
    return el_hir_new_block_stmt(binder->arena, in->span, head);

e1:
    if (has_init)
        _el_binder_pop_scope(binder);
    return NULL;
}

static ElHirStmt* bind_while(ElBinder* binder, ElAstStmt* in, ElAstWhileStmt* while_) {
    bool has_init = while_->init != NULL;
    if (has_init) _el_binder_push_scope(binder);

    ElHirStmt* init = NULL;
    if (has_init) {
        init = el_bind_stmt(binder, while_->init);
        if (init == NULL) goto e1;
    }

    ElHirStmt* post = NULL;
    if (while_->post != NULL) {
        post = el_bind_stmt(binder, while_->post);
        if (post == NULL) goto e1;
    }

    binder->loop_depth++;
    ElHirExpr* cond = bind_cond_expr(binder, while_->cond);
    if (cond == NULL) goto e2;

    ElHirStmt* body = el_bind_stmt(binder, while_->body);
    if (body == NULL) goto e2;

    binder->loop_depth--;
    if (has_init) _el_binder_pop_scope(binder);

    ElHirStmt* while_stmt = el_hir_new_while_stmt(binder->arena, in->span, cond, body, post);
    if (!has_init) return while_stmt;

    ElHirStmt *head = NULL, *tail = NULL;
    el_hir_stmt_list_append(&head, &tail, init);
    el_hir_stmt_list_append(&head, &tail, while_stmt);
    return el_hir_new_block_stmt(binder->arena, in->span, head);

e2:
    binder->loop_depth--;
e1:
    if (has_init) _el_binder_pop_scope(binder);
    return NULL;
}
// if case desugaring example:
//    if case (int value = expr) {
//      ...
//    }
//
// ---->
//
//    {
// (1)  int? opt = expr;
// (2)   if (opt != null) {
// (3)    int value = opt!;
//        ...
//      }
//    }

static ElHirStmt* bind_if_case(ElBinder* binder, ElAstStmt* in, ElAstIfCaseStmt* ifcase) {
    // TODO: rename to ElHirScope, no idea why its named ElScope
    _el_binder_push_scope(binder);

    ElHirStmt* init = NULL;
    if (ifcase->init != NULL) {
        init = el_bind_stmt(binder, ifcase->init);
        if (init == NULL) goto e1;
    }

    // TODO: invariants should be represented in the types. this assert sucks.
    EL_ASSERT(ifcase->decl->type == EL_AST_DECL_VAR_DEF, "guaranteed by the parser");

    CasePatterns cp = _el_bind_case_patterns(binder, ifcase->decl->span, &ifcase->decl->as.var_def);
    if (cp.orig == NULL) goto e1;

    ElHirStmt *ohead = NULL, *otail = NULL;
    if (init != NULL)
        el_hir_stmt_list_append(&ohead, &otail, init);

    for (usize i = 0; i < cp.count; ++i) // (1)
        el_hir_stmt_list_append(&ohead, &otail,
            el_hir_new_decl_stmt(binder->arena, in->span, cp.orig[i]));

    ElScope* scope = _el_binder_push_scope(binder);

    ElHirStmt *bhead = NULL, *btail = NULL;
    for (usize i = 0; i < cp.count; ++i) { // (3)
        el_hir_stmt_list_append(&bhead, &btail,
            el_hir_new_decl_stmt(binder->arena, in->span, cp.unwrapped[i]));

        (void) el_hir_scope_insert(scope, cp.unwrapped[i]->as.var_def.var);
    }

    ElHirStmt* then = el_bind_stmt(binder, ifcase->then);
    if (then == NULL) goto e2;

    el_hir_stmt_list_append(&bhead, &btail, then);
    _el_binder_pop_scope(binder);

    ElHirStmt* else_ = ifcase->else_ != NULL
        ? el_bind_stmt(binder, ifcase->else_)
        : NULL;

    el_hir_stmt_list_append(&ohead, &otail,
        el_hir_new_if_stmt(binder->arena, in->span, cp.cond,
            el_hir_new_block_stmt(binder->arena, in->span, bhead),
            else_));

    _el_binder_pop_scope(binder);
    return el_hir_new_block_stmt(binder->arena, in->span, ohead);

e2:
    _el_binder_pop_scope(binder);
e1:
    _el_binder_pop_scope(binder);
    return NULL;
}

// while case desugaring example:
//    while case (int value = expr) {
//      ...
//    }
//
// ---->
//
//    while (true) {
// (1)  int? opt = expr;
// (2)  if (opt != null) {
// (3)    int value = opt!;
//        ...
//      } else {
// (4)    break;
//      }
//    }

static ElHirStmt* bind_while_case(ElBinder* binder, ElAstStmt* in, ElAstWhileCaseStmt* whilecase) {
    _el_binder_push_scope(binder);

    ElHirStmt* init = NULL;
    if (whilecase->init != NULL) {
        init = el_bind_stmt(binder, whilecase->init);
        if (init == NULL) goto e1;
    }

    EL_ASSERT(whilecase->decl->type == EL_AST_DECL_VAR_DEF, "guaranteed by the parser");

    CasePatterns cp = _el_bind_case_patterns(binder, whilecase->decl->span, &whilecase->decl->as.var_def);
    if (cp.orig == NULL) goto e1;

    ElHirStmt *ohead = NULL, *otail = NULL;
    if (init != NULL)
        el_hir_stmt_list_append(&ohead, &otail, init);

    ElScope* scope = _el_binder_push_scope(binder);

    ElHirStmt *bhead = NULL, *btail = NULL;
    for (usize i = 0; i < cp.count; ++i) { // (3)
        el_hir_stmt_list_append(&bhead, &btail,
            el_hir_new_decl_stmt(binder->arena, in->span, cp.unwrapped[i]));

        (void) el_hir_scope_insert(scope, cp.unwrapped[i]->as.var_def.var);
    }

    binder->loop_depth++;

    ElHirStmt* body = el_bind_stmt(binder, whilecase->body);
    if (body == NULL) goto e2;

    ElHirStmt* post = NULL;
    if (whilecase->post != NULL) {
        post = el_bind_stmt(binder, whilecase->post);
        if (post == NULL) goto e1;
    }

    el_hir_stmt_list_append(&bhead, &btail, body);
    if (post != NULL)
        el_hir_stmt_list_append(&bhead, &btail, post);

    _el_binder_pop_scope(binder);

    ElHirStmt *iter_head = NULL, *iter_tail = NULL;
    for (usize i = 0; i < cp.count; ++i) // (1)
        el_hir_stmt_list_append(&iter_head, &iter_tail,
            el_hir_new_decl_stmt(binder->arena, in->span, cp.orig[i]));

    el_hir_stmt_list_append(&iter_head, &iter_tail,
        el_hir_new_if_stmt(binder->arena, in->span, cp.cond,
            el_hir_new_block_stmt(binder->arena, in->span, bhead),
            el_hir_new_break_stmt(binder->arena, in->span) // (4)
        ));

    ElHirExpr* always = el_hir_new_bool_constant(
        binder->arena, in->span, binder->builtins->type_bool, true
    );
    el_hir_stmt_list_append(&ohead, &otail,
        el_hir_new_while_stmt(binder->arena, in->span, always,
            el_hir_new_block_stmt(binder->arena, in->span, iter_head), NULL));

    binder->loop_depth--;
    _el_binder_pop_scope(binder);
    return el_hir_new_block_stmt(binder->arena, in->span, ohead);

e2:
    binder->loop_depth--;
    _el_binder_pop_scope(binder);
e1:
    _el_binder_pop_scope(binder);
    return NULL;
}

static ElHirStmt* bind_expr_stmt(ElBinder* binder, ElAstStmt* in) {
    ElHirExpr* expr = el_bind_expr(binder, in->as.expr);
    if (expr == NULL) return NULL;

    expr = _el_binder_apply_default_type(binder, expr);
    if (expr == NULL) return NULL;

    switch (_el_binder_redundancy_if_ignored(binder, expr)) {
    case REDUNDANCY_NONE:
        break;
    case REDUNDANCY_FULL:
        el_diag_report(
            binder->diag, EL_DIAG_WARN, "sema.side-effects",
            in->span, "statement has no side effects",
        );
        el_diag_help(
            binder->diag, "the entire statement can be safely removed"
        );
        return NULL;
    case REDUNDANCY_PARTIAL:
        el_diag_report(
            binder->diag, EL_DIAG_WARN, "sema.ignored",
            in->span, "result of operation is unused",
        );
        if (expr->kind == EL_HIR_EXPR_UNARY && el_unary_op_is_incdec(expr->as.unary.op)) {
            el_diag_help(
                binder->diag, "use prefix ${op} when the value is unused",
                EL_DIAG_STRING("op", expr->as.unary.op == EL_UNARY_OP_POST_INC ? EL_SV("incrementation") : EL_SV("decrementation"))
            );
        }
        break;
    }

    return el_hir_new_expr_stmt(binder->arena, in->span, expr);
}

static ElHirStmt* _bind_stmt_internal(ElBinder* binder, ElAstStmt* in) {
    switch (in->type) {
    case EL_AST_STMT_BLOCK: {
        _el_binder_push_scope(binder);
        ElHirBlockStmt block = _el_bind_block(binder, &in->as.block);
        _el_binder_pop_scope(binder);
        return el_hir_new_block_stmt(binder->arena, in->span, block.stmts);
    }
    case EL_AST_STMT_DECL: {
        ElHirDecl* decl = el_bind_decl(binder, in->as.decl);
        if (decl == NULL) return NULL;
        return el_hir_new_decl_stmt(binder->arena, in->span, decl);
    }

    case EL_AST_STMT_IF:
        return bind_if(binder, in, &in->as.if_);
    case EL_AST_STMT_IF_CASE:
        return bind_if_case(binder, in, &in->as.if_case);
    case EL_AST_STMT_WHILE:
        return bind_while(binder, in, &in->as.while_);
    case EL_AST_STMT_WHILE_CASE:
        return bind_while_case(binder, in, &in->as.while_case);

    case EL_AST_STMT_RETURN:
        return bind_return(binder, in);
    case EL_AST_STMT_EXPR:
        return bind_expr_stmt(binder, in);

    case EL_AST_STMT_BREAK:
        if (binder->loop_depth <= 0)
            return el_diag_report(
                binder->diag, EL_DIAG_ERROR, "sema.break-outside-loop",
                in->span, "'break' can only be used inside loops",
            );
        return el_hir_new_break_stmt(binder->arena, in->span);
    case EL_AST_STMT_CONTINUE:
        if (binder->loop_depth <= 0)
            return el_diag_report(
                binder->diag, EL_DIAG_ERROR, "sema.continue-outside-loop",
                in->span, "'continue' can only be used inside loops",
            );
        return el_hir_new_continue_stmt(binder->arena, in->span);

    case EL_AST_STMT_ASSIGN:
        return bind_assign(binder, in, &in->as.assign);
    case EL_AST_STMT_CASSIGN:
        return bind_compound_assign(binder, in, &in->as.cassign);
    }
    EL_UNREACHABLE_ENUM_VAL(ElAstStmtType, in->type);
}

ElHirStmt* el_bind_stmt(ElBinder* binder, ElAstStmt* in) {
    EL_ASSERT(in != NULL, "should not be NULL");
    el_prof_begin_sub(binder->prof, binder->pss_stmt);
    ElHirStmt* result = _bind_stmt_internal(binder, in);
    el_prof_finish_sub(binder->prof, binder->pss_stmt);
    return result;
}
