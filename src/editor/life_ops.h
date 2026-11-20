/*
 * life_ops.h - the life script opcodes and variables of the title in play
 * (life_ops.c).
 */

#ifndef AITD_LIFE_OPS_H
#define AITD_LIFE_OPS_H

/* The name and operand shape of a raw opcode; 0 when it has none. */
int life_op_lookup(int raw, const char **name, const char **shape);
/* The raw opcode of a name, or -1. */
int life_op_find(const char *name);

/* A variable's name by its raw number (VAR<n> when it has none). */
const char *life_var_text(int raw);
/* The raw number of a name, or -1. */
int life_var_find(const char *name);
/* Words after a variable: a count, or -1 for one expression. */
int life_var_extra(int raw);

#endif /* AITD_LIFE_OPS_H */
