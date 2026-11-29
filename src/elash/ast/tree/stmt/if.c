#include <elash/ast/tree/stmt.h>

ElAstStmt* el_ast_new_if_stmt(
    ElDynArena* arena, ElSourceSpan span,
    ElAstStmt* init, ElAstExpr* cond, ElAstStmt* then, ElAstStmt* else_
) {
    return EL_DYNARENA_NEW_STRUCT(arena, ElAstStmt, {
        .type = EL_AST_STMT_IF,
        .span = span,
        .next = NULL,
        .as.if_ = {
            .init  = init,
            .cond  = cond,
            .then  = then,
            .else_ = else_,
        },
    });
}

ElAstStmt* el_ast_new_if_case_stmt(
    ElDynArena* arena, ElSourceSpan span,
    ElAstStmt* init, ElAstDecl* decl, ElAstStmt* then, ElAstStmt* else_
) {
    return EL_DYNARENA_NEW_STRUCT(arena, ElAstStmt, {
        .type = EL_AST_STMT_IF_CASE,
        .span = span,
        .next = NULL,
        .as.if_case = {
            .init  = init,
            .decl  = decl,
            .then  = then,
            .else_ = else_,
        },
    });
}
