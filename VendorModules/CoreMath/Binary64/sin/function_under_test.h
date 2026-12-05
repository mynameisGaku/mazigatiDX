// This file is derived from CORE-MATH (https://core-math.gitlabpages.inria.fr/, MIT license, see ../LICENSE).
// It is changed only mechanically so that MSVC can compile it as C++ (see BUILD_NOTES.md); the algorithms and tables are untouched.
#define cr_function_under_test cr_sin
#define ref_function_under_test ref_sin
#define mpfr_function_under_test mpfr_sin

/* WORST_SYMMETRIC means that if x is a worst-case of f(x),
   then -x is a worst case too */
#define WORST_SYMMETRIC
