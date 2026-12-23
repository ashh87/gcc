/* Copyright (C) 2026 The authors of the HLS project.

   This file is part of the GNU Atomic Library (libatomic).

   Libatomic is free software; you can redistribute it and/or modify it
   under the terms of the GNU General Public License as published by
   the Free Software Foundation; either version 3 of the License, or
   (at your option) any later version.

   Libatomic is distributed in the hope that it will be useful, but WITHOUT ANY
   WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
   FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
   more details.

   Under Section 7 of GPL version 3, you are granted additional
   permissions described in the GCC Runtime Library Exception, version
   3.1, as published by the Free Software Foundation.

   You should have received a copy of the GNU General Public License and
   a copy of the GCC Runtime Library Exception along with this program;
   see the files COPYING3 and COPYING.RUNTIME respectively.  If not, see
   <http://www.gnu.org/licenses/>.  */

/* The system decides what keeps others out: a program may have an interrupt, a
   thread or a processor beside it, or none.  It defines these two; the library
   has others that do nothing, for a program that is alone.  They never nest.  */

unsigned __libatomic_enter (void);	/* The result goes to the next.  */
void __libatomic_leave (unsigned);

static inline UWORD
protect_start (void *ptr __attribute__ ((unused)))
{
  return __libatomic_enter ();
}

static inline void
protect_end (void *ptr __attribute__ ((unused)), UWORD state)
{
  __libatomic_leave (state);
}

#include_next <host-config.h>
