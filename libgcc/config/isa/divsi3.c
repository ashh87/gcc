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

static inline unsigned
divide (unsigned a, unsigned b, unsigned *rest)
{
  unsigned quotient = 0, left = 0;
  for (int i = 0; i < 32; i++)
    {
      unsigned carry = left >> 31;
      left = left << 1 | a >> 31;
      a <<= 1;
      quotient <<= 1;
      if (carry || left >= b)
	{
	  left -= b;
	  quotient |= 1;
	}
    }
  *rest = left;
  return quotient;
}

unsigned
__udivsi3 (unsigned a, unsigned b)
{
  unsigned rest;
  return divide (a, b, &rest);
}

unsigned
__umodsi3 (unsigned a, unsigned b)
{
  unsigned rest;
  divide (a, b, &rest);
  return rest;
}

int
__divsi3 (int a, int b)
{
  unsigned rest;
  unsigned q = divide (a < 0 ? -(unsigned) a : a, b < 0 ? -(unsigned) b : b,
		       &rest);
  return b && (a < 0) != (b < 0) ? -q : q;
}

int
__modsi3 (int a, int b)
{
  unsigned rest;
  divide (a < 0 ? -(unsigned) a : a, b < 0 ? -(unsigned) b : b, &rest);
  return a < 0 ? -rest : rest;
}
