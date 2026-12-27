#include "core/number.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/common.h"

double rounded(double value, int decimals)
{
    char digits[400];
    NEED(isfinite(value), "a number cannot be rounded");
    int length = snprintf(digits, sizeof digits, "%.*f", decimals, value);
    NEED(length > 0 && (size_t)length < sizeof digits, "a number cannot be rounded");
    return strtod(digits, nullptr);
}

long whole(double value)
{
    NEED(isfinite(value) && fabs(value) < 1e15, "a number is no whole number");
    double down = floor(value), part = value - down;
    long low = (long)down;
    return part > 0.5 || (part == 0.5 && low % 2 != 0) ? low + 1 : low;
}

double modulo(double value, double divisor)
{
    double rest = fmod(value, divisor);
    if (rest == 0) {
        return copysign(0.0, divisor);
    }
    return (rest < 0) != (divisor < 0) ? rest + divisor : rest;
}

double total(const double *values, size_t count)
{
    double high = 0, low = 0;
    for (size_t i = 0; i < count; i++) {
        double sum = high + values[i];
        low += fabs(high) >= fabs(values[i]) ? (high - sum) + values[i] : (values[i] - sum) + high;
        high = sum;
    }
    return low != 0 && isfinite(low) ? high + low : high;
}

double length_of(const double *values, size_t count)
{
    long double sum = 0;
    for (size_t i = 0; i < count; i++) {
        sum += (long double)values[i] * (long double)values[i];
    }
    return (double)sqrtl(sum);
}

void number_text(double value, char out[static 32])
{
    NEED(isfinite(value), "a number is not finite");
    char form[40];
    for (int digits = 0; digits < 17; digits++) {
        snprintf(form, sizeof form, "%.*e", digits, value);
        if (strtod(form, nullptr) == value) {
            break;
        }
    }
    const char *sign = form[0] == '-' ? "-" : "";
    const char *body = form + strlen(sign);
    char *mark = strchr(form, 'e');
    int power = atoi(mark + 1);
    *mark = '\0';
    char digits[20] = {body[0]};
    if (body[1]) {
        snprintf(digits + 1, sizeof digits - 1, "%s", body + 2);
    }
    int count = (int)strlen(digits);
    if (power < -4 || power >= 16) {
        snprintf(out, 32, "%s%c%s%se%c%02d", sign, digits[0], count > 1 ? "." : "", digits + 1, power < 0 ? '-' : '+',
                 abs(power));
    } else if (power < 0) {
        snprintf(out, 32, "%s0.%.*s%s", sign, -power - 1, "0000", digits);
    } else if (count <= power + 1) {
        snprintf(out, 32, "%s%s%.*s.0", sign, digits, power + 1 - count, "0000000000000000");
    } else {
        snprintf(out, 32, "%s%.*s.%s", sign, power + 1, digits, digits + power + 1);
    }
}
