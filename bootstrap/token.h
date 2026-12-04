// The kinds of tokens. One list gives the enumeration and the text of each
// kind for diagnostics.
#ifndef FORMULA_TOKEN_H
#define FORMULA_TOKEN_H

#define TOKEN_LIST(X) \
    X(END, "the end of the file") \
    X(NAME, "a name") \
    X(INTEGER, "an integer") \
    X(FLOAT, "a float") \
    X(RUNE, "a rune") \
    X(STRING, "a string") \
    /* Operators and punctuation */ \
    X(EQUAL, "'='") \
    X(NOT, "'!'") \
    X(HASH, "'#'") \
    X(FILE_TAG, "a tag of the file, as #+build") \
    X(AT, "'@'") \
    X(DOLLAR, "'$'") \
    X(QUESTION, "'?'") \
    X(CARET, "'^'") \
    X(PLUS, "'+'") \
    X(MINUS, "'-'") \
    X(STAR, "'*'") \
    X(PLUS_BAR, "'+|'") \
    X(MINUS_BAR, "'-|'") \
    X(STAR_BAR, "'*|'") \
    X(PLUS_QUESTION, "'+?'") \
    X(MINUS_QUESTION, "'-?'") \
    X(STAR_QUESTION, "'*?'") \
    X(SLASH, "'/'") \
    X(PERCENT, "'%'") \
    X(PERCENT_PERCENT, "'%%'") \
    X(AND, "'&'") \
    X(OR, "'|'") \
    X(TILDE, "'~'") \
    X(AND_NOT, "'&~'") \
    X(SHIFT_LEFT, "'<<'") \
    X(SHIFT_RIGHT, "'>>'") \
    X(AND_AND, "'&&'") \
    X(OR_OR, "'||'") \
    X(PLUS_EQUAL, "'+='") \
    X(MINUS_EQUAL, "'-='") \
    X(STAR_EQUAL, "'*='") \
    X(SLASH_EQUAL, "'/='") \
    X(PERCENT_EQUAL, "'%='") \
    X(PERCENT_PERCENT_EQUAL, "'%%='") \
    X(AND_EQUAL, "'&='") \
    X(OR_EQUAL, "'|='") \
    X(TILDE_EQUAL, "'~='") \
    X(AND_NOT_EQUAL, "'&~='") \
    X(SHIFT_LEFT_EQUAL, "'<<='") \
    X(SHIFT_RIGHT_EQUAL, "'>>='") \
    X(AND_AND_EQUAL, "'&&='") \
    X(OR_OR_EQUAL, "'||='") \
    X(ARROW, "'->'") \
    X(UNDEFINED, "'---'") \
    X(EQUAL_EQUAL, "'=='") \
    X(NOT_EQUAL, "'!='") \
    X(LESS, "'<'") \
    X(GREATER, "'>'") \
    X(LESS_EQUAL, "'<='") \
    X(GREATER_EQUAL, "'>='") \
    X(LEFT_PARENTHESIS, "'('") \
    X(RIGHT_PARENTHESIS, "')'") \
    X(LEFT_BRACKET, "'['") \
    X(RIGHT_BRACKET, "']'") \
    X(LEFT_BRACE, "'{'") \
    X(RIGHT_BRACE, "'}'") \
    X(COLON, "':'") \
    X(COLON_COLON, "'::'") \
    X(SEMICOLON, "';' or a new line") \
    X(PERIOD, "'.'") \
    X(COMMA, "','") \
    X(ELLIPSIS, "'..'") \
    X(RANGE_HALF, "'..<'") \
    X(RANGE_FULL, "'..='") \
    /* Keywords */ \
    X(IMPORT, "'import'") \
    X(PROC, "'proc'") \
    X(STRUCT, "'struct'") \
    X(UNION, "'union'") \
    X(ENUM, "'enum'") \
    X(BIT_SET, "'bit_set'") \
    X(DISTINCT, "'distinct'") \
    X(TYPEID, "'typeid'") \
    X(WHEN, "'when'") \
    X(WHERE, "'where'") \
    X(IF, "'if'") \
    X(ELSE, "'else'") \
    X(FOR, "'for'") \
    X(IN, "'in'") \
    X(NOT_IN, "'not_in'") \
    X(IS, "'is'") \
    X(DO, "'do'") \
    X(SWITCH, "'switch'") \
    X(CASE, "'case'") \
    X(BREAK, "'break'") \
    X(CONTINUE, "'continue'") \
    X(FALLTHROUGH, "'fallthrough'") \
    X(DEFER, "'defer'") \
    X(RETURN, "'return'") \
    X(USING, "'using'") \
    X(CAST, "'cast'") \
    X(TRANSMUTE, "'transmute'") \
    X(AUTO_CAST, "'auto_cast'") \
    X(CONTEXT, "'context'") \
    X(PUSH_CONTEXT, "'push_context'") \
    X(OR_ELSE, "'or_else'") \
    X(OR_RETURN, "'or_return'") \
    X(OR_BREAK, "'or_break'") \
    X(OR_CONTINUE, "'or_continue'")

typedef enum Token_Kind {
#define TOKEN_ENUM(name, text) TOKEN_##name,
    TOKEN_LIST(TOKEN_ENUM)
#undef TOKEN_ENUM
    TOKEN_KIND_COUNT
} Token_Kind;

extern const char *const token_texts[TOKEN_KIND_COUNT];

#endif
