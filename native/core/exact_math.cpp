#include "core/exact_math.hpp"

#include <cmath>

extern "C" {
double cr_sin(double);
double cr_cos(double);
double cr_tan(double);
double cr_asin(double);
double cr_acos(double);
double cr_atan(double);
double cr_atan2(double, double);
double cr_exp(double);
double cr_log(double);
double cr_log10(double);
double cr_pow(double, double);
double cr_hypot(double, double);
}

namespace lcd::exact {

double sin(double x) {
    return cr_sin(x);
}
double cos(double x) {
    return cr_cos(x);
}
double tan(double x) {
    return cr_tan(x);
}
double asin(double x) {
    return cr_asin(x);
}
double acos(double x) {
    return cr_acos(x);
}
double atan(double x) {
    return cr_atan(x);
}
double atan2(double y, double x) {
    return cr_atan2(y, x);
}
double exp(double x) {
    return cr_exp(x);
}
double log(double x) {
    return cr_log(x);
}
double log10(double x) {
    return cr_log10(x);
}
double pow(double x, double y) {
    return cr_pow(x, y);
}
double hypot(double x, double y) {
    return cr_hypot(x, y);
}
double sqrt(double x) {
    return std::sqrt(x);
}

} // namespace lcd::exact
