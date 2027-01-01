#pragma once

/// Functions rounded correctly (to the nearest, ties to even), as physics V4 computes them: upstream's Rust
/// takes its own from `lc_math::det64`, and a correctly rounded result has one answer per input, so these
/// give the same bits. The V3 port keeps `lcd::js` (V8's), which rounds otherwise.
namespace lcd::exact {

double sin(double x);
double cos(double x);
double tan(double x);
double asin(double x);
double acos(double x);
double atan(double x);
double atan2(double y, double x);
double exp(double x);
/// Natural logarithm (`det64::ln`)
double log(double x);
double log10(double x);
/// `det64::powf`: C99's rules for a negative x
double pow(double x, double y);
double hypot(double x, double y);
/// The processor's square root, correctly rounded as IEEE 754 wants (`det64::sqrt`)
double sqrt(double x);

} // namespace lcd::exact
