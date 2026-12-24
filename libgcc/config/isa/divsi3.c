/* Division, for instruction sets without it.
   Copyright (C) 2026 The authors of the HLS project.

   This file is part of a modified GCC.

   GCC is free software; you can redistribute it and/or modify it
   under the terms of the GNU General Public License as published
   by the Free Software Foundation; either version 3, or (at your
   option) any later version.

   GCC is distributed in the hope that it will be useful, but WITHOUT
   ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
   or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public
   License for more details.

   Under Section 7 of GPL version 3, you are granted additional
   permissions described in the GCC Runtime Library Exception, version
   3.1, as published by the Free Software Foundation.

   You should have received a copy of the GNU General Public License and
   a copy of the GCC Runtime Library Exception along with this program;
   see the files COPYING3 and COPYING.RUNTIME respectively.  If not, see
   <http://www.gnu.org/licenses/>.  */

/* By zero, as the instructions of RISC-V: all ones, and the dividend.  */

#define DIVIDE(MODE, TYPE)						\
static inline unsigned TYPE						\
divide_##MODE (unsigned TYPE a, unsigned TYPE b, unsigned TYPE *rest)	\
{									\
  const int top = sizeof (TYPE) * 8 - 1;				\
  unsigned TYPE quotient = 0, left = 0;					\
  for (int i = 0; i <= top; i++)					\
    {									\
      unsigned TYPE carry = left >> top;				\
      left = left << 1 | a >> top;					\
      a <<= 1;								\
      quotient <<= 1;							\
      if (carry || left >= b)						\
	{								\
	  left -= b;							\
	  quotient |= 1;						\
	}								\
    }									\
  *rest = left;								\
  return quotient;							\
}									\
									\
unsigned TYPE								\
__udiv##MODE##3 (unsigned TYPE a, unsigned TYPE b)			\
{									\
  unsigned TYPE rest;							\
  return divide_##MODE (a, b, &rest);					\
}									\
									\
unsigned TYPE								\
__umod##MODE##3 (unsigned TYPE a, unsigned TYPE b)			\
{									\
  unsigned TYPE rest;							\
  divide_##MODE (a, b, &rest);						\
  return rest;								\
}									\
									\
TYPE									\
__div##MODE##3 (TYPE a, TYPE b)						\
{									\
  unsigned TYPE rest;							\
  unsigned TYPE q = divide_##MODE (a < 0 ? -(unsigned TYPE) a : a,	\
				   b < 0 ? -(unsigned TYPE) b : b,	\
				   &rest);				\
  return b && (a < 0) != (b < 0) ? -q : q;				\
}									\
									\
TYPE									\
__mod##MODE##3 (TYPE a, TYPE b)						\
{									\
  unsigned TYPE rest;							\
  divide_##MODE (a < 0 ? -(unsigned TYPE) a : a,			\
		 b < 0 ? -(unsigned TYPE) b : b, &rest);		\
  return a < 0 ? -rest : rest;						\
}

DIVIDE (si, int)
#if __SIZEOF_LONG__ == 8
DIVIDE (di, long)
#endif
