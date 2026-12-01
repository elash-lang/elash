#pragma once

#include <elash/util/dynarena.h>
#include <elash/source/span.h>

typedef struct ElAstExpr ElAstExpr;
typedef struct ElAstStmt ElAstStmt;
typedef struct ElAstDecl ElAstDecl;

typedef struct ElAstWhileStmt {
    ElAstStmt* init; // nullable
    ElAstExpr* cond;
    ElAstStmt* body;
    ElAstStmt* post; // nullable
} ElAstWhileStmt;

typedef struct ElAstWhileCaseStmt {
    ElAstStmt* init; // nullable
    ElAstDecl* decl;
    ElAstStmt* body;
    ElAstStmt* post; // nullable
} ElAstWhileCaseStmt;

ElAstStmt* el_ast_new_while_stmt(
    ElDynArena* arena, ElSourceSpan span,
    ElAstStmt* init, ElAstExpr* cond, ElAstStmt* body, ElAstStmt* post
);

ElAstStmt* el_ast_new_while_case_stmt(
    ElDynArena* arena, ElSourceSpan span,
    ElAstStmt* init, ElAstDecl* decl, ElAstStmt* body, ElAstStmt* post
);
