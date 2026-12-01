#include "parser-internals.h"

#include <elash/diag/engine.h>
#include <elash/ast/tree/stmt.h>

ElAstStmt* _el_parse_return(ElParser* parser, ElToken return_tok) {
    if (el_parser_check(parser, EL_TT_SEMICOLON)) {
        ElToken semi_tok = el_parser_advance(parser);
        return el_ast_new_return_stmt(parser->aarena, el_srcspan_merge(return_tok.span, semi_tok.span), NULL);
    }

    ElAstInit* init = el_parse_init(parser);
    if (el_parser_has_errs(parser)) return NULL;

    ElToken semi_tok = el_parser_expect(parser, EL_TT_SEMICOLON);
    if (el_parser_has_errs(parser)) return NULL;

    return el_ast_new_return_stmt(parser->aarena, el_srcspan_merge(return_tok.span, semi_tok.span), init);
}

static bool has_semicolons(ElParser* parser, uint n) {
    usize idx = 0;
    uint depth = 0;
    while (true) {
        ElToken tok = el_parser_peek_at(parser, idx++);
        if (tok.type == EL_TT_EOF) return false;

        if (tok.type == EL_TT_LPAREN || tok.type == EL_TT_LBRACE || tok.type == EL_TT_LBRACKET) {
            depth++;
        } else if (tok.type == EL_TT_RPAREN || tok.type == EL_TT_RBRACE || tok.type == EL_TT_RBRACKET) {
            if (depth == 0 && tok.type == EL_TT_RPAREN) {
                return false;
            }
            if (depth > 0) depth--;
        } else if (depth == 0 && tok.type == EL_TT_SEMICOLON) {
            if (--n == 0) return true;
        }
    }
}

static ElAstStmt* parse_init_stmt(ElParser* parser) {
    if (!has_semicolons(parser, 1)) return NULL;

    if (el_parser_check(parser, EL_TT_SEMICOLON)) {
        el_parser_advance(parser);
        return NULL;
    }

    return el_parse_stmt(parser);
}

static bool parse_paren_init_mid(
    ElParser* parser, bool is_case,
    ElAstStmt** out_init, ElAstExpr** out_cond, ElAstDecl** out_decl
) {
    el_parser_expect(parser, EL_TT_LPAREN);
    if (el_parser_has_errs(parser)) return false;

    *out_init = parse_init_stmt(parser);
    if (el_parser_has_errs(parser)) return false;

    *out_cond = NULL;
    *out_decl = NULL;
    if (is_case) {
        *out_decl = _el_parse_case_decl(parser);
    } else {
        *out_cond = el_parse_expr(parser);
    }
    if (el_parser_has_errs(parser)) return false;

    if (!el_parser_check(parser, EL_TT_RPAREN)) {
        el_parser_expect(parser, EL_TT_RPAREN);
        el_parser_skip_to(parser, EL_TT_RPAREN);
        if (el_parser_check(parser, EL_TT_RPAREN)) {
            el_parser_advance(parser);
        }
    } else {
        el_parser_advance(parser);
    }
    return true;
}

static ElAstStmt* parse_if(ElParser* parser, ElToken if_tok) {
    bool is_case = el_parser_match(parser, EL_TT_KW_CASE);

    ElAstStmt* init_stmt = NULL;
    ElAstExpr* cond = NULL;
    ElAstDecl* decl = NULL;
    if (!parse_paren_init_mid(parser, is_case, &init_stmt, &cond, &decl))
        return el_parser_sync(parser, EL_PARSER_SYNC_STMT);

    ElAstStmt* then_stmt = el_parse_stmt(parser);
    if (el_parser_has_errs(parser)) return NULL;

    ElSourceSpan end_span = then_stmt->span;

    ElAstStmt* else_stmt = NULL;
    if (el_parser_match(parser, EL_TT_KW_ELSE)) {
        else_stmt = el_parse_stmt(parser);
        if (el_parser_has_errs(parser)) return NULL;
        end_span = else_stmt->span;
    }

    ElSourceSpan span = el_srcspan_merge(if_tok.span, end_span);
    if (is_case) {
        return el_ast_new_if_case_stmt(parser->aarena, span, init_stmt, decl, then_stmt, else_stmt);
    }
    return el_ast_new_if_stmt(parser->aarena, span, init_stmt, cond, then_stmt, else_stmt);
}

static ElAstStmt* parse_for(ElParser* parser, ElToken for_tok) {
    bool is_case = el_parser_match(parser, EL_TT_KW_CASE);

    el_parser_expect(parser, EL_TT_LPAREN);
    if (el_parser_has_errs(parser)) return NULL;

    ElAstStmt* init = NULL;
    if (has_semicolons(parser, 2)) {
        init = parse_init_stmt(parser);
        if (el_parser_has_errs(parser)) return NULL;
    }

    // this is a bit ugly, but cleaner than duplicating this entire functions.
    ElAstExpr* cond = NULL;
    ElAstDecl* decl = NULL;
    if (is_case) decl = _el_parse_case_decl(parser);
    else         cond = el_parse_expr(parser);

    if (el_parser_has_errs(parser)) return NULL;

    ElToken semi = el_parser_expect(parser, EL_TT_SEMICOLON);
    if (el_parser_has_errs(parser)) return NULL;

    if (el_parser_check(parser, EL_TT_RPAREN)) {
        el_diag_report(
            parser->diag, EL_DIAG_ERROR, "syntax.for-missing-post",
            el_srcspan_merge(semi.span, parser->current.span),
            "empty post-iteration statement in a for loop"
        );

        if (is_case)
            el_diag_help(parser->diag, "use 'while case' instead; it also supports an optional init statement");
        else
            el_diag_help(parser->diag, "use 'while' instead; it also supports an optional init statement");

        el_parser_advance(parser);
        el_parse_stmt(parser);
        return NULL;
    }

    ElAstStmt* post = _el_parse_stmt_ex(parser, EL_TT_RPAREN);
    if (el_parser_has_errs(parser)) return NULL;

    ElAstStmt* body = el_parse_stmt(parser);
    if (el_parser_has_errs(parser)) return NULL;

    ElSourceSpan span = el_srcspan_merge(for_tok.span, body->span);
    if (is_case) {
        return el_ast_new_while_case_stmt(parser->aarena, span, init, decl, body, post);
    }
    return el_ast_new_while_stmt(parser->aarena, span, init, cond, body, post);
}

static ElAstStmt* parse_while(ElParser* parser, ElToken while_tok) {
    bool is_case = el_parser_match(parser, EL_TT_KW_CASE);

    ElAstStmt* init_stmt = NULL;
    ElAstExpr* cond = NULL;
    ElAstDecl* decl = NULL;
    if (!parse_paren_init_mid(parser, is_case, &init_stmt, &cond, &decl))
        return el_parser_sync(parser, EL_PARSER_SYNC_STMT);

    ElAstStmt* body_stmt = el_parse_stmt(parser);
    if (el_parser_has_errs(parser)) return NULL;

    ElSourceSpan span = el_srcspan_merge(while_tok.span, body_stmt->span);
    if (is_case) {
        return el_ast_new_while_case_stmt(parser->aarena, span, init_stmt, decl, body_stmt, NULL);
    }
    return el_ast_new_while_stmt(parser->aarena, span, init_stmt, cond, body_stmt, NULL);
}

static bool match_compound_op(ElParser* parser, ElBinOp* op) {
    if      (el_parser_match(parser, EL_TT_ADD_ASSIGN))         { return *op = EL_BIN_OP_ADD,    true; }
    else if (el_parser_match(parser, EL_TT_SUB_ASSIGN))         { return *op = EL_BIN_OP_SUB,    true; }
    else if (el_parser_match(parser, EL_TT_MUL_ASSIGN))         { return *op = EL_BIN_OP_MUL,    true; }
    else if (el_parser_match(parser, EL_TT_DIV_ASSIGN))         { return *op = EL_BIN_OP_DIV,    true; }
    else if (el_parser_match(parser, EL_TT_MOD_ASSIGN))         { return *op = EL_BIN_OP_MOD,    true; }
    else if (el_parser_match(parser, EL_TT_BITWISE_AND_ASSIGN)) { return *op = EL_BIN_OP_BW_AND, true; }
    else if (el_parser_match(parser, EL_TT_BITWISE_OR_ASSIGN))  { return *op = EL_BIN_OP_BW_OR,  true; }
    else if (el_parser_match(parser, EL_TT_BITWISE_XOR_ASSIGN)) { return *op = EL_BIN_OP_BW_XOR, true; }
    else if (el_parser_match(parser, EL_TT_LOGICAL_AND_ASSIGN)) { return *op = EL_BIN_OP_AND,    true; }
    else if (el_parser_match(parser, EL_TT_LOGICAL_OR_ASSIGN))  { return *op = EL_BIN_OP_OR,     true; }
    else if (el_parser_match(parser, EL_TT_LOGICAL_IMP_ASSIGN)) { return *op = EL_BIN_OP_IMP,    true; }
    else if (el_parser_match(parser, EL_TT_BITWISE_IMP_ASSIGN)) { return *op = EL_BIN_OP_BW_IMP, true; }
    else if (el_parser_match(parser, EL_TT_OPT_FB_ASSIGN))      { return *op = EL_BIN_OP_OPT_FB, true; }
    else if (el_parser_match(parser, EL_TT_SHL_ASSIGN))         { return *op = EL_BIN_OP_SHL,    true; }
    else if (el_parser_match(parser, EL_TT_SHR_ASSIGN))         { return *op = EL_BIN_OP_SHR,    true; }
    return false;
}

ElAstStmt* _el_parse_stmt_ex(ElParser* parser, ElTokenType terminator) {
    ElAstExpr* expr = el_parse_expr(parser);
    if (expr == NULL) return NULL;

    if (el_parser_match(parser, EL_TT_ASSIGN)) {
        ElAstInit* value = el_parse_init(parser);
        if (value == NULL) return NULL;

        ElToken term_tok = el_parser_expect(parser, terminator);
        if (el_parser_has_errs(parser)) return NULL;

        return el_ast_new_assign_stmt(parser->aarena, el_srcspan_merge(expr->span, term_tok.span), expr, value);
    }

    ElBinOp op;
    bool is_compound = match_compound_op(parser, &op);

    if (is_compound) {
        ElAstInit* value = el_parse_init(parser);
        if (value == NULL) return NULL;

        ElToken term_tok = el_parser_expect(parser, terminator);
        if (el_parser_has_errs(parser)) return NULL;

        return el_ast_new_compound_assign_stmt(parser->aarena, el_srcspan_merge(expr->span, term_tok.span), op, expr, value);
    }

    ElToken term_tok = el_parser_expect(parser, terminator);
    if (el_parser_has_errs(parser)) return NULL;

    return el_ast_new_expr_stmt(parser->aarena, el_srcspan_merge(expr->span, term_tok.span), expr);
}

ElAstStmt* _el_parse_block(ElParser* parser, ElToken lbrace_tok) {
    ElAstStmt* head = NULL;
    ElAstStmt* tail = NULL;

    while (parser->current.type != EL_TT_RBRACE && parser->current.type != EL_TT_EOF) {
        ElAstStmt* stmt = el_parse_stmt(parser);
        if (el_parser_has_errs(parser)) {
            el_parser_sync(parser, EL_PARSER_SYNC_STMT);
            continue;
        }

        if (stmt != NULL) {
            el_ast_stmt_list_append(&head, &tail, stmt);
        }
    }

    ElToken rbrace_tok = parser->current;
    if (el_parser_check(parser, EL_TT_RBRACE)) {
        el_parser_advance(parser);
    } else {
        el_parser_expect(parser, EL_TT_RBRACE);
        el_parser_sync(parser, EL_PARSER_SYNC_BLOCK);
        if (el_parser_check(parser, EL_TT_RBRACE)) {
            rbrace_tok = el_parser_advance(parser);
        }
    }

    return el_ast_new_block_stmt(parser->aarena, el_srcspan_merge(lbrace_tok.span, rbrace_tok.span), head);
}

static ElAstStmt* _parse_stmt_internal(ElParser* parser) {
    if (el_parser_check(parser, EL_TT_KW_RETURN))
        return _el_parse_return(parser, el_parser_advance(parser));
    if (el_parser_check(parser, EL_TT_KW_IF))
        return parse_if(parser, el_parser_advance(parser));
    if (el_parser_check(parser, EL_TT_KW_WHILE))
        return parse_while(parser, el_parser_advance(parser));
    if (el_parser_check(parser, EL_TT_KW_FOR))
        return parse_for(parser, el_parser_advance(parser));
    if (el_parser_check(parser, EL_TT_LBRACE))
        return _el_parse_block(parser, el_parser_advance(parser));

    if (el_parser_check(parser, EL_TT_KW_BREAK)) {
        ElToken break_tok = el_parser_advance(parser);
        ElToken semi_tok = el_parser_expect(parser, EL_TT_SEMICOLON);
        return el_ast_new_break_stmt(parser->aarena, el_srcspan_merge(break_tok.span, semi_tok.span));
    }
    if (el_parser_check(parser, EL_TT_KW_CONTINUE)) {
        ElToken continue_tok = el_parser_advance(parser);
        ElToken semi_tok = el_parser_expect(parser, EL_TT_SEMICOLON);
        return el_ast_new_continue_stmt(parser->aarena, el_srcspan_merge(continue_tok.span, semi_tok.span));
    }

    usize lookahead_idx = 0;
    bool is_decl =
        0| el_parser_check(parser, EL_TT_KW_EXTERN)
        || el_parser_check(parser, EL_TT_KW_STATIC)
        || el_parser_check(parser, EL_TT_KW_ALIAS)
        || el_parser_check(parser, EL_TT_KW_TYPEDEF);

    if (!is_decl && _el_parser_lookahead_skip_type(parser, &lookahead_idx)) {
        is_decl = el_parser_peek_at(parser, lookahead_idx).type == EL_TT_IDENT;
    }

    if (is_decl) {
        ElAstDecl* decl = el_parse_decl(parser);
        if (decl == NULL) return NULL;
        return el_ast_new_decl_stmt(parser->aarena, decl->span, decl);
    }

    return _el_parse_stmt_ex(parser, EL_TT_SEMICOLON);
}

ElAstStmt* el_parse_stmt(ElParser* parser) {
    el_prof_begin_sub(parser->prof, parser->pss_stmt);
    ElAstStmt* result = _parse_stmt_internal(parser);
    el_prof_finish_sub(parser->prof, parser->pss_stmt);
    return result;
}
