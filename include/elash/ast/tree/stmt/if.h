#pragma once

#include <elash/util/dynarena.h>
#include <elash/source/span.h>

typedef struct ElAstExpr ElAstExpr;
typedef struct ElAstStmt ElAstStmt;
typedef struct ElAstDecl ElAstDecl;

typedef struct ElAstIfStmt {
    ElAstStmt* init; // nullable
    ElAstExpr* cond;
    ElAstStmt* then;
    ElAstStmt* else_; // nullable
} ElAstIfStmt;

typedef struct ElAstIfCaseStmt {
    ElAstStmt* init; // nullable
    ElAstDecl* decl;
    ElAstStmt* then;
    ElAstStmt* else_; // nullable
} ElAstIfCaseStmt;

ElAstStmt* el_ast_new_if_stmt(
    ElDynArena* arena, ElSourceSpan span,
    ElAstStmt* init, ElAstExpr* cond, ElAstStmt* then, ElAstStmt* else_
);

ElAstStmt* el_ast_new_if_case_stmt(
    ElDynArena* arena, ElSourceSpan span,
    ElAstStmt* init, ElAstDecl* decl, ElAstStmt* then, ElAstStmt* else_
);
