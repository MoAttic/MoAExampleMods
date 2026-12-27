/* Numbers with one exact answer on every machine, so that equal input gives an equal pack. */
#ifndef CORE_NUMBER_H
#define CORE_NUMBER_H

#include <stddef.h>

/* The value rounded to a count of decimals, half to even on its exact binary value. A small negative number keeps the sign
 * of its zero, so add 0.0 where the sign must go. */
[[nodiscard]] double rounded(double value, int decimals);
/* The nearest whole number, half to even. */
[[nodiscard]] long whole(double value);
/* The remainder with the sign of the divisor. */
[[nodiscard]] double modulo(double value, double divisor);
/* A sum that carries what each step rounds off. */
[[nodiscard]] double total(const double *values, size_t count);
/* The length of a vector, with one rounding. */
[[nodiscard]] double length_of(const double *values, size_t count);
/* Writes the shortest decimal form that reads back as the value, such as 0.1, 1.0 or 1e-05. */
void number_text(double value, char out[static 32]);

#endif
