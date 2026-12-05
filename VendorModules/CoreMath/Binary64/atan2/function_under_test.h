// This file is derived from CORE-MATH (https://core-math.gitlabpages.inria.fr/, MIT license, see ../LICENSE).
// It is changed only mechanically so that MSVC can compile it as C++ (see BUILD_NOTES.md); the algorithms and tables are untouched.
#define cr_function_under_test cr_atan2
#define ref_function_under_test ref_atan2
#define mpfr_function_under_test mpfr_atan2

#define EXCHANGE_X_Y      // first argument is named "y"

#define WORST_SYMMETRIC_X // test x and -x
#define WORST_SYMMETRIC_Y // test y and -y
#define WORST_SWAP        // test x,y and y,x
