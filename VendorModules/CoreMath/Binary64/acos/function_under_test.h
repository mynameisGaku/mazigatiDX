// This file is derived from CORE-MATH (https://core-math.gitlabpages.inria.fr/, MIT license, see ../LICENSE).
// It is changed only mechanically so that MSVC can compile it as C++ (see BUILD_NOTES.md); the algorithms and tables are untouched.
#define cr_function_under_test cr_acos
#define ref_function_under_test ref_acos
#define mpfr_function_under_test mpfr_acos

// the following says that if x is in acos.wc, -x will be tested too
#define WORST_SYMMETRIC
