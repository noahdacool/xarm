#pragma once
#ifdef XARM_EDITOR
#define BC(val, pattern) (0 && (val))
#else
#define BC(val, pattern) BC_MUST_BE_PREPROCESSED_BEFORE_COMPILATION
#endif

/* S. D. G. */
